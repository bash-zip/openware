// Infinitty - palettes, glass effects and embedded terminal icons.
// SPDX-License-Identifier: MIT

use std::io::Cursor;

pub type Rgb = [u8; 3];

/// A complete UI + terminal palette. The default (`Arch`) preserves the
/// original dark Arch/KDE colours.
#[derive(Clone, Copy, Debug)]
pub struct ThemePalette {
    pub foreground: Rgb,
    pub background: Rgb,
    /// Four gradient stops as `(position, colour)` from top to bottom.
    pub gradient: [(f32, Rgb); 4],
    pub ansi: [Rgb; 16],
    pub accent: Rgb,
    pub accent_bright: Rgb,
    pub on_accent: Rgb,
    pub tab_bar_bg: Rgb,
    pub tab_bar_border: Rgb,
    pub tab_active_bg: Rgb,
    pub tab_hover_bg: Rgb,
    pub tab_text_active: Rgb,
    pub tab_text_inactive: Rgb,
    pub tab_text_dim: Rgb,
    pub selection: [u8; 4],
    pub close_hover_bg: Rgb,
}

impl ThemePalette {
    pub fn indexed_color(&self, index: u8) -> Rgb {
        self.ansi[index as usize % 16]
    }
}

pub const fn hex(value: u32) -> Rgb {
    [
        ((value >> 16) & 0xff) as u8,
        ((value >> 8) & 0xff) as u8,
        (value & 0xff) as u8,
    ]
}

/// Linearly blend `a` toward `b` by `t` (`0.0` -> `a`, `1.0` -> `b`).
pub fn blend(a: Rgb, b: Rgb, t: f32) -> Rgb {
    let t = t.clamp(0.0, 1.0);
    [
        (a[0] as f32 + (b[0] as f32 - a[0] as f32) * t).round() as u8,
        (a[1] as f32 + (b[1] as f32 - a[1] as f32) * t).round() as u8,
        (a[2] as f32 + (b[2] as f32 - a[2] as f32) * t).round() as u8,
    ]
}

pub fn dim(rgb: Rgb) -> Rgb {
    scale(rgb, 0.6)
}

fn scale(rgb: Rgb, factor: f32) -> Rgb {
    [
        (rgb[0] as f32 * factor).round().clamp(0.0, 255.0) as u8,
        (rgb[1] as f32 * factor).round().clamp(0.0, 255.0) as u8,
        (rgb[2] as f32 * factor).round().clamp(0.0, 255.0) as u8,
    ]
}

pub fn to_linear_f32(rgb: Rgb) -> [f32; 3] {
    [
        srgb_to_linear(rgb[0]),
        srgb_to_linear(rgb[1]),
        srgb_to_linear(rgb[2]),
    ]
}

fn srgb_to_linear(channel: u8) -> f32 {
    let c = channel as f32 / 255.0;
    if c <= 0.04045 {
        c / 12.92
    } else {
        ((c + 0.055) / 1.055).powf(2.4)
    }
}

// ---------------------------------------------------------------------------
// Theme presets

const ARCH_THEME: ThemePalette = ThemePalette {
    foreground: hex(0xd0d0d0),
    background: hex(0x1e2125),
    gradient: [
        (0.00, hex(0x272b2f)),
        (0.34, hex(0x242528)),
        (0.72, hex(0x0b0c0f)),
        (1.00, hex(0x020202)),
    ],
    ansi: [
        hex(0x1a1c1e),
        hex(0xc00000),
        hex(0x10c000),
        hex(0xc0c000),
        hex(0x30b0f0),
        hex(0xc010d0),
        hex(0x30b8c8),
        hex(0xd0d0d0),
        hex(0x6b7078),
        hex(0xff4040),
        hex(0x30e030),
        hex(0xe6e040),
        hex(0x58c8ff),
        hex(0xe050f0),
        hex(0x48d8d8),
        hex(0xffffff),
    ],
    accent: hex(0x1793d1),
    accent_bright: hex(0x30b0f0),
    on_accent: hex(0xf7fbff),
    tab_bar_bg: hex(0x1a1d21),
    tab_bar_border: hex(0x30353b),
    tab_active_bg: hex(0x272b2f),
    tab_hover_bg: hex(0x25292e),
    tab_text_active: hex(0xe8ebee),
    tab_text_inactive: hex(0x969fa9),
    tab_text_dim: hex(0x6f7882),
    selection: [0x17, 0x93, 0xd1, 0x6c],
    close_hover_bg: hex(0xc42b1c),
};

