// Integration test: run a real shell through a PTY and drive it like a user.

use std::sync::mpsc::{self, Receiver};
use std::sync::Arc;
use std::time::{Duration, Instant};

use infinitty::pty::{self, PtyEvent};
use infinitty::Terminal;

fn wait_for<F: Fn(&Terminal) -> bool>(
    term: &mut Terminal,
    rx: &Receiver<PtyEvent>,
    what: &str,
    f: F,
) {
    let deadline = Instant::now() + Duration::from_secs(10);
    loop {
        while let Ok(event) = rx.try_recv() {
            match event {
                PtyEvent::Data(bytes) => term.feed(&bytes),
                PtyEvent::Exit { .. } => {}
            }
        }
        if f(term) {
            return;
        }
        if Instant::now() > deadline {
            let mut dump = String::new();
            for row in 0..term.rows() {
                let text: String = term
                    .screen_row(row)
                    .iter()
                    .filter(|c| c.width != 0)
                    .map(|c| c.ch)
                    .collect();
                dump.push_str(text.trim_end());
                dump.push('\n');
            }
            panic!("timed out waiting for {what}; screen:\n{dump}");
        }
        std::thread::sleep(Duration::from_millis(15));
    }
}

fn screen_contains(term: &Terminal, needle: &str) -> bool {
    (0..term.rows()).any(|row| {
        let text: String = term
            .screen_row(row)
            .iter()
            .filter(|c| c.width != 0)
            .map(|c| c.ch)
            .collect();
        text.contains(needle)
    })
}

#[test]
fn shell_computes_output_and_reports_exit_code() {
    let (tx, rx) = mpsc::channel::<PtyEvent>();
    let tx = Arc::new(tx);
    let cb_tx = Arc::clone(&tx);
    let session = pty::spawn(
        Some("/bin/sh"),
        80,
        24,
        None,
        Arc::new(move |event| {
            let _ = cb_tx.send(event);
        }),
    )
    .expect("spawn /bin/sh on a pty");

    let mut term = Terminal::new(80, 24);

    // Wait for the shell prompt or simply send the command; the PTY buffers
    // input until the shell is ready.
    session.write(b"printf '%s\\n' \"$((6*7))\"\r");
    wait_for(&mut term, &rx, "the computed value 42", |t| {
        screen_contains(t, "42")
    });

    // Resizing propagates SIGWINCH and keeps the shell responsive.
    session.resize(100, 30);
    term.resize(100, 30);

    session.write(b"echo \"size=$(stty size)\"\r");
    wait_for(&mut term, &rx, "stty size after resize", |t| {
        screen_contains(t, "size=30 100")
    });

    session.write(b"exit 7\r");
    let deadline = Instant::now() + Duration::from_secs(10);
    let mut exit = None;
    while exit.is_none() {
        match rx.recv_timeout(deadline.saturating_duration_since(Instant::now())) {
            Ok(PtyEvent::Data(bytes)) => term.feed(&bytes),
            Ok(PtyEvent::Exit { code, signal }) => exit = Some((code, signal)),
            Err(_) => panic!("timed out waiting for the shell to exit"),
        }
    }
    assert_eq!(exit.unwrap().0, 7);
}

#[test]
fn shell_respects_terminal_environment() {
    let (tx, rx) = mpsc::channel::<PtyEvent>();
    let session = pty::spawn(
        Some("/bin/sh"),
        80,
        24,
        None,
        Arc::new(move |event| {
            let _ = tx.send(event);
        }),
    )
    .expect("spawn /bin/sh on a pty");

    let mut term = Terminal::new(80, 24);
    session.write(b"printf 'T=%s C=%s P=%s\\n' \"$TERM\" \"$COLORTERM\" \"$TERM_PROGRAM\"\r");
    wait_for(&mut term, &rx, "environment probe output", |t| {
        screen_contains(t, "P=Infinitty")
    });
    wait_for(&mut term, &rx, "env values", |t| {
        screen_contains(t, "T=xterm-256color C=truecolor")
    });
    session.write(b"exit\r");
}

