// Infinitty - deterministic demo content for the headless `--screenshot` mode.
// SPDX-License-Identifier: MIT

use std::path::PathBuf;

use crate::render::{self, Renderer};
use crate::terminal::Terminal;
use crate::theme::{AppIcon, GlassMode, ThemeId};
use crate::ui::{self, CursorInfo, FrameInput, Hit, TabInfo};

#[derive(Clone, Debug)]
pub struct ScreenshotOptions {
    pub path: PathBuf,
    pub width: u32,
    pub height: u32,
    pub scale: f32,
    pub font_size: f32,
    pub theme: ThemeId,
    pub glass: GlassMode,
    pub icon: AppIcon,
}

const LOGO: [&str; 19] = [
    r"                   -`",
    r"                  .o+`",
    r"                 `ooo/",
    r"                `+oooo:",
    r"               `+oooooo:",
    r"               -+oooooo+:",
    r"             `/:-:++oooo+:",
    r"            `/++++/+++++++:",
    r"           `/++++++++++++++:",
    r"          `/+++ooooooooooooo/`",
    r"         ./ooosssso++osssssso+`",
    r"        .oossssso-````/ossssss+`",
    r"       -osssssso.      :ssssssso.",
    r"      :osssssss/        osssso+++.",
    r"     /ossssssss/        +ssssooo/-",
    r"   `/ossssso+/:-        -:/+osssso+-",
    r"  `+sso+:-`                 `.-/+oso:",
    r" `++:.                           `-/+",
    r" .`                                 `/",
];

const INFO: [(&str, &str); 12] = [
    ("OS", "Arch Linux x86_64"),
    ("Kernel", "Linux 7.5.10-arch1-1"),
    ("Uptime", "50 mins"),
    ("Packages", "871 (pacman)"),
    ("Shell", "zsh 5.9"),
    ("DE", "KDE Plasma 6.5"),
    ("WM", "KWin (Wayland)"),
    ("Terminal", "kitty 0.43.1"),
    ("CPU", "Intel(R) Core(TM) Ultra 7 255H"),
    ("GPU", "Intel Arc Pro 150T Graphics"),
    ("Memory", "4.16 GiB / 14.98 GiB (28%)"),
    ("Disk (/)", "28.09 GiB / 182.55 GiB (15%) - ext4"),
];

// SGR fragments.
const RESET: &str = "\x1b[0m";
const LOGO_COLOR: &str = "\x1b[38;2;48;176;240m";
const GREEN_BOLD: &str = "\x1b[1;38;2;48;224;48m";
const BLUE: &str = "\x1b[38;2;48;176;240m";
const BLUE_BOLD: &str = "\x1b[1;38;2;88;200;255m";
const MAGENTA: &str = "\x1b[38;2;224;80;240m";
const VALUE: &str = "\x1b[38;2;208;208;208m";
const DIM: &str = "\x1b[38;2;112;118;126m";

fn wide_content() -> String {
    let mut out = String::new();
    let logo_w = 43usize;
    // Command prompt that launched fastfetch.
    out.push_str(&prompt("fastfetch"));
    out.push_str("\r\n");
    // Lines 1..=20: title, separator and info block start at line 1 while the
    // 19-row Arch logo starts at line 2, ending on line 20. The next prompt
    // sits on line 21, matching the reference layout.
    for line in 1..=20usize {
        let logo_line = line.checked_sub(2).and_then(|i| LOGO.get(i));
        if let Some(&text) = logo_line {
            let pad = logo_w.saturating_sub(text.chars().count());
            out.push_str(LOGO_COLOR);
            out.push_str(text);
            for _ in 0..pad {
                out.push(' ');
            }
            out.push_str(RESET);
        } else {
            for _ in 0..logo_w {
                out.push(' ');
            }
        }
        let info_line = match line {
            1 => Some(format!("{GREEN_BOLD}bash@archlinux{RESET}")),
            2 => Some(format!("{DIM}-------------------------------{RESET}")),
            n if n >= 3 && n - 3 < INFO.len() => {
                let (key, value) = INFO[n - 3];
                Some(format!("{BLUE_BOLD}{key}{RESET}: {VALUE}{value}{RESET}"))
            }
            _ => None,
        };
        if let Some(info) = info_line {
            out.push_str(&info);
        }
        out.push_str("\r\n");
    }
    out.push_str(&prompt("sudo pacman -Syu"));
    out
}