const NORD_THEME: ThemePalette = ThemePalette {
    foreground: hex(0xd8dee9),
    background: hex(0x2e3440),
    gradient: [
        (0.00, hex(0x3b4252)),
        (0.34, hex(0x363d4c)),
        (0.72, hex(0x2e3440)),
        (1.00, hex(0x242933)),
    ],
    ansi: [
        hex(0x3b4252),
        hex(0xbf616a),
        hex(0xa3be8c),
        hex(0xebcb8b),
        hex(0x81a1c1),
        hex(0xb48ead),
        hex(0x88c0d0),
        hex(0xe5e9f0),
        hex(0x4c566a),
        hex(0xbf616a),
        hex(0xa3be8c),
        hex(0xebcb8b),
        hex(0x81a1c1),
        hex(0xb48ead),
        hex(0x8fbcbb),
        hex(0xeceff4),
    ],
    accent: hex(0x88c0d0),
    accent_bright: hex(0x8fbcbb),
    on_accent: hex(0x2e3440),
    tab_bar_bg: hex(0x272c36),
    tab_bar_border: hex(0x1f242d),
    tab_active_bg: hex(0x3b4252),
    tab_hover_bg: hex(0x343b49),
    tab_text_active: hex(0xeceff4),
    tab_text_inactive: hex(0xaab4c5),
    tab_text_dim: hex(0x7b88a1),
    selection: [0x88, 0xc0, 0xd0, 0x4d],
    close_hover_bg: hex(0xbf616a),
};

const DRACULA_THEME: ThemePalette = ThemePalette {
    foreground: hex(0xf8f8f2),
    background: hex(0x282a36),
    gradient: [
        (0.00, hex(0x343746)),
        (0.34, hex(0x2f313f)),
        (0.72, hex(0x282a36)),
        (1.00, hex(0x1e1f29)),
    ],
    ansi: [
        hex(0x21222c),
        hex(0xff5555),
        hex(0x50fa7b),
        hex(0xf1fa8c),
        hex(0xbd93f9),
        hex(0xff79c6),
        hex(0x8be9fd),
        hex(0xf8f8f2),
        hex(0x6272a4),
        hex(0xff6e6e),
        hex(0x69ff94),
        hex(0xffffa5),
        hex(0xd6acff),
        hex(0xff92df),
        hex(0xa4ffff),
        hex(0xffffff),
    ],
    accent: hex(0xbd93f9),
    accent_bright: hex(0xd6acff),
    on_accent: hex(0x282a36),
    tab_bar_bg: hex(0x21222c),
    tab_bar_border: hex(0x191a22),
    tab_active_bg: hex(0x343746),
    tab_hover_bg: hex(0x2c2f3a),
    tab_text_active: hex(0xf8f8f2),
    tab_text_inactive: hex(0xa6accc),
    tab_text_dim: hex(0x6272a4),
    selection: [0xbd, 0x93, 0xf9, 0x4d],
    close_hover_bg: hex(0xff5555),
};

const GRUVBOX_THEME: ThemePalette = ThemePalette {
    foreground: hex(0xebdbb2),
    background: hex(0x282828),
    gradient: [
        (0.00, hex(0x3c3836)),
        (0.34, hex(0x32302f)),
        (0.72, hex(0x282828)),
        (1.00, hex(0x1d2021)),
    ],
    ansi: [
        hex(0x282828),
        hex(0xcc241d),
        hex(0x98971a),
        hex(0xd79921),
        hex(0x458588),
        hex(0xb16286),
        hex(0x689d6a),
        hex(0xa89984),
        hex(0x928374),
        hex(0xfb4934),
        hex(0xb8bb26),
        hex(0xfabd2f),
        hex(0x83a598),
        hex(0xd3869b),
        hex(0x8ec07c),
        hex(0xebdbb2),
    ],
    accent: hex(0xfe8019),
    accent_bright: hex(0xfabd2f),
    on_accent: hex(0x1d2021),
    tab_bar_bg: hex(0x1d2021),
    tab_bar_border: hex(0x141617),
    tab_active_bg: hex(0x3c3836),
    tab_hover_bg: hex(0x32302f),
    tab_text_active: hex(0xfbf1c7),
    tab_text_inactive: hex(0xbdae93),
    tab_text_dim: hex(0x928374),
    selection: [0xfe, 0x80, 0x19, 0x4d],
    close_hover_bg: hex(0xcc241d),
};

