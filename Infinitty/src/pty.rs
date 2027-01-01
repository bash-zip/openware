// Infinitty - PTY session management.
// SPDX-License-Identifier: MIT

use std::io::{Read, Write};
use std::path::Path;
use std::sync::mpsc::{self, Sender};
use std::sync::{Arc, Mutex};
use std::thread;

use portable_pty::{native_pty_system, ChildKiller, CommandBuilder, MasterPty, PtySize};

pub const TERM_PROGRAM_VERSION: &str = env!("CARGO_PKG_VERSION");

/// Messages emitted from the PTY threads back to the UI.
#[derive(Debug)]
pub enum PtyEvent {
    Data(Vec<u8>),
    Exit { code: u32, signal: Option<String> },
}

/// Handle to a running shell process attached to a pseudo-terminal.
pub struct PtySession {
    master: Box<dyn MasterPty + Send>,
    writer: Option<Sender<Vec<u8>>>,
    killer: Mutex<Box<dyn ChildKiller + Send + Sync>>,
    child_pid: Option<u32>,
}

impl std::fmt::Debug for PtySession {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.debug_struct("PtySession")
            .field("pid", &self.child_pid)
            .finish()
    }
}

/// Pick the user's shell: `$SHELL`, then common fallbacks.
pub fn default_shell() -> String {
    if let Ok(shell) = std::env::var("SHELL") {
        let shell = shell.trim();
        if !shell.is_empty() && Path::new(shell).exists() {
            return shell.to_string();
        }
    }
    for candidate in ["/bin/bash", "/bin/zsh", "/bin/fish", "/bin/sh"] {
        if Path::new(candidate).exists() {
            return candidate.to_string();
        }
    }
    "/bin/sh".to_string()
}

/// Whether the shell should be started as a login shell (`-l`).
pub fn is_login_shell(shell: &str) -> bool {
    let base = Path::new(shell)
        .file_name()
        .and_then(|s| s.to_str())
        .unwrap_or(shell);
    matches!(base, "bash" | "zsh" | "fish" | "bash.exe" | "zsh.exe")
}

/// Spawn a shell on a new PTY. Output and exit events are delivered through
/// `on_event` from background threads.
pub fn spawn(
    shell: Option<&str>,
    cols: u16,
    rows: u16,
    cwd: Option<&Path>,
    on_event: Arc<dyn Fn(PtyEvent) + Send + Sync>,
) -> Result<PtySession, String> {
    let shell_path = match shell {
        Some(s) if !s.trim().is_empty() => s.to_string(),
        _ => default_shell(),
    };
    let mut args = Vec::new();
    if is_login_shell(&shell_path) {
        args.push("-l".to_string());
    }
    spawn_program(&shell_path, &args, cols, rows, cwd, on_event)
}

/// Spawn an arbitrary program and its arguments on a new PTY, without an
/// intermediate shell. Used by the terminal-style `-e` / `--` invocation.
pub fn spawn_command(
    program: &str,
    args: &[String],
    cols: u16,
    rows: u16,
    cwd: Option<&Path>,
    on_event: Arc<dyn Fn(PtyEvent) + Send + Sync>,
) -> Result<PtySession, String> {
    if program.trim().is_empty() {
        return Err("command must not be empty".to_string());
    }
    spawn_program(program, args, cols, rows, cwd, on_event)
}