#[test]
fn command_runs_with_argv_cwd_and_exit_code() {
    let (tx, rx) = mpsc::channel::<PtyEvent>();
    let cb_tx = Arc::clone(&Arc::new(tx));
    let cwd = std::env::temp_dir();
    let session = pty::spawn_command(
        "/bin/sh",
        &[
            "-c".to_string(),
            "printf 'cwd=%s|a=%s|b=%s\\n' \"$PWD\" \"$1\" \"$2\"; exit 9".to_string(),
            "sh".to_string(),
            "hello world".to_string(),
            "--flag".to_string(),
        ],
        80,
        24,
        Some(&cwd),
        Arc::new(move |event| {
            let _ = cb_tx.send(event);
        }),
    )
    .expect("spawn /bin/sh -c on a pty");

    let mut term = Terminal::new(80, 24);
    let deadline = Instant::now() + Duration::from_secs(10);
    let mut exit = None;
    while exit.is_none() {
        match rx.recv_timeout(deadline.saturating_duration_since(Instant::now())) {
            Ok(PtyEvent::Data(bytes)) => term.feed(&bytes),
            Ok(PtyEvent::Exit { code, signal }) => exit = Some((code, signal)),
            Err(_) => panic!("timed out waiting for the command to exit"),
        }
    }

    assert!(screen_contains(&term, "cwd=/tmp|a=hello world|b=--flag"));
    assert_eq!(exit.unwrap().0, 9);
    assert!(session.child_pid().is_some());
}

#[test]
fn command_spawn_failure_is_reported() {
    let callback: Arc<dyn Fn(PtyEvent) + Send + Sync> = Arc::new(|_| {});
    let result = pty::spawn_command(
        "/definitely/not/a/real/program",
        &[],
        80,
        24,
        None,
        callback,
    );
    assert!(result.is_err());
}

#[test]
fn command_resolves_path_and_sets_terminal_environment() {
    let (tx, rx) = mpsc::channel::<PtyEvent>();
    let cb_tx = Arc::clone(&Arc::new(tx));
    pty::spawn_command(
        "sh",
        &[
            "-c".to_string(),
            "printf 'path-ok T=%s P=%s V=%s\\n' \"$TERM\" \"$TERM_PROGRAM\" \"$TERM_PROGRAM_VERSION\"; exit 0"
                .to_string(),
        ],
        80,
        24,
        None,
        Arc::new(move |event| {
            let _ = cb_tx.send(event);
        }),
    )
    .expect("spawn a bare program name resolved through PATH");

    let mut term = Terminal::new(80, 24);
    let deadline = Instant::now() + Duration::from_secs(10);
    let mut exit = None;
    while exit.is_none() {
        match rx.recv_timeout(deadline.saturating_duration_since(Instant::now())) {
            Ok(PtyEvent::Data(bytes)) => term.feed(&bytes),
            Ok(PtyEvent::Exit { code, signal }) => exit = Some((code, signal)),
            Err(_) => panic!("timed out waiting for the command to exit"),
        }
    }
    let version = env!("CARGO_PKG_VERSION");
    assert!(screen_contains(
        &term,
        &format!("path-ok T=xterm-256color P=Infinitty V={version}")
    ));
    assert_eq!(exit.unwrap().0, 0);
}

#[test]
fn invalid_working_directory_is_reported() {
    let callback: Arc<dyn Fn(PtyEvent) + Send + Sync> = Arc::new(|_| {});
    let missing = std::path::Path::new("/definitely/not/a/real/directory");
    assert!(pty::spawn_command("/bin/sh", &[], 80, 24, Some(missing), callback).is_err());

    let callback: Arc<dyn Fn(PtyEvent) + Send + Sync> = Arc::new(|_| {});
    assert!(pty::spawn(Some("/bin/sh"), 80, 24, Some(missing), callback).is_err());
}