const SOLARIZED_THEME: ThemePalette = ThemePalette {
    foreground: hex(0x839496),
    background: hex(0x002b36),
    gradient: [
        (0.00, hex(0x073642)),
        (0.34, hex(0x06303b)),
        (0.72, hex(0x002b36)),
        (1.00, hex(0x001f27)),
    ],
    ansi: [
        hex(0x073642),
        hex(0xdc322f),
        hex(0x859900),
        hex(0xb58900),
        hex(0x268bd2),
        hex(0xd33682),
        hex(0x2aa198),
        hex(0xeee8d5),
        hex(0x586e75),
        hex(0xcb4b16),
        hex(0x586e75),
        hex(0x657b83),
        hex(0x839496),
        hex(0x6c71c4),
        hex(0x93a1a1),
        hex(0xfdf6e3),
    ],
    accent: hex(0x268bd2),
    accent_bright: hex(0x4faee8),
    on_accent: hex(0x002b36),
    tab_bar_bg: hex(0x073642),
    tab_bar_border: hex(0x05262f),
    tab_active_bg: hex(0x0a3b47),
    tab_hover_bg: hex(0x0b404d),
    tab_text_active: hex(0xeee8d5),
    tab_text_inactive: hex(0x93a1a1),
    tab_text_dim: hex(0x586e75),
    selection: [0x26, 0x8b, 0xd2, 0x4d],
    close_hover_bg: hex(0xdc322f),
};

const CATPPUCCIN_THEME: ThemePalette = ThemePalette {
    foreground: hex(0xcdd6f4),
    background: hex(0x1e1e2e),
    gradient: [
        (0.00, hex(0x313244)),
        (0.34, hex(0x2a2a3c)),
        (0.72, hex(0x1e1e2e)),
        (1.00, hex(0x11111b)),
    ],
    ansi: [
        hex(0x45475a),
        hex(0xf38ba8),
        hex(0xa6e3a1),
        hex(0xf9e2af),
        hex(0x89b4fa),
        hex(0xf5c2e7),
        hex(0x94e2d5),
        hex(0xbac2de),
        hex(0x585b70),
        hex(0xf38ba8),
        hex(0xa6e3a1),
        hex(0xf9e2af),
        hex(0x89b4fa),
        hex(0xf5c2e7),
        hex(0x94e2d5),
        hex(0xa6adc8),
    ],
    accent: hex(0x89b4fa),
    accent_bright: hex(0x89dceb),
    on_accent: hex(0x1e1e2e),
    tab_bar_bg: hex(0x181825),
    tab_bar_border: hex(0x11111b),
    tab_active_bg: hex(0x313244),
    tab_hover_bg: hex(0x252537),
    tab_text_active: hex(0xcdd6f4),
    tab_text_inactive: hex(0xa6adc8),
    tab_text_dim: hex(0x6c7086),
    selection: [0x89, 0xb4, 0xfa, 0x4d],
    close_hover_bg: hex(0xf38ba8),
};

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Hash)]
pub enum ThemeId {
    #[default]
    Arch,
    Nord,
    Dracula,
    Gruvbox,
    Solarized,
    Catppuccin,
}

impl ThemeId {
    pub const ALL: [ThemeId; 6] = [
        ThemeId::Arch,
        ThemeId::Nord,
        ThemeId::Dracula,
        ThemeId::Gruvbox,
        ThemeId::Solarized,
        ThemeId::Catppuccin,
    ];