fn spawn_program(
    program: &str,
    args: &[String],
    cols: u16,
    rows: u16,
    cwd: Option<&Path>,
    on_event: Arc<dyn Fn(PtyEvent) + Send + Sync>,
) -> Result<PtySession, String> {
    if let Some(dir) = cwd {
        if !dir.is_dir() {
            return Err(format!(
                "working directory does not exist or is not a directory: {}",
                dir.display()
            ));
        }
    }
    let pty_system = native_pty_system();
    let size = PtySize {
        rows: rows.max(1),
        cols: cols.max(2),
        pixel_width: 0,
        pixel_height: 0,
    };
    let pair = pty_system
        .openpty(size)
        .map_err(|e| format!("could not open a pseudo-terminal: {e}"))?;

    let mut cmd = CommandBuilder::new(program);
    for arg in args {
        cmd.arg(arg);
    }
    if let Some(dir) = cwd {
        cmd.cwd(dir);
    }
    cmd.env("TERM", "xterm-256color");
    cmd.env("COLORTERM", "truecolor");
    cmd.env("TERM_PROGRAM", "Infinitty");
    cmd.env("TERM_PROGRAM_VERSION", TERM_PROGRAM_VERSION);
    cmd.env("COLORFGBG", "15;0");
    // Keep the terminal baby-proof: never let a program query the outer
    // terminal through env vars it did not set itself.
    cmd.env_remove("VTE_VERSION");

    let child = pair
        .slave
        .spawn_command(cmd)
        .map_err(|e| format!("could not start {program}: {e}"))?;
    // Release the slave side so the child owns the terminal; the master
    // reader will see EOF/EIO once the child exits.
    drop(pair.slave);

    let child_pid = child.process_id();
    let killer = child.clone_killer();
    let mut reader = pair
        .master
        .try_clone_reader()
        .map_err(|e| format!("could not attach to the pseudo-terminal: {e}"))?;
    let mut writer = pair
        .master
        .take_writer()
        .map_err(|e| format!("could not attach to the pseudo-terminal: {e}"))?;

    let (write_tx, write_rx) = mpsc::channel::<Vec<u8>>();
    thread::Builder::new()
        .name("infinitty-pty-writer".into())
        .spawn(move || {
            while let Ok(bytes) = write_rx.recv() {
                if writer.write_all(&bytes).is_err() || writer.flush().is_err() {
                    break;
                }
            }
        })
        .map_err(|e| format!("could not start PTY writer thread: {e}"))?;

    let (reader_done_tx, reader_done_rx) = mpsc::channel::<()>();
    let data_cb = Arc::clone(&on_event);
    thread::Builder::new()
        .name("infinitty-pty-reader".into())
        .spawn(move || {
            let mut buf = [0u8; 16384];
            loop {
                match reader.read(&mut buf) {
                    Ok(0) => break,
                    Ok(n) => data_cb(PtyEvent::Data(buf[..n].to_vec())),
                    Err(err) if err.kind() == std::io::ErrorKind::Interrupted => continue,
                    Err(_) => break,
                }
            }
            let _ = reader_done_tx.send(());
        })
        .map_err(|e| format!("could not start PTY reader thread: {e}"))?;

    let exit_cb = Arc::clone(&on_event);
    let mut child = child;
    thread::Builder::new()
        .name("infinitty-pty-wait".into())
        .spawn(move || {
            let (code, signal) = match child.wait() {
                Ok(status) => (status.exit_code(), status.signal().map(|s| s.to_string())),
                Err(_) => (1, None),
            };
            // Drain output still buffered in the PTY before reporting the
            // exit. Do not wait forever if a background descendant keeps the
            // slave end open.
            let _ = reader_done_rx.recv_timeout(std::time::Duration::from_millis(100));
            exit_cb(PtyEvent::Exit { code, signal });
        })
        .map_err(|e| format!("could not start PTY wait thread: {e}"))?;

    Ok(PtySession {
        master: pair.master,
        writer: Some(write_tx),
        killer: Mutex::new(killer),
        child_pid,
    })
}

impl PtySession {
    /// Queue bytes for the shell's stdin.
    pub fn write(&self, bytes: &[u8]) {
        if bytes.is_empty() {
            return;
        }
        if let Some(tx) = &self.writer {
            let _ = tx.send(bytes.to_vec());
        }
    }

    pub fn resize(&self, cols: usize, rows: usize) {
        let size = PtySize {
            rows: rows.max(1).min(u16::MAX as usize) as u16,
            cols: cols.max(2).min(u16::MAX as usize) as u16,
            pixel_width: 0,
            pixel_height: 0,
        };
        let _ = self.master.resize(size);
    }

    pub fn kill(&self) {
        if let Ok(mut killer) = self.killer.lock() {
            let _ = killer.kill();
        }
    }

    pub fn child_pid(&self) -> Option<u32> {
        self.child_pid
    }

    /// Close stdin so shells that read EOF can exit cleanly.
    pub fn close_stdin(&mut self) {
        self.writer.take();
    }
}
