// Infinitty - GPU-accelerated tabbed terminal emulator.
// SPDX-License-Identifier: MIT

use std::path::PathBuf;
use std::process::ExitCode;

use infinitty::app::{self, AppConfig};
use infinitty::demo::{self, ScreenshotOptions};
use infinitty::ui;

const VERSION: &str = env!("CARGO_PKG_VERSION");
const HELP: &str = "\
Infinitty - GPU-accelerated tabbed terminal emulator

USAGE:
    Infinitty [OPTIONS]

OPTIONS:
    -s, --shell <PATH>        Shell to run (default: $SHELL)
        --cwd <PATH>          Working directory for new shells
        --font-size <PX>      Initial font size in logical pixels (default: 15)
        --screenshot <PATH>   Render the demo scene to a PNG and exit
        --size <WxH>          Screenshot size in pixels (default: 1920x1200)
        --scale <FACTOR>      Screenshot scale factor (default: 1.5)
    -h, --help                Print this help
    -V, --version             Print version

SHORTCUTS:
    Ctrl+Shift+T              New tab
    Ctrl+Shift+W              Close tab
    Ctrl+Shift+Q              Close window
    Ctrl+Tab / Ctrl+Shift+Tab Switch tabs
    Alt+1..9                  Select tab
    Ctrl+Shift+C / V          Copy / paste
    Shift+PageUp / PageDown   Scroll back / forward
    Ctrl+Plus / Minus / 0     Zoom font in / out / reset
    F11                       Toggle fullscreen
";

fn main() -> ExitCode {
    match run() {
        Ok(()) => ExitCode::SUCCESS,
        Err(message) => {
            eprintln!("Infinitty: {message}");
            ExitCode::FAILURE
        }
    }
}

fn run() -> Result<(), String> {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let mut shell: Option<String> = None;
    let mut cwd: Option<PathBuf> = None;
    let mut font_size: Option<f32> = None;
    let mut screenshot: Option<PathBuf> = None;
    let mut width = 1920u32;
    let mut height = 1200u32;
    let mut scale = 1.5f32;

    let mut i = 0;
    while i < args.len() {
        let arg = args[i].as_str();
        let (name, inline) = match arg.split_once('=') {
            Some((name, value)) if name.starts_with("--") => (name, Some(value.to_string())),
            _ => (arg, None),
        };
        let mut take_value = |flag: &str| -> Result<String, String> {
            if let Some(value) = inline.clone() {
                return Ok(value);
            }
            i += 1;
            args.get(i)
                .cloned()
                .ok_or_else(|| format!("{flag} expects a value"))
        };

        match name {
            "-h" | "--help" => {
                print!("{HELP}");
                return Ok(());
            }
            "-V" | "--version" => {
                println!("Infinitty {VERSION}");
                return Ok(());
            }
            "-s" | "--shell" => {
                let value = take_value(name)?;
                if value.trim().is_empty() {
                    return Err("--shell must not be empty".to_string());
                }
                shell = Some(value);
            }
            "--cwd" => {
                let value = take_value(name)?;
                cwd = Some(PathBuf::from(value));
            }
            "--font-size" => {
                let value = take_value(name)?;
                let parsed = value
                    .parse::<f32>()
                    .ok()
                    .filter(|v| v.is_finite() && *v > 0.0)
                    .ok_or_else(|| format!("invalid --font-size value: {value}"))?;
                font_size = Some(parsed.clamp(ui::FONT_SIZE_MIN, ui::FONT_SIZE_MAX));
            }
            "--screenshot" => {
                let value = take_value(name)?;
                screenshot = Some(PathBuf::from(value));
            }
            "--size" => {
                let value = take_value(name)?;
                let (w, h) = value
                    .split_once(['x', 'X'])
                    .ok_or_else(|| format!("invalid --size value: {value} (expected WxH)"))?;
                width = w
                    .parse::<u32>()
                    .ok()
                    .filter(|v| *v > 0)
                    .ok_or_else(|| format!("invalid --size width: {w}"))?;
                height = h
                    .parse::<u32>()
                    .ok()
                    .filter(|v| *v > 0)
                    .ok_or_else(|| format!("invalid --size height: {h}"))?;
                if width > 16384 || height > 16384 {
                    return Err("--size must be at most 16384x16384".to_string());
                }
            }
            "--scale" => {
                let value = take_value(name)?;
                scale = value
                    .parse::<f32>()
                    .ok()
                    .filter(|v| v.is_finite() && *v > 0.0)
                    .ok_or_else(|| format!("invalid --scale value: {value}"))?;
                if !(0.25..=8.0).contains(&scale) {
                    return Err("--scale must be between 0.25 and 8".to_string());
                }
            }
            other => {
                return Err(format!("unknown option: {other}\nTry 'Infinitty --help'."));
            }
        }
        i += 1;
    }

    if let Some(path) = screenshot {
        let opts = ScreenshotOptions {
            path,
            width,
            height,
            scale,
            // 11 logical px at the default 1.5 scale gives the reference's
            // ~22 px row pitch and ~10 px cell width.
            font_size: font_size.unwrap_or(11.0),
        };
        return demo::render_screenshot(&opts);
    }

    app::run(AppConfig {
        shell,
        cwd,
        font_size: font_size.unwrap_or(ui::FONT_SIZE_DEFAULT),
    })
}