    pub const fn slug(self) -> &'static str {
        match self {
            Self::Arch => "arch",
            Self::Nord => "nord",
            Self::Dracula => "dracula",
            Self::Gruvbox => "gruvbox",
            Self::Solarized => "solarized",
            Self::Catppuccin => "catppuccin",
        }
    }

    pub const fn label(self) -> &'static str {
        match self {
            Self::Arch => "Arch",
            Self::Nord => "Nord",
            Self::Dracula => "Dracula",
            Self::Gruvbox => "Gruvbox",
            Self::Solarized => "Solarized",
            Self::Catppuccin => "Catppuccin",
        }
    }

    pub fn parse(raw: &str) -> Option<Self> {
        match raw.trim().to_ascii_lowercase().as_str() {
            "arch" | "default" => Some(Self::Arch),
            "nord" => Some(Self::Nord),
            "dracula" => Some(Self::Dracula),
            "gruvbox" | "gruvbox-dark" => Some(Self::Gruvbox),
            "solarized" | "solarized-dark" => Some(Self::Solarized),
            "catppuccin" | "catppuccin-mocha" | "mocha" => Some(Self::Catppuccin),
            _ => None,
        }
    }

    pub fn palette(self) -> &'static ThemePalette {
        match self {
            Self::Arch => &ARCH_THEME,
            Self::Nord => &NORD_THEME,
            Self::Dracula => &DRACULA_THEME,
            Self::Gruvbox => &GRUVBOX_THEME,
            Self::Solarized => &SOLARIZED_THEME,
            Self::Catppuccin => &CATPPUCCIN_THEME,
        }
    }
}

pub fn default_palette() -> &'static ThemePalette {
    &ARCH_THEME
}

pub fn indexed_color(index: u8) -> Rgb {
    ARCH_THEME.indexed_color(index)
}

// ---------------------------------------------------------------------------
// Glass effects

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Hash)]
pub enum GlassMode {
    #[default]
    Frosted,
    Clear,
    Smoked,
    Solid,
}

impl GlassMode {
    pub const ALL: [GlassMode; 4] = [
        GlassMode::Frosted,
        GlassMode::Clear,
        GlassMode::Smoked,
        GlassMode::Solid,
    ];

    pub const fn slug(self) -> &'static str {
        match self {
            Self::Frosted => "frosted",
            Self::Clear => "clear",
            Self::Smoked => "smoked",
            Self::Solid => "solid",
        }
    }

    pub const fn label(self) -> &'static str {
        match self {
            Self::Frosted => "Frosted",
            Self::Clear => "Clear",
            Self::Smoked => "Smoked",
            Self::Solid => "Solid",
        }
    }

    pub const fn description(self) -> &'static str {
        match self {
            Self::Frosted => "Translucent frosted glass with a blur hint",
            Self::Clear => "Low-opacity see-through glass",
            Self::Smoked => "Dark tinted translucent glass",
            Self::Solid => "Opaque background",
        }
    }

    pub fn parse(raw: &str) -> Option<Self> {
        match raw.trim().to_ascii_lowercase().as_str() {
            "frosted" | "frost" | "blur" => Some(Self::Frosted),
            "clear" | "transparent" => Some(Self::Clear),
            "smoked" | "smoke" | "tinted" => Some(Self::Smoked),
            "solid" | "opaque" | "none" => Some(Self::Solid),
            _ => None,
        }
    }

    /// Background opacity stored in the framebuffer before compositing.
    pub const fn alpha(self) -> f32 {
        match self {
            Self::Frosted => 0.78,
            Self::Clear => 0.36,
            Self::Smoked => 0.88,
            Self::Solid => 1.0,
        }
    }

    /// Strength of the shader-side frosted grain overlay.
    pub const fn grain(self) -> f32 {
        match self {
            Self::Frosted => 0.045,
            Self::Clear => 0.0,
            Self::Smoked => 0.015,
            Self::Solid => 0.0,
        }
    }

    /// Ask the compositor for backdrop blur (KWin Wayland). The shader grain
    /// still supplies a frosted look on compositors without blur support.
    pub const fn wants_blur(self) -> bool {
        matches!(self, Self::Frosted | Self::Smoked)
    }
}

// ---------------------------------------------------------------------------
// Embedded icons from `Infinitty-icons/`

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Hash)]
pub enum AppIcon {
    #[default]
    Classic,
    NightSky,
    PenPaper,
    Sakura,
    Cyan,
    Yellow,
    Violet,
    Crimson,
    Amethyst,
    Emerald,
    Orchid,
}

impl AppIcon {
    pub const ALL: [AppIcon; 11] = [
        AppIcon::Classic,
        AppIcon::NightSky,
        AppIcon::PenPaper,
        AppIcon::Sakura,
        AppIcon::Cyan,
        AppIcon::Yellow,
        AppIcon::Violet,
        AppIcon::Crimson,
        AppIcon::Amethyst,
        AppIcon::Emerald,
        AppIcon::Orchid,
    ];

