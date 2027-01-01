// Infinitty - command line parsing.
// SPDX-License-Identifier: MIT

use std::path::PathBuf;

use crate::app::{AppConfig, DEFAULT_APP_ID};
use crate::demo::ScreenshotOptions;
use crate::theme::{AppIcon, GlassMode, ThemeId};
use crate::ui;

pub const VERSION: &str = env!("CARGO_PKG_VERSION");
pub const HELP: &str = "\
Infinitty - GPU-accelerated tabbed terminal emulator

USAGE:
    Infinitty [OPTIONS]
    Infinitty [OPTIONS] -e COMMAND [ARG...]
    Infinitty [OPTIONS] -- COMMAND [ARG...]

OPTIONS:
    -s, --shell <PATH>        Shell to run (default: $SHELL)
    -d, --directory <PATH>    Working directory for new sessions
        --working-directory <PATH>
                              Alias for --directory (xdg-terminal-exec)
        --cwd <PATH>          Alias for --directory
    -t, --title <TITLE>       Initial tab and window title
        --app-id <ID>         Wayland app-id / X11 WM_CLASS (default: com.openware.Infinitty)
        --hold                Keep the window open after a command exits
    -e COMMAND [ARG...]       Run COMMAND instead of the shell (must be last)
    -- COMMAND [ARG...]       Same as -e (xterm-style)
        --font-size <PX>      Initial font size in logical pixels (default: 15)
        --theme <NAME>        Colour theme: arch, catppuccin, nord, gruvbox,
                              solarized, dracula (default: arch)
        --glass <MODE>        Glass effect: frosted, clear, smoked, solid
                              (default: frosted)
        --icon <NAME>         Window icon: classic, night-sky, pen-paper,
                              sakura, cyan, yellow, violet, crimson,
                              amethyst, emerald, orchid (default: classic)
        --screenshot <PATH>   Render the demo scene to a PNG and exit
        --size <WxH>          Screenshot size in pixels (default: 1920x1200)
        --scale <FACTOR>      Screenshot scale factor (default: 1.5)
    -h, --help                Print this help
    -V, --version             Print version

COMMAND MODE:
    When a command is given, it runs directly in the terminal PTY (no
    interactive shell and no -l login flag). Without --hold the window closes
    when the command exits and Infinitty returns the command's exit status.
    New tabs opened with Ctrl+Shift+T still start the normal shell.

SHORTCUTS:
    Ctrl+Shift+T              New tab
    Ctrl+Shift+W              Close tab
    Ctrl+Shift+Q              Close window
    Ctrl+Tab / Ctrl+Shift+Tab Switch tabs
    Alt+1..9                  Select tab
    Ctrl+Shift+C / V          Copy / paste
    Shift+PageUp / PageDown   Scroll back / forward
    Ctrl+Plus / Minus / 0     Zoom font in / out / reset
    Ctrl+,                    Customization picker (themes, glass, icons)
    F11                       Toggle fullscreen
";

/// What the command line asked us to do.
pub enum Action {
    Help,
    Version,
    Screenshot(ScreenshotOptions),
    Run(AppConfig),
}

