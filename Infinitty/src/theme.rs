// Infinitty — shared visual theme.
// SPDX-License-Identifier: MIT

pub type Rgb = [u8; 3];

/// Default foreground used by the terminal grid.
pub const FOREGROUND: Rgb = [0xd0, 0xd0, 0xd0];
/// Solid fallback for the default background (reverse video, cursor blocks).
pub const BACKGROUND: Rgb = [0x1e, 0x21, 0x25];

/// The vertical terminal gradient sampled from the reference screencast.
pub const GRADIENT_STOPS: [(f32, Rgb); 4] = [
    (0.00, [0x27, 0x2b, 0x2f]),
    (0.34, [0x24, 0x25, 0x28]),
    (0.72, [0x0b, 0x0c, 0x0f]),
    (1.00, [0x02, 0x02, 0x02]),
];

/// ANSI 16-colour palette tuned to the reference terminal.
pub const ANSI: [Rgb; 16] = [
    [0x1a, 0x1c, 0x1e], // black
    [0xc0, 0x00, 0x00], // red
    [0x10, 0xc0, 0x00], // green
    [0xc0, 0xc0, 0x00], // yellow
    [0x30, 0xb0, 0xf0], // blue
    [0xc0, 0x10, 0xd0], // magenta
    [0x30, 0xb8, 0xc8], // cyan
    [0xd0, 0xd0, 0xd0], // white
    [0x6b, 0x70, 0x78], // bright black
    [0xff, 0x40, 0x40], // bright red
    [0x30, 0xe0, 0x30], // bright green
    [0xe6, 0xe0, 0x40], // bright yellow
    [0x58, 0xc8, 0xff], // bright blue
    [0xe0, 0x50, 0xf0], // bright magenta
    [0x48, 0xd8, 0xd8], // bright cyan
    [0xff, 0xff, 0xff], // bright white
];

/// Arch Linux blue used for the wordmark, active tab and accents.
pub const ACCENT: Rgb = [0x17, 0x93, 0xd1];
pub const ACCENT_BRIGHT: Rgb = [0x30, 0xb0, 0xf0];

/// Tab bar and chrome colours.
pub const TAB_BAR_BG: Rgb = [0x1a, 0x1d, 0x21];
pub const TAB_BAR_BORDER: Rgb = [0x30, 0x35, 0x3b];
pub const TAB_ACTIVE_BG: Rgb = [0x27, 0x2b, 0x2f];
pub const TAB_HOVER_BG: Rgb = [0x25, 0x29, 0x2e];
pub const TAB_TEXT_ACTIVE: Rgb = [0xe8, 0xeb, 0xee];
pub const TAB_TEXT_INACTIVE: Rgb = [0x96, 0x9f, 0xa9];
pub const TAB_TEXT_DIM: Rgb = [0x6f, 0x78, 0x82];
pub const SELECTION: [u8; 4] = [0x17, 0x93, 0xd1, 0x6c];
pub const CLOSE_HOVER_BG: Rgb = [0xc4, 0x2b, 0x1c];

pub fn indexed_color(index: u8) -> Rgb {
    match index {
        0..=15 => ANSI[index as usize],
        16..=231 => {
            const LEVELS: [u8; 6] = [0, 95, 135, 175, 215, 255];
            let v = index as usize - 16;
            [LEVELS[(v / 36) % 6], LEVELS[(v / 6) % 6], LEVELS[v % 6]]
        }
        _ => {
            let gray = 8u16 + (index as u16 - 232) * 10;
            let g = gray.min(255) as u8;
            [g, g, g]
        }
    }
}

/// Darken a foreground colour for SGR 2 (dim). Keeps text readable while
/// making it clearly recessed against the dark background.
pub fn dim(rgb: Rgb) -> Rgb {
    [
        (rgb[0] as u16 * 58 / 100) as u8,
        (rgb[1] as u16 * 58 / 100) as u8,
        (rgb[2] as u16 * 58 / 100) as u8,
    ]
}

pub fn blend(a: Rgb, b: Rgb, t: f32) -> Rgb {
    let t = t.clamp(0.0, 1.0);
    let mix = |x: u8, y: u8| -> u8 { (x as f32 + (y as f32 - x as f32) * t).round() as u8 };
    [mix(a[0], b[0]), mix(a[1], b[1]), mix(a[2], b[2])]
}

pub fn to_linear_f32(rgb: Rgb) -> [f32; 3] {
    [
        rgb[0] as f32 / 255.0,
        rgb[1] as f32 / 255.0,
        rgb[2] as f32 / 255.0,
    ]
}

pub fn hex(rgb: Rgb) -> String {
    format!("#{:02x}{:02x}{:02x}", rgb[0], rgb[1], rgb[2])
}