    pub const fn slug(self) -> &'static str {
        match self {
            Self::Classic => "classic",
            Self::NightSky => "night-sky",
            Self::PenPaper => "pen-paper",
            Self::Sakura => "sakura",
            Self::Cyan => "cyan",
            Self::Yellow => "yellow",
            Self::Violet => "violet",
            Self::Crimson => "crimson",
            Self::Amethyst => "amethyst",
            Self::Emerald => "emerald",
            Self::Orchid => "orchid",
        }
    }

    pub const fn label(self) -> &'static str {
        match self {
            Self::Classic => "Classic",
            Self::NightSky => "Night sky",
            Self::PenPaper => "Pen & paper",
            Self::Sakura => "Sakura",
            Self::Cyan => "Cyan",
            Self::Yellow => "Yellow",
            Self::Violet => "Violet",
            Self::Crimson => "Crimson",
            Self::Amethyst => "Amethyst",
            Self::Emerald => "Emerald",
            Self::Orchid => "Orchid",
        }
    }

    pub fn parse(raw: &str) -> Option<Self> {
        let normalized = raw.trim().to_ascii_lowercase();
        let normalized = normalized.strip_suffix(".png").unwrap_or(&normalized);
        match normalized {
            "classic" | "default" | "prompt" => Some(Self::Classic),
            "night-sky" | "night_sky" | "nightsky" => Some(Self::NightSky),
            "pen-paper" | "pen_paper" | "penpaper" => Some(Self::PenPaper),
            "sakura" => Some(Self::Sakura),
            "cyan" => Some(Self::Cyan),
            "yellow" => Some(Self::Yellow),
            "violet" => Some(Self::Violet),
            "crimson" => Some(Self::Crimson),
            "amethyst" => Some(Self::Amethyst),
            "emerald" => Some(Self::Emerald),
            "orchid" => Some(Self::Orchid),
            _ => None,
        }
    }

    /// Position in the renderer's 4x3 icon atlas.
    pub const fn atlas_index(self) -> Option<usize> {
        match self {
            Self::Classic => None,
            Self::NightSky => Some(0),
            Self::PenPaper => Some(1),
            Self::Sakura => Some(2),
            Self::Cyan => Some(3),
            Self::Yellow => Some(4),
            Self::Violet => Some(5),
            Self::Crimson => Some(6),
            Self::Amethyst => Some(7),
            Self::Emerald => Some(8),
            Self::Orchid => Some(9),
        }
    }

    pub fn png_bytes(self) -> Option<&'static [u8]> {
        Some(match self {
            Self::Classic => return None,
            Self::NightSky => {
                include_bytes!("../Infinitty-icons/terminal-icon-night-sky.png").as_slice()
            }
            Self::PenPaper => {
                include_bytes!("../Infinitty-icons/terminal-icon-pen-paper.png").as_slice()
            }
            Self::Sakura => {
                include_bytes!("../Infinitty-icons/terminal-icon-sakura.png").as_slice()
            }
            Self::Cyan => include_bytes!("../Infinitty-icons/terminal-icon-cyan.png").as_slice(),
            Self::Yellow => {
                include_bytes!("../Infinitty-icons/terminal-icon-yellow.png").as_slice()
            }
            Self::Violet => include_bytes!(
                "../Infinitty-icons/a_clean_flat_vector_app_icon_logo_on_a_black_bac.png"
            )
            .as_slice(),
            Self::Crimson => include_bytes!(
                "../Infinitty-icons/a_clean_flat_vector_style_icon_on_a_solid_black_b.png"
            )
            .as_slice(),
            Self::Amethyst => include_bytes!(
                "../Infinitty-icons/a_clean_modern_minimalist_app_icon_logo_style.png"
            )
            .as_slice(),
            Self::Emerald => include_bytes!(
                "../Infinitty-icons/a_flat_minimalist_vector_style_app_icon_graphic_o.png"
            )
            .as_slice(),
            Self::Orchid => include_bytes!(
                "../Infinitty-icons/square_app_icon_style_graphic_on_a_black_backgroun.png"
            )
            .as_slice(),
        })
    }
}