/// Parse Infinitty's command line. Everything after `-e` or `--` is passed
/// through verbatim as the command and its arguments.
pub fn parse<I>(args: I) -> Result<Action, String>
where
    I: IntoIterator<Item = String>,
{
    let args: Vec<String> = args.into_iter().collect();
    let mut shell: Option<String> = None;
    let mut cwd: Option<PathBuf> = None;
    let mut title: Option<String> = None;
    let mut app_id = DEFAULT_APP_ID.to_string();
    let mut command: Option<Vec<String>> = None;
    let mut hold = false;
    let mut font_size: Option<f32> = None;
    let mut theme = ThemeId::default();
    let mut glass = GlassMode::default();
    let mut icon = AppIcon::default();
    let mut screenshot: Option<PathBuf> = None;
    let mut width = 1920u32;
    let mut height = 1200u32;
    let mut scale = 1.5f32;

    let mut i = 0;
    while i < args.len() {
        let arg = args[i].as_str();

        // `-e` and `--` stop option parsing; the remaining arguments are the
        // command argv and must be passed along untouched.
        if arg == "-e" || arg == "--" {
            let rest = &args[i + 1..];
            if rest.is_empty() {
                return Err(format!("{arg} expects a command"));
            }
            if rest[0].trim().is_empty() {
                return Err("command must not be empty".to_string());
            }
            command = Some(rest.to_vec());
            break;
        }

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
                return Ok(Action::Help);
            }
            "-V" | "--version" => {
                return Ok(Action::Version);
            }
            "--hold" => {
                if inline.is_some() {
                    return Err("--hold does not take a value".to_string());
                }
                hold = true;
            }
            "-s" | "--shell" => {
                let value = take_value(name)?;
                if value.trim().is_empty() {
                    return Err("--shell must not be empty".to_string());
                }
                shell = Some(value);
            }
            "-d" | "--directory" | "--working-directory" | "--dir" | "--cwd" => {
                let value = take_value(name)?;
                if value.trim().is_empty() {
                    return Err(format!("{name} expects a path"));
                }
                cwd = Some(PathBuf::from(value));
            }
            "-t" | "--title" => {
                let value = take_value(name)?;
                if value.trim().is_empty() {
                    title = None;
                } else {
                    title = Some(value);
                }
            }
            "--app-id" => {
                let value = take_value(name)?;
                if value.is_empty() || value.chars().any(|c| c.is_whitespace() || c.is_control()) {
                    return Err(format!("invalid --app-id value: {value}"));
                }
                app_id = value;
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
            "--theme" => {
                let value = take_value(name)?;
                theme = ThemeId::parse(&value).ok_or_else(|| {
                    format!(
                        "invalid --theme value: {value} (try arch, catppuccin, nord, gruvbox, solarized, dracula)"
                    )
                })?;
            }
            "--glass" => {
                let value = take_value(name)?;
                glass = GlassMode::parse(&value).ok_or_else(|| {
                    format!("invalid --glass value: {value} (try frosted, clear, smoked, solid)")
                })?;
            }
            "--icon" => {
                let value = take_value(name)?;
                icon = AppIcon::parse(&value).ok_or_else(|| {
                    format!(
                        "invalid --icon value: {value} (try classic, night-sky, pen-paper, sakura, cyan, yellow, violet, crimson, amethyst, emerald, orchid)"
                    )
                })?;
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
            theme,
            glass,
            icon,
        };
        return Ok(Action::Screenshot(opts));
    }

    Ok(Action::Run(AppConfig {
        shell,
        cwd,
        title,
        app_id,
        command,
        hold,
        font_size: font_size.unwrap_or(ui::FONT_SIZE_DEFAULT),
        theme,
        glass,
        icon,
    }))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn parse_action(args: &[&str]) -> Result<Action, String> {
        parse(args.iter().map(|arg| (*arg).to_string()))
    }

    fn parse_run(args: &[&str]) -> AppConfig {
        match parse_action(args).expect("parse should succeed") {
            Action::Run(config) => config,
            _ => panic!("expected Run action"),
        }
    }

    #[test]
    fn defaults_to_a_normal_shell_window() {
        let config = parse_run(&[]);
        assert_eq!(config.shell, None);
        assert_eq!(config.cwd, None);
        assert_eq!(config.title, None);
        assert_eq!(config.app_id, DEFAULT_APP_ID);
        assert_eq!(config.command, None);
        assert!(!config.hold);
        assert_eq!(config.font_size, ui::FONT_SIZE_DEFAULT);
    }

    #[test]
    fn double_dash_runs_a_command_verbatim() {
        let config = parse_run(&["--", "printf", "--", "-x", "a b"]);
        assert_eq!(
            config.command,
            Some(vec![
                "printf".to_string(),
                "--".to_string(),
                "-x".to_string(),
                "a b".to_string()
            ])
        );
    }

    #[test]
    fn dash_e_stops_option_parsing() {
        let config = parse_run(&["-e", "sh", "-c", "echo --hold", "--title=ignored"]);
        assert_eq!(
            config.command,
            Some(vec![
                "sh".to_string(),
                "-c".to_string(),
                "echo --hold".to_string(),
                "--title=ignored".to_string()
            ])
        );
        assert_eq!(config.title, None);
        assert!(!config.hold);
    }

    #[test]
    fn terminal_launcher_options_are_supported() {
        let config = parse_run(&[
            "--app-id=org.example.Term",
            "--title=Build",
            "--working-directory=/tmp/work",
            "--hold",
            "-e",
            "make",
            "-j4",
        ]);
        assert_eq!(config.app_id, "org.example.Term");
        assert_eq!(config.title.as_deref(), Some("Build"));
        assert_eq!(config.cwd, Some(PathBuf::from("/tmp/work")));
        assert!(config.hold);
        assert_eq!(
            config.command,
            Some(vec!["make".to_string(), "-j4".to_string()])
        );
    }

    #[test]
    fn short_options_and_aliases_work() {
        let config = parse_run(&[
            "-s",
            "/bin/bash",
            "-d",
            "/tmp",
            "-t",
            "Dev",
            "--cwd",
            "/var/tmp",
            "--font-size=18",
        ]);
        assert_eq!(config.shell.as_deref(), Some("/bin/bash"));
        assert_eq!(config.cwd, Some(PathBuf::from("/var/tmp")));
        assert_eq!(config.title.as_deref(), Some("Dev"));
        assert_eq!(config.font_size, 18.0);
    }

    #[test]
    fn appearance_options_parse_and_validate() {
        let config = parse_run(&["--theme=nord", "--glass", "Clear", "--icon", "night-sky"]);
        assert_eq!(config.theme, ThemeId::Nord);
        assert_eq!(config.glass, GlassMode::Clear);
        assert_eq!(config.icon, AppIcon::NightSky);
        let defaults = parse_run(&[]);
        assert_eq!(defaults.theme, ThemeId::Arch);
        assert_eq!(defaults.glass, GlassMode::Frosted);
        assert_eq!(defaults.icon, AppIcon::Classic);
        for args in [
            vec!["--theme", "neon"],
            vec!["--glass", "wet"],
            vec!["--icon", "dragon"],
            vec!["--theme"],
        ] {
            assert!(
                parse_action(&args).is_err(),
                "expected {args:?} to be rejected"
            );
        }
    }

    #[test]
    fn rejects_bad_options_and_missing_commands() {
        for args in [
            vec!["-e"],
            vec!["--"],
            vec!["-e", ""],
            vec!["--app-id="],
            vec!["--app-id=has space"],
            vec!["--hold=yes"],
            vec!["--font-size", "0"],
            vec!["--bogus"],
            vec!["--directory"],
        ] {
            assert!(
                parse_action(&args).is_err(),
                "expected {args:?} to be rejected"
            );
        }
    }

    #[test]
    fn help_version_and_screenshot_actions_parse() {
        assert!(matches!(parse_action(&["--help"]), Ok(Action::Help)));
        assert!(matches!(parse_action(&["-V"]), Ok(Action::Version)));

        match parse_action(&["--screenshot", "out.png", "--size", "800x600", "--scale=2"]) {
            Ok(Action::Screenshot(opts)) => {
                assert_eq!(opts.path, PathBuf::from("out.png"));
                assert_eq!(opts.width, 800);
                assert_eq!(opts.height, 600);
                assert_eq!(opts.scale, 2.0);
                assert_eq!(opts.font_size, 11.0);
            }
            _ => panic!("expected Screenshot action"),
        }
    }
}