fn compact_content(cols: usize) -> String {
    let mut out = String::new();
    out.push_str(&prompt("fastfetch"));
    out.push_str("\r\n");
    out.push_str(&format!("{GREEN_BOLD}bash@archlinux{RESET}\r\n"));
    out.push_str(&format!("{DIM}---------------{RESET}\r\n"));
    for (key, value) in INFO {
        let line = format!("{key}: {value}");
        let line = if line.chars().count() > cols {
            line.chars().take(cols).collect::<String>()
        } else {
            line
        };
        // Split the "Key: value" text back around the key for colouring.
        if let Some((k, v)) = line.split_once(": ") {
            out.push_str(&format!("{BLUE_BOLD}{k}{RESET}: {VALUE}{v}{RESET}\r\n"));
        } else {
            out.push_str(&format!("{VALUE}{line}{RESET}\r\n"));
        }
    }
    out.push_str(&prompt("sudo pacman -Syu"));
    out
}

fn prompt(command: &str) -> String {
    format!("{GREEN_BOLD}bash@archlinux{RESET} {BLUE}~{RESET} {MAGENTA}\u{276f}{RESET} {command}")
}

pub fn demo_content(cols: usize, _rows: usize) -> String {
    if cols >= 108 {
        wide_content()
    } else {
        compact_content(cols)
    }
}

pub fn render_screenshot(opts: &ScreenshotOptions) -> Result<(), String> {
    if opts.width == 0 || opts.height == 0 {
        return Err("screenshot size must be at least 1x1".to_string());
    }
    let scale = if opts.scale.is_finite() && opts.scale > 0.0 {
        opts.scale.clamp(0.25, 8.0)
    } else {
        1.0
    };
    let font_size = if opts.font_size.is_finite() && opts.font_size > 0.0 {
        opts.font_size.clamp(6.0, 72.0)
    } else {
        ui::FONT_SIZE_DEFAULT
    };

    let (device, queue) = render::create_headless_device()?;
    let mut renderer = Renderer::new(device, queue, wgpu::TextureFormat::Rgba8Unorm, scale);
    if (font_size - renderer.logical_font_size()).abs() > 0.01 {
        renderer.set_font_size(font_size);
    }
    let metrics = renderer.metrics();

    let titles = ["zsh", "pacman -Syu", "btop"];
    let layout = ui::compute_layout(
        opts.width,
        opts.height,
        scale,
        &metrics,
        titles.len(),
        false,
    );

    let mut terminal = Terminal::new(layout.cols, layout.rows);
    terminal.emulator_mut().set_theme(opts.theme);
    let content = demo_content(layout.cols, layout.rows);
    terminal.feed(content.as_bytes());
    let emu = terminal.emulator();
    let (crow, ccol) = emu.cursor();

    let tabs: Vec<TabInfo> = titles
        .iter()
        .enumerate()
        .map(|(i, title)| TabInfo {
            title,
            active: i == 0,
            bell: false,
        })
        .collect();

    let input = FrameInput {
        layout: &layout,
        tabs: &tabs,
        emulator: emu,
        scroll_offset: 0,
        selection: None,
        cursor: CursorInfo {
            row: crow,
            col: ccol,
            style: emu.cursor_style,
            on: true,
            focused: true,
            visible: true,
        },
        hover: Hit::None,
        exit: None,
        preedit: None,
        theme: opts.theme,
        glass: opts.glass,
        icon: opts.icon,
        customize: false,
    };
    let scene = ui::build_scene(&input);
    let pixels = renderer.render_to_rgba(opts.width, opts.height, layout.chrome_h, &scene);
    render::save_png(&opts.path, opts.width, opts.height, &pixels)?;
    Ok(())
}