/// Layout of the renderer's embedded icon atlas (4 columns x 3 rows).
pub const ICON_ATLAS_COLS: usize = 4;
pub const ICON_ATLAS_ROWS: usize = 3;
pub const ICON_ATLAS_CELL: u32 = 48;
pub const ICON_ATLAS_WIDTH: u32 = ICON_ATLAS_COLS as u32 * ICON_ATLAS_CELL;
pub const ICON_ATLAS_HEIGHT: u32 = ICON_ATLAS_ROWS as u32 * ICON_ATLAS_CELL;

/// Normalised texture coordinates `[u0, v0, u1, v1]` of an icon cell, inset by
/// half a texel to avoid bleeding between neighbouring cells.
pub fn icon_atlas_uv(icon: AppIcon) -> Option<[f32; 4]> {
    let index = icon.atlas_index()?;
    let col = (index % ICON_ATLAS_COLS) as f32;
    let row = (index / ICON_ATLAS_COLS) as f32;
    let cols = ICON_ATLAS_COLS as f32;
    let rows = ICON_ATLAS_ROWS as f32;
    let inset_x = 0.5 / (cols * ICON_ATLAS_CELL as f32);
    let inset_y = 0.5 / (rows * ICON_ATLAS_CELL as f32);
    Some([
        col / cols + inset_x,
        row / rows + inset_y,
        (col + 1.0) / cols - inset_x,
        (row + 1.0) / rows - inset_y,
    ])
}

/// Decode an embedded icon and resize it to `size` x `size` RGBA8.
pub fn decode_icon_rgba(icon: AppIcon, size: u32) -> Result<Vec<u8>, String> {
    let bytes = icon
        .png_bytes()
        .ok_or_else(|| format!("icon '{}' has no bitmap", icon.slug()))?;
    decode_png_rgba(bytes, size, icon.slug())
}

fn decode_png_rgba(bytes: &[u8], size: u32, name: &str) -> Result<Vec<u8>, String> {
    let mut decoder = png::Decoder::new(Cursor::new(bytes));
    decoder.set_transformations(png::Transformations::EXPAND | png::Transformations::STRIP_16);
    let mut reader = decoder
        .read_info()
        .map_err(|e| format!("could not read icon '{name}': {e}"))?;
    let mut buffer = vec![0u8; reader.output_buffer_size()];
    let info = reader
        .next_frame(&mut buffer)
        .map_err(|e| format!("could not decode icon '{name}': {e}"))?;
    let raw = &buffer[..info.buffer_size()];
    let (w, h) = (info.width as usize, info.height as usize);
    if w == 0 || h == 0 {
        return Err(format!("icon '{name}' is empty"));
    }
    let mut rgba = vec![0u8; w * h * 4];
    match info.color_type {
        png::ColorType::Rgba => rgba.copy_from_slice(raw),
        png::ColorType::Rgb => {
            let (pixels, _) = raw.as_chunks::<3>();
            for (index, px) in pixels.iter().enumerate() {
                let out = index * 4;
                rgba[out..out + 3].copy_from_slice(px);
                rgba[out + 3] = 255;
            }
        }
        png::ColorType::Grayscale => {
            for (index, &g) in raw.iter().enumerate() {
                let out = index * 4;
                rgba[out] = g;
                rgba[out + 1] = g;
                rgba[out + 2] = g;
                rgba[out + 3] = 255;
            }
        }
        png::ColorType::GrayscaleAlpha => {
            let (pixels, _) = raw.as_chunks::<2>();
            for (index, px) in pixels.iter().enumerate() {
                let out = index * 4;
                rgba[out] = px[0];
                rgba[out + 1] = px[0];
                rgba[out + 2] = px[0];
                rgba[out + 3] = px[1];
            }
        }
        png::ColorType::Indexed => {
            return Err(format!(
                "icon '{name}' uses an unsupported indexed PNG encoding"
            ));
        }
    }
    Ok(resize_rgba(
        &rgba,
        info.width,
        info.height,
        size.max(1),
        size.max(1),
    ))
}

fn resize_rgba(src: &[u8], sw: u32, sh: u32, dw: u32, dh: u32) -> Vec<u8> {
    let (sw, sh, dw, dh) = (sw as usize, sh as usize, dw as usize, dh as usize);
    if sw == dw && sh == dh {
        return src.to_vec();
    }
    let mut out = vec![0u8; dw * dh * 4];
    if dw >= sw || dh >= sh {
        for y in 0..dh {
            let sy = (y * sh / dh).min(sh - 1);
            for x in 0..dw {
                let sx = (x * sw / dw).min(sw - 1);
                let si = (sy * sw + sx) * 4;
                let di = (y * dw + x) * 4;
                out[di..di + 4].copy_from_slice(&src[si..si + 4]);
            }
        }
        return out;
    }
    for y in 0..dh {
        let y0 = y * sh / dh;
        let y1 = ((y + 1) * sh).div_ceil(dh).clamp(y0 + 1, sh);
        for x in 0..dw {
            let x0 = x * sw / dw;
            let x1 = ((x + 1) * sw).div_ceil(dw).clamp(x0 + 1, sw);
            let mut alpha_sum = 0u32;
            let mut r_sum = 0u32;
            let mut g_sum = 0u32;
            let mut b_sum = 0u32;
            let mut count = 0u32;
            for sy in y0..y1 {
                for sx in x0..x1 {
                    let si = (sy * sw + sx) * 4;
                    let alpha = src[si + 3] as u32;
                    alpha_sum += alpha;
                    r_sum += src[si] as u32 * alpha;
                    g_sum += src[si + 1] as u32 * alpha;
                    b_sum += src[si + 2] as u32 * alpha;
                    count += 1;
                }
            }
            let di = (y * dw + x) * 4;
            if alpha_sum > 0 {
                out[di] = r_sum.checked_div(alpha_sum).unwrap_or(0) as u8;
                out[di + 1] = g_sum.checked_div(alpha_sum).unwrap_or(0) as u8;
                out[di + 2] = b_sum.checked_div(alpha_sum).unwrap_or(0) as u8;
            }
            out[di + 3] = (alpha_sum / count.max(1)) as u8;
        }
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn themes_glass_and_icons_parse_with_unique_slugs() {
        let mut theme_slugs = Vec::new();
        for theme in ThemeId::ALL {
            assert_eq!(ThemeId::parse(theme.slug()), Some(theme));
            assert!(!theme_slugs.contains(&theme.slug()));
            theme_slugs.push(theme.slug());
            assert_eq!(theme.palette().ansi.len(), 16);
        }
        let mut glass_slugs = Vec::new();
        for glass in GlassMode::ALL {
            assert_eq!(GlassMode::parse(glass.slug()), Some(glass));
            assert!(!glass_slugs.contains(&glass.slug()));
            glass_slugs.push(glass.slug());
        }
        let mut icon_slugs = Vec::new();
        for icon in AppIcon::ALL {
            assert_eq!(AppIcon::parse(icon.slug()), Some(icon));
            assert!(!icon_slugs.contains(&icon.slug()));
            icon_slugs.push(icon.slug());
            assert_eq!(icon.png_bytes().is_some(), icon != AppIcon::Classic);
        }
        for parsed in [ThemeId::parse("nope"), ThemeId::parse("azure")] {
            assert!(parsed.is_none());
        }
        assert!(GlassMode::parse("nope").is_none());
        assert!(AppIcon::parse("nope").is_none());
    }

    #[test]
    fn default_palette_keeps_the_arch_look() {
        let palette = default_palette();
        assert_eq!(palette.gradient[0].1, hex(0x272b2f));
        assert_eq!(palette.gradient[3].1, hex(0x020202));
        assert_eq!(palette.accent, hex(0x1793d1));
        assert_eq!(ThemeId::default(), ThemeId::Arch);
        assert_eq!(GlassMode::default(), GlassMode::Frosted);
        assert!(GlassMode::Frosted.wants_blur());
        assert!(GlassMode::Frosted.alpha() < 1.0);
        assert_eq!(GlassMode::Solid.alpha(), 1.0);
        assert_eq!(AppIcon::default(), AppIcon::Classic);
    }

    #[test]
    fn every_embedded_icon_decodes_to_rgba() {
        for icon in AppIcon::ALL {
            if icon == AppIcon::Classic {
                continue;
            }
            let rgba = decode_icon_rgba(icon, 16).unwrap_or_else(|e| panic!("{e}"));
            assert_eq!(rgba.len(), 16 * 16 * 4);
            assert!(rgba.as_chunks::<4>().0.iter().any(|px| px[3] > 0));
        }
    }
}
