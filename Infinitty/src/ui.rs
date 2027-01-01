// Infinitty - layout, hit testing, selection and GPU scene construction.
// SPDX-License-Identifier: MIT

use crate::render::{
    FontFamily, FontMetrics, ImageQuad, Label, Rect, RowRun, RowSpec, Scene, TextAlign,
};
use crate::terminal::{Attrs, Color, CursorStyle, Emulator};
use crate::theme;

// ---------------------------------------------------------------------------
// Logical (unscaled) layout constants.

pub const CHROME_H: f32 = 32.0;
pub const WIN_BTN_W: f32 = 36.0;
pub const WIN_BTNS_TOTAL: f32 = WIN_BTN_W * 3.0;
pub const WORDMARK_W: f32 = 112.0;
pub const PLUS_BTN: f32 = 22.0;
pub const PLUS_AREA: f32 = 28.0;
pub const TAB_TOP: f32 = 4.0;
pub const TAB_MAX_W: f32 = 168.0;
pub const PAD_X: f32 = 16.0;
pub const PAD_TOP: f32 = 12.0;
pub const PAD_BOTTOM: f32 = 12.0;

pub const FONT_SIZE_DEFAULT: f32 = 15.0;
pub const FONT_SIZE_MIN: f32 = 9.0;
pub const FONT_SIZE_MAX: f32 = 30.0;

// ---------------------------------------------------------------------------
// Selection model (coordinates are global lines: scrollback + live screen).

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct CellPos {
    pub line: usize,
    pub col: usize,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Selection {
    pub anchor: CellPos,
    pub head: CellPos,
}

impl Selection {
    pub fn new(anchor: CellPos, head: CellPos) -> Self {
        Self { anchor, head }
    }

    pub fn normalized(&self) -> (CellPos, CellPos) {
        let (a, b) = (self.anchor, self.head);
        if (a.line, a.col) <= (b.line, b.col) {
            (a, b)
        } else {
            (b, a)
        }
    }

    /// A plain click produces a collapsed selection, which the app discards
    /// on release. A single-cell word/line selection is still a real range.
    pub fn is_caret(&self) -> bool {
        self.anchor == self.head
    }

    /// Is the cell at `(line, col)` inside the selection (inclusive)?
    pub fn contains(&self, line: usize, col: usize) -> bool {
        let (start, end) = self.normalized();
        if line < start.line || line > end.line {
            return false;
        }
        if start.line == end.line {
            return col >= start.col && col <= end.col;
        }
        if line == start.line {
            return col >= start.col;
        }
        if line == end.line {
            return col <= end.col;
        }
        true
    }

    /// Selected text: physical lines are trimmed and newline-terminated,
    /// soft-wrapped lines are joined without an inserted newline.
    pub fn text(&self, emu: &Emulator) -> String {
        let (start, end) = self.normalized();
        let mut out = String::new();
        for line in start.line..=end.line {
            let Some((cells, wrapped)) = emu.global_line(line) else {
                break;
            };
            let first = if line == start.line {
                start.col.min(cells.len())
            } else {
                0
            };
            let last = if line == end.line {
                (end.col + 1).min(cells.len())
            } else {
                cells.len()
            };
            let mut chunk = String::new();
            if first < last {
                for cell in &cells[first..last] {
                    if cell.width == 0 {
                        continue;
                    }
                    chunk.push(cell.ch);
                    for &mark in cell.combining.iter().take(cell.combining_len as usize) {
                        chunk.push(mark);
                    }
                }
            }
            if line == end.line {
                out.push_str(chunk.trim_end());
            } else if wrapped {
                out.push_str(&chunk);
            } else {
                out.push_str(chunk.trim_end());
                out.push('\n');
            }
        }
        out
    }

    /// Word (or punctuation run) selection for double-click.
    pub fn word_at(emu: &Emulator, line: usize, col: usize) -> Option<Selection> {
        let (cells, _) = emu.global_line(line)?;
        if col >= cells.len() {
            return None;
        }
        let mut c = col;
        while c > 0 && cells[c].width == 0 {
            c -= 1;
        }
        if c >= cells.len() {
            return None;
        }
        let ch = cells[c].ch;
        if ch.is_whitespace() {
            return None;
        }
        let class = |ch: char| -> u8 {
            if ch.is_alphanumeric() || ch == '_' {
                0
            } else {
                1
            }
        };
        let target = class(ch);
        let mut start = c;
        while start > 0 {
            let prev = start - 1;
            if cells[prev].width == 0 {
                start = prev;
                continue;
            }
            if class(cells[prev].ch) != target {
                break;
            }
            start = prev;
        }
        let mut end = c;
        while end + 1 < cells.len() {
            let next = end + 1;
            if cells[next].width == 0 {
                end = next;
                continue;
            }
            if class(cells[next].ch) != target {
                break;
            }
            end = next;
        }
        Some(Selection::new(
            CellPos { line, col: start },
            CellPos { line, col: end },
        ))
    }

    /// Whole-line selection for triple-click.
    pub fn line_at(emu: &Emulator, line: usize) -> Option<Selection> {
        let (cells, _) = emu.global_line(line)?;
        if cells.is_empty() {
            return None;
        }
        Some(Selection::new(
            CellPos { line, col: 0 },
            CellPos {
                line,
                col: cells.len() - 1,
            },
        ))
    }
}

// ---------------------------------------------------------------------------
// Layout & hit testing (all physical pixels unless noted).

#[derive(Clone, Debug)]
pub struct TabRect {
    pub x: f32,
    pub w: f32,
    pub close: [f32; 4],
    pub close_visible: bool,
}

#[derive(Clone, Debug)]
pub struct TabBarLayout {
    pub h: f32,
    pub tab_top: f32,
    pub tabs: Vec<TabRect>,
    pub tabs_end: f32,
    pub plus: [f32; 4],
    pub win_min: [f32; 4],
    pub win_max: [f32; 4],
    pub win_close: [f32; 4],
    pub mark: [f32; 4],
    pub wordmark_clip: [i32; 4],
}

#[derive(Clone, Debug)]
pub struct ExitLayout {
    pub rect: [f32; 4],
    pub button: [f32; 4],
    pub text_x: f32,
    pub title_y: f32,
    pub detail_y: f32,
    pub max_text_w: f32,
    pub button_label_y: f32,
}

#[derive(Clone, Debug)]
pub struct ExitContent<'a> {
    pub title: &'a str,
    pub detail: &'a str,
}

#[derive(Clone, Debug)]
pub struct Layout {
    pub scale: f32,
    pub width: u32,
    pub height: u32,
    pub logical_w: f32,
    pub logical_h: f32,
    pub chrome_h: f32,
    pub bar: TabBarLayout,
    pub grid_x: f32,
    pub grid_y: f32,
    pub grid_clip: [i32; 4],
    pub cell_w: f32,
    pub cell_h: f32,
    pub cols: usize,
    pub rows: usize,
    pub scrollbar_track: [f32; 4],
    pub exit: Option<ExitLayout>,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Hit {
    None,
    Tab(usize),
    TabClose(usize),
    NewTab,
    WinMin,
    WinMax,
    WinClose,
    DragBar,
    Customize,
    CustomizePanel,
    CustomizeClose,
    CustomizeTheme(usize),
    CustomizeGlass(usize),
    CustomizeIcon(usize),
    Grid,
    Scrollbar,
    ExitRestart,
}

impl Hit {
    pub fn is_button(&self) -> bool {
        matches!(
            self,
            Hit::Tab(_)
                | Hit::TabClose(_)
                | Hit::NewTab
                | Hit::WinMin
                | Hit::WinMax
                | Hit::WinClose
                | Hit::Customize
                | Hit::CustomizeClose
                | Hit::CustomizeTheme(_)
                | Hit::CustomizeGlass(_)
                | Hit::CustomizeIcon(_)
                | Hit::Scrollbar
                | Hit::ExitRestart
        )
    }
}

pub fn compute_layout(
    width: u32,
    height: u32,
    scale: f32,
    metrics: &FontMetrics,
    tab_count: usize,
    exit_visible: bool,
) -> Layout {
    let scale = scale.max(0.25);
    let wf = width as f32;
    let hf = height as f32;
    let lw = wf / scale;
    let lh = hf / scale;
    let chrome_h = (CHROME_H * scale).round().min(hf);

    // Terminal grid geometry.
    let pad_x = (PAD_X * scale).round();
    let pad_top = (PAD_TOP * scale).round();
    let pad_bottom = (PAD_BOTTOM * scale).round();
    let cell_w = metrics.cell_width.max(1.0);
    let cell_h = metrics.cell_height.max(1.0);
    let avail_w = (wf - 2.0 * pad_x).max(cell_w * 2.0);
    let avail_h = (hf - chrome_h - pad_top - pad_bottom).max(cell_h);
    let cols = ((avail_w / cell_w).floor() as usize).clamp(2, 1000);
    let rows = ((avail_h / cell_h).floor() as usize).clamp(1, 500);
    let grid_x = pad_x;
    let grid_y = chrome_h + pad_top;
    let grid_clip = [
        grid_x.floor() as i32,
        grid_y.floor() as i32,
        (grid_x + cols as f32 * cell_w).ceil() as i32,
        (grid_y + rows as f32 * cell_h).ceil() as i32,
    ];

    // Title bar: wordmark, tabs, plus button, window buttons.
    let start_x = WORDMARK_W;
    let end_x = (lw - WIN_BTNS_TOTAL - 4.0).max(start_x + PLUS_AREA + 20.0);
    let avail_tabs = (end_x - start_x - PLUS_AREA).max(20.0);
    let n = tab_count.max(1) as f32;
    let tab_w_l = (avail_tabs / n).clamp(14.0, TAB_MAX_W);
    let tab_w = tab_w_l * scale;
    let tab_top = (TAB_TOP * scale).round();
    let tab_y0 = tab_top;
    let tab_x0 = start_x * scale;
    let close_sz = (20.0 * scale).min(tab_w * 0.45);
    let close_y = ((CHROME_H - 20.0) * 0.5 * scale).round().max(0.0);
    let mut tabs = Vec::with_capacity(tab_count);
    for i in 0..tab_count {
        let x = tab_x0 + i as f32 * tab_w;
        tabs.push(TabRect {
            x,
            w: tab_w,
            close: [
                x + tab_w - close_sz - 3.0 * scale,
                close_y,
                close_sz,
                close_sz,
            ],
            close_visible: tab_w >= 46.0 * scale,
        });
    }
    let tabs_end = tab_x0 + tab_count as f32 * tab_w;
    let plus_sz = PLUS_BTN * scale;
    let plus_x = (tabs_end + 6.0 * scale).max(6.0 * scale);
    let plus_y = ((CHROME_H - PLUS_BTN) * 0.5 * scale).round();
    let plus = [plus_x, plus_y, plus_sz, plus_sz];

    let btn_w = WIN_BTN_W * scale;
    let win_close = [(wf - btn_w).max(0.0), 0.0, btn_w, chrome_h];
    let win_max = [(wf - 2.0 * btn_w).max(0.0), 0.0, btn_w, chrome_h];
    let win_min = [(wf - 3.0 * btn_w).max(0.0), 0.0, btn_w, chrome_h];

    let mark = [
        13.0 * scale,
        ((CHROME_H - 20.0) * 0.5 * scale).round(),
        20.0 * scale,
        20.0 * scale,
    ];
    let wordmark_clip = [
        0,
        0,
        (WORDMARK_W * scale).ceil() as i32,
        chrome_h.ceil() as i32,
    ];

    let bar = TabBarLayout {
        h: chrome_h,
        tab_top: tab_y0,
        tabs,
        tabs_end,
        plus,
        win_min,
        win_max,
        win_close,
        mark,
        wordmark_clip,
    };

    // Scrollbar track sits in the right padding.
    let sb_w = (5.0 * scale).max(3.0);
    let sb_x = (wf - 7.0 * scale - sb_w).max(grid_x + 1.0);
    let sb_h = (rows as f32 * cell_h - 4.0 * scale).max(8.0);
    let scrollbar_track = [sb_x, grid_y + 2.0 * scale, sb_w, sb_h];

    // Exit notice card near the bottom of the terminal.
    let exit = if exit_visible {
        let card_w_l = (lw - 32.0).clamp(180.0, 440.0);
        let card_h_l = 64.0;
        let x_l = (lw - card_w_l) * 0.5;
        let y_l = (lh - card_h_l - 20.0).max(CHROME_H + 8.0);
        let rect = [x_l * scale, y_l * scale, card_w_l * scale, card_h_l * scale];
        let btn_w_l = 86.0;
        let btn_h_l = 30.0;
        let button = [
            (x_l + card_w_l - btn_w_l - 14.0) * scale,
            (y_l + (card_h_l - btn_h_l) * 0.5) * scale,
            btn_w_l * scale,
            btn_h_l * scale,
        ];
        let text_x = (x_l + 22.0) * scale;
        let max_text_w = ((card_w_l - 22.0 - btn_w_l - 14.0 - 14.0) * scale).max(40.0);
        let title_y = (y_l + 11.0) * scale;
        let detail_y = (y_l + 34.0) * scale;
        let button_label_y = (y_l + (card_h_l - 17.0) * 0.5) * scale;
        Some(ExitLayout {
            rect,
            button,
            text_x,
            title_y,
            detail_y,
            max_text_w,
            button_label_y,
        })
    } else {
        None
    };

    Layout {
        scale,
        width,
        height,
        logical_w: lw,
        logical_h: lh,
        chrome_h,
        bar,
        grid_x,
        grid_y,
        grid_clip,
        cell_w,
        cell_h,
        cols,
        rows,
        scrollbar_track,
        exit,
    }
}

#[inline]
fn in_rect(x: f32, y: f32, r: [f32; 4]) -> bool {
    x >= r[0] && x < r[0] + r[2] && y >= r[1] && y < r[1] + r[3]
}

pub fn hit_test(layout: &Layout, x: f32, y: f32) -> Hit {
    if let Some(exit) = &layout.exit {
        if in_rect(x, y, exit.button) {
            return Hit::ExitRestart;
        }
    }
    if y < layout.chrome_h {
        let bar = &layout.bar;
        if in_rect(x, y, bar.win_close) {
            return Hit::WinClose;
        }
        if in_rect(x, y, bar.win_max) {
            return Hit::WinMax;
        }
        if in_rect(x, y, bar.win_min) {
            return Hit::WinMin;
        }
        for (i, tab) in bar.tabs.iter().enumerate() {
            if x >= tab.x && x < tab.x + tab.w {
                if tab.close_visible && in_rect(x, y, tab.close) {
                    return Hit::TabClose(i);
                }
                return Hit::Tab(i);
            }
        }
        if in_rect(x, y, bar.plus) {
            return Hit::NewTab;
        }
        if x < WORDMARK_W * layout.scale {
            return Hit::Customize;
        }
        return Hit::DragBar;
    }
    if in_rect(x, y, layout.scrollbar_track) {
        return Hit::Scrollbar;
    }
    let gx = layout.grid_x;
    let gy = layout.grid_y;
    let gw = layout.cols as f32 * layout.cell_w;
    let gh = layout.rows as f32 * layout.cell_h;
    if x >= gx && x < gx + gw && y >= gy && y < gy + gh {
        Hit::Grid
    } else {
        Hit::None
    }
}

/// Geometry of the customization picker overlay (physical pixels).
#[derive(Clone, Debug)]
pub struct CustomizeLayout {
    pub scale: f32,
    pub panel: [f32; 4],
    pub close: [f32; 4],
    pub title_y: f32,
    pub themes_label_y: f32,
    pub glass_label_y: f32,
    pub icons_label_y: f32,
    pub themes: Vec<[f32; 4]>,
    pub glasses: Vec<[f32; 4]>,
    pub icons: Vec<[f32; 4]>,
}

/// Deterministic picker layout derived from the window geometry so drawing and
/// hit testing always agree.
pub fn customize_layout(layout: &Layout) -> CustomizeLayout {
    let s = layout.scale;
    let lw = layout.logical_w;
    let lh = layout.logical_h;
    let panel_w = (lw - 20.0).clamp(240.0, 320.0);
    let panel_h = 290.0;
    let x = 10.0f32.min(lw - panel_w - 4.0).max(4.0);
    let y = (CHROME_H + 6.0).min((lh - panel_h - 4.0).max(4.0));
    let panel = [x * s, y * s, panel_w * s, panel_h * s];
    let pad = 14.0;
    let close_l = 22.0;
    let close = [
        (x + panel_w - pad + 2.0 - close_l) * s,
        (y + 8.0) * s,
        close_l * s,
        close_l * s,
    ];
    let chips_x = x + pad;
    let chips_w = panel_w - 2.0 * pad;
    let title_y = (y + 12.0) * s;
    let themes_label_y = (y + 42.0) * s;
    let chips_top = y + 60.0;
    let chip_h = 26.0;
    let gap = 6.0;
    let tw = (chips_w - 2.0 * gap) / 3.0;
    let mut themes = Vec::with_capacity(theme::ThemeId::ALL.len());
    for i in 0..theme::ThemeId::ALL.len() {
        let col = (i % 3) as f32;
        let row = (i / 3) as f32;
        themes.push([
            (chips_x + col * (tw + gap)) * s,
            (chips_top + row * (chip_h + gap)) * s,
            tw * s,
            chip_h * s,
        ]);
    }
    let glass_top = chips_top + 2.0 * chip_h + gap + 22.0;
    let glass_label_y = (glass_top - 17.0) * s;
    let gw = (chips_w - 3.0 * gap) / 4.0;
    let mut glasses = Vec::with_capacity(theme::GlassMode::ALL.len());
    for i in 0..theme::GlassMode::ALL.len() {
        glasses.push([
            (chips_x + i as f32 * (gw + gap)) * s,
            glass_top * s,
            gw * s,
            chip_h * s,
        ]);
    }
    let icons_top = glass_top + chip_h + 26.0;
    let icons_label_y = (icons_top - 17.0) * s;
    let iw = (chips_w - 5.0 * gap) / 6.0;
    let ih = 38.0;
    let mut icons = Vec::with_capacity(theme::AppIcon::ALL.len());
    for i in 0..theme::AppIcon::ALL.len() {
        let col = (i % 6) as f32;
        let row = (i / 6) as f32;
        icons.push([
            (chips_x + col * (iw + gap)) * s,
            (icons_top + row * (ih + gap)) * s,
            iw * s,
            ih * s,
        ]);
    }
    CustomizeLayout {
        scale: s,
        panel,
        close,
        title_y,
        themes_label_y,
        glass_label_y,
        icons_label_y,
        themes,
        glasses,
        icons,
    }
}

/// Hit test the open customization picker. Returns `None` when the point is
/// outside the panel (clicking there closes the picker).
pub fn customize_hit(layout: &Layout, x: f32, y: f32) -> Option<Hit> {
    let c = customize_layout(layout);
    if in_rect(x, y, c.close) {
        return Some(Hit::CustomizeClose);
    }
    for (i, r) in c.themes.iter().enumerate() {
        if in_rect(x, y, *r) {
            return Some(Hit::CustomizeTheme(i));
        }
    }
    for (i, r) in c.glasses.iter().enumerate() {
        if in_rect(x, y, *r) {
            return Some(Hit::CustomizeGlass(i));
        }
    }
    for (i, r) in c.icons.iter().enumerate() {
        if in_rect(x, y, *r) {
            return Some(Hit::CustomizeIcon(i));
        }
    }
    if in_rect(x, y, c.panel) {
        return Some(Hit::CustomizePanel);
    }
    None
}

/// Cell under a physical position, clamped to the grid when nearby.
pub fn cell_at(layout: &Layout, x: f32, y: f32) -> Option<(usize, usize)> {
    let gx = layout.grid_x;
    let gy = layout.grid_y;
    if x < gx || y < gy {
        return None;
    }
    let col = ((x - gx) / layout.cell_w).floor() as isize;
    let row = ((y - gy) / layout.cell_h).floor() as isize;
    if col < 0 || row < 0 || col as usize >= layout.cols || row as usize >= layout.rows {
        None
    } else {
        Some((row as usize, col as usize))
    }
}

/// Cell under a physical position, clamped into the grid (used while
/// drag-selecting past the window edges).
pub fn cell_at_clamped(layout: &Layout, x: f32, y: f32) -> (usize, usize) {
    let col = ((x - layout.grid_x) / layout.cell_w).floor() as isize;
    let row = ((y - layout.grid_y) / layout.cell_h).floor() as isize;
    let col = col.clamp(0, layout.cols.saturating_sub(1) as isize) as usize;
    let row = row.clamp(0, layout.rows.saturating_sub(1) as isize) as usize;
    (row, col)
}

fn thumb_geometry(layout: &Layout, total_lines: usize) -> Option<(f32, f32, f32)> {
    if total_lines <= layout.rows {
        return None;
    }
    let track = layout.scrollbar_track;
    let visible = layout.rows as f32;
    let total = total_lines.max(1) as f32;
    let thumb_h = (track[3] * visible / total)
        .max(26.0 * layout.scale)
        .min(track[3]);
    let travel = (track[3] - thumb_h).max(1.0);
    Some((thumb_h, travel, track[1]))
}

/// Thumb rect for the scrollback scrollbar, or `None` when it is not needed.
pub fn scrollbar_thumb(layout: &Layout, total_lines: usize, offset: usize) -> Option<[f32; 4]> {
    let (thumb_h, travel, top) = thumb_geometry(layout, total_lines)?;
    let max_offset = total_lines - layout.rows;
    let frac = (offset.min(max_offset) as f32 / max_offset as f32).clamp(0.0, 1.0);
    // offset 0 is the live bottom; the thumb sits at the bottom of the track.
    let y = top + travel * (1.0 - frac);
    Some([
        layout.scrollbar_track[0],
        y,
        layout.scrollbar_track[2],
        thumb_h,
    ])
}

/// Convert a pointer position on the scrollbar track into a scroll offset.
/// `grab_dy` is the pointer offset from the top of the thumb when the drag began.
pub fn offset_from_scrollbar(
    layout: &Layout,
    total_lines: usize,
    pointer_y: f32,
    grab_dy: f32,
) -> usize {
    let Some((_thumb_h, travel, top)) = thumb_geometry(layout, total_lines) else {
        return 0;
    };
    let thumb_top = (pointer_y - grab_dy).clamp(top, top + travel);
    let frac_from_bottom = 1.0 - (thumb_top - top) / travel;
    let max_offset = total_lines - layout.rows;
    (frac_from_bottom * max_offset as f32)
        .round()
        .clamp(0.0, max_offset as f32) as usize
}

// ---------------------------------------------------------------------------
// Scene construction.

#[derive(Clone, Debug)]
pub struct TabInfo<'a> {
    pub title: &'a str,
    pub active: bool,
    pub bell: bool,
}

#[derive(Clone, Copy, Debug)]
pub struct CursorInfo {
    pub row: usize,
    pub col: usize,
    pub style: CursorStyle,
    /// Blink phase: false hides a blinking cursor this frame.
    pub on: bool,
    pub focused: bool,
    /// False when the cursor should not be drawn at all.
    pub visible: bool,
}

pub struct FrameInput<'a> {
    pub layout: &'a Layout,
    pub tabs: &'a [TabInfo<'a>],
    pub emulator: &'a Emulator,
    pub scroll_offset: usize,
    pub selection: Option<Selection>,
    pub cursor: CursorInfo,
    pub hover: Hit,
    pub exit: Option<ExitContent<'a>>,
    pub preedit: Option<&'a str>,
    pub theme: theme::ThemeId,
    pub glass: theme::GlassMode,
    pub icon: theme::AppIcon,
    pub customize: bool,
}

/// Resolve a cell's foreground and background, applying reverse video and dim.
fn resolve_colors(
    palette: &theme::ThemePalette,
    attrs: &Attrs,
) -> (theme::Rgb, Option<theme::Rgb>) {
    let mut fg = match attrs.fg {
        Color::Default => palette.foreground,
        Color::Indexed(i) => palette.indexed_color(i),
        Color::Rgb(r, g, b) => [r, g, b],
    };
    let mut bg = match attrs.bg {
        Color::Default => None,
        Color::Indexed(i) => Some(palette.indexed_color(i)),
        Color::Rgb(r, g, b) => Some([r, g, b]),
    };
    if attrs.has(Attrs::REVERSE) {
        let old_fg = fg;
        fg = bg.unwrap_or(palette.background);
        bg = Some(old_fg);
    }
    if attrs.has(Attrs::DIM) {
        fg = theme::dim(fg);
    }
    (fg, bg)
}

fn rgba(rgb: theme::Rgb, alpha: u8) -> [u8; 4] {
    [rgb[0], rgb[1], rgb[2], alpha]
}

/// Trim trailing plain spaces from the runs of a row.
fn trim_runs(runs: &mut Vec<RowRun>) {
    while let Some(last) = runs.last_mut() {
        let trimmed = last.text.trim_end_matches(' ').len();
        if trimmed == 0 {
            runs.pop();
        } else {
            if trimmed != last.text.len() {
                last.text.truncate(trimmed);
            }
            break;
        }
    }
}

/// Build the complete scene for one frame.
pub fn build_scene(input: &FrameInput) -> Scene {
    let mut scene = Scene::new();
    scene.theme = input.theme;
    scene.glass = input.glass;
    let palette = input.theme.palette();
    let l = input.layout;
    let s = l.scale;
    let wf = l.width as f32;
    let chrome_h = l.chrome_h;
    let hover = input.hover;

    // ------------------------------------------------------------------ chrome
    scene
        .rects
        .push(Rect::solid(0.0, 0.0, wf, chrome_h, palette.tab_bar_bg, 0.0));
    let sep_h = (1.0 * s).max(1.0);
    scene.rects.push(Rect::solid(
        0.0,
        chrome_h - sep_h,
        wf,
        sep_h,
        palette.tab_bar_border,
        0.0,
    ));

    // Wordmark: selected app icon (or the classic ">_" prompt), then the name.
    let mark = l.bar.mark;
    if hover == Hit::Customize {
        scene.rects.push(Rect::solid(
            4.0 * s,
            (mark[1] - 2.0 * s).max(0.0),
            (WORDMARK_W - 8.0) * s,
            mark[3] + 4.0 * s,
            palette.tab_hover_bg,
            6.0 * s,
        ));
    }
    match theme::icon_atlas_uv(input.icon) {
        Some(uv) => scene.images.push(ImageQuad {
            rect: mark,
            uv,
            tint: [1.0, 1.0, 1.0, 1.0],
            radius: 5.5 * s,
        }),
        None => {
            scene.rects.push(Rect::solid(
                mark[0],
                mark[1],
                mark[2],
                mark[3],
                palette.accent,
                5.5 * s,
            ));
            scene.labels.push(Label {
                slot: 901,
                text: ">_".to_string(),
                x: mark[0],
                y: mark[1],
                box_w: mark[2],
                max_width: None,
                size: 12.0 * s,
                line_h: mark[3],
                color: rgba(palette.on_accent, 255),
                bold: true,
                family: FontFamily::Mono,
                align: TextAlign::Center,
                clip: l.bar.wordmark_clip,
            });
        }
    }
    let word_x = 39.0 * s;
    let word_w = (l.bar.wordmark_clip[2] as f32 - word_x - 4.0 * s).max(20.0);
    scene.labels.push(Label {
        slot: 902,
        text: "Infinitty".to_string(),
        x: word_x,
        y: ((CHROME_H - 18.0) * 0.5 * s).round(),
        box_w: word_w,
        max_width: Some(word_w),
        size: 14.5 * s,
        line_h: 18.0 * s,
        color: rgba(palette.foreground, 255),
        bold: true,
        family: FontFamily::Sans,
        align: TextAlign::Left,
        clip: l.bar.wordmark_clip,
    });

    // Tabs.
    let tab_top = l.bar.tab_top;
    let title_y = ((CHROME_H - 18.0) * 0.5 * s).round();
    let dot_sz = 6.0 * s;
    let dot_y = ((CHROME_H - 6.0) * 0.5 * s).round();
    for (i, tab) in l.bar.tabs.iter().enumerate() {
        let Some(info) = input.tabs.get(i) else {
            continue;
        };
        let x = tab.x;
        let tw = tab.w;
        let hovered = matches!(hover, Hit::Tab(j) | Hit::TabClose(j) if j == i);
        let close_hovered = hover == Hit::TabClose(i);
        let active = info.active;
        let ix = x + 2.0 * s;
        let iw = (tw - 4.0 * s).max(1.0);

        if active {
            let r = (8.0 * s).min(iw * 0.25).min((chrome_h - tab_top) * 0.5);
            // Rounded top corners; the lower part is square so the tab merges
            // seamlessly into the terminal gradient below the bar.
            scene.rects.push(Rect::solid(
                ix,
                tab_top,
                iw,
                r * 2.0,
                palette.tab_active_bg,
                r,
            ));
            let lower_y = tab_top + r;
            if chrome_h > lower_y {
                scene.rects.push(Rect::solid(
                    ix,
                    lower_y,
                    iw,
                    chrome_h - lower_y,
                    palette.tab_active_bg,
                    0.0,
                ));
            }
            // Arch-blue accent cap on the active tab.
            let cap_w = (tw - 28.0 * s).clamp(8.0 * s, 64.0 * s);
            scene.rects.push(Rect::solid(
                x + (tw - cap_w) * 0.5,
                tab_top,
                cap_w,
                (2.5 * s).max(2.0),
                palette.accent,
                1.25 * s,
            ));
        } else if hovered {
            let top = tab_top + 1.0 * s;
            let bottom = chrome_h - 2.0 * s;
            if bottom > top {
                scene.rects.push(Rect::solid(
                    ix,
                    top,
                    iw,
                    bottom - top,
                    palette.tab_hover_bg,
                    7.0 * s,
                ));
            }
        }

        // Title dot + label.
        let show_dot = tw >= 64.0 * s;
        let dot_x = x + 12.0 * s;
        if show_dot {
            let dot_color = if active {
                palette.accent_bright
            } else if hovered {
                [0x8d, 0x98, 0xa3]
            } else {
                [0x5e, 0x69, 0x74]
            };
            scene.rects.push(Rect::solid(
                dot_x,
                dot_y,
                dot_sz,
                dot_sz,
                dot_color,
                dot_sz * 0.5,
            ));
        }

        let close_reserved = if tab.close_visible { 24.0 * s } else { 0.0 };
        let text_x = x + if show_dot { 23.0 * s } else { 10.0 * s };
        let text_w = (x + tw - close_reserved - 5.0 * s - text_x).max(0.0);
        if text_w > 9.0 * s && iw > 20.0 * s {
            let color = if active {
                palette.tab_text_active
            } else if hovered {
                [0xb4, 0xbc, 0xc5]
            } else {
                palette.tab_text_inactive
            };
            scene.labels.push(Label {
                slot: 1000 + i as u64,
                text: info.title.to_string(),
                x: text_x,
                y: title_y,
                box_w: text_w,
                max_width: Some(text_w),
                size: 13.0 * s,
                line_h: 18.0 * s,
                color: rgba(color, 255),
                bold: active,
                family: FontFamily::Sans,
                align: TextAlign::Left,
                clip: [
                    x.floor() as i32,
                    0,
                    (x + tw).ceil() as i32,
                    (chrome_h + 1.0) as i32,
                ],
            });
        }

        // Close button (active or hovered tabs only).
        if tab.close_visible && (active || hovered) {
            let r = tab.close;
            if close_hovered {
                scene.rects.push(Rect::solid(
                    r[0],
                    r[1],
                    r[2],
                    r[3],
                    palette.close_hover_bg,
                    5.0 * s,
                ));
            }
            let icon_color = if close_hovered {
                [255, 255, 255, 255]
            } else if active {
                [0xbb, 0xc3, 0xcb, 255]
            } else {
                [0x9a, 0xa4, 0xae, 255]
            };
            let cx = r[0] + r[2] * 0.5;
            let cy = r[1] + r[3] * 0.5;
            let len = 8.2 * s;
            let thick = (1.5 * s).max(1.2);
            let half = std::f32::consts::FRAC_PI_4;
            scene.rects.push(Rect::rotated(
                cx - len * 0.5,
                cy - thick * 0.5,
                len,
                thick,
                icon_color,
                thick * 0.5,
                half,
            ));
            scene.rects.push(Rect::rotated(
                cx - len * 0.5,
                cy - thick * 0.5,
                len,
                thick,
                icon_color,
                thick * 0.5,
                -half,
            ));
        } else if info.bell && !active && !hovered && tab.close_visible {
            // Unread bell indicator for background tabs.
            let b = 6.0 * s;
            scene.rects.push(Rect::solid(
                x + tw - b - 10.0 * s,
                dot_y,
                b,
                b,
                [0xf0, 0xa8, 0x30],
                b * 0.5,
            ));
        }
    }

    // "+" new-tab button.
    let plus = l.bar.plus;
    let plus_hover = hover == Hit::NewTab;
    if plus_hover {
        scene.rects.push(Rect::solid(
            plus[0],
            plus[1],
            plus[2],
            plus[3],
            [0x2b, 0x30, 0x37],
            6.0 * s,
        ));
    }
    let plus_col = if plus_hover {
        [0xe6, 0xeb, 0xf0, 255]
    } else {
        [0x98, 0xa2, 0xad, 255]
    };
    let pcx = plus[0] + plus[2] * 0.5;
    let pcy = plus[1] + plus[3] * 0.5;
    let p_arm = 6.0 * s;
    let p_thick = (1.6 * s).max(1.2);
    scene.rects.push(Rect::fill(
        pcx - p_thick * 0.5,
        pcy - p_arm,
        p_thick,
        p_arm * 2.0,
        plus_col,
        p_thick * 0.5,
    ));
    scene.rects.push(Rect::fill(
        pcx - p_arm,
        pcy - p_thick * 0.5,
        p_arm * 2.0,
        p_thick,
        plus_col,
        p_thick * 0.5,
    ));

    // Window controls: minimize, maximize, close.
    let icon_dim = [0xc9, 0xd0, 0xd7, 255];
    let icon_bright = [255, 255, 255, 255];
    for (hit, r, kind) in [
        (Hit::WinMin, l.bar.win_min, 0u8),
        (Hit::WinMax, l.bar.win_max, 1u8),
        (Hit::WinClose, l.bar.win_close, 2u8),
    ] {
        let is_hover = hover == hit;
        let (bg, col) = match kind {
            2 => {
                if is_hover {
                    (Some(palette.close_hover_bg), icon_bright)
                } else {
                    (None, icon_dim)
                }
            }
            _ => {
                if is_hover {
                    (Some([0x2b, 0x30, 0x37]), icon_bright)
                } else {
                    (None, icon_dim)
                }
            }
        };
        if let Some(bg) = bg {
            scene
                .rects
                .push(Rect::solid(r[0], r[1], r[2], r[3], bg, 0.0));
        }
        let cx = r[0] + r[2] * 0.5;
        let cy = r[1] + r[3] * 0.5;
        match kind {
            0 => {
                // Minimize: a single horizontal stroke.
                let len = 11.0 * s;
                let thick = (1.5 * s).max(1.2);
                scene.rects.push(Rect::fill(
                    cx - len * 0.5,
                    cy - thick * 0.5,
                    len,
                    thick,
                    col,
                    thick * 0.5,
                ));
            }
            1 => {
                // Maximize: a small outlined square.
                let size = 10.0 * s;
                let stroke = (1.5 * s).max(1.2);
                scene.rects.push(Rect::stroke(
                    cx - size * 0.5,
                    cy - size * 0.5,
                    size,
                    size,
                    col,
                    2.0 * s,
                    stroke,
                ));
            }
            _ => {
                // Close: two diagonal strokes.
                let len = 11.0 * s;
                let thick = (1.5 * s).max(1.2);
                let half = std::f32::consts::FRAC_PI_4;
                scene.rects.push(Rect::rotated(
                    cx - len * 0.5,
                    cy - thick * 0.5,
                    len,
                    thick,
                    col,
                    thick * 0.5,
                    half,
                ));
                scene.rects.push(Rect::rotated(
                    cx - len * 0.5,
                    cy - thick * 0.5,
                    len,
                    thick,
                    col,
                    thick * 0.5,
                    -half,
                ));
            }
        }
    }

    // ---------------------------------------------------------------- terminal
    let emu = input.emulator;
    let rows = l.rows.min(emu.rows());
    let cols = l.cols.min(emu.cols());
    let cell_w = l.cell_w;
    let cell_h = l.cell_h;
    let grid_x = l.grid_x;
    let grid_y = l.grid_y;
    let sb_lines = if emu.alt_screen() {
        0
    } else {
        emu.scrollback_len()
    };
    let offset = if emu.alt_screen() {
        0
    } else {
        input.scroll_offset.min(sb_lines)
    };
    let view_top = sb_lines.saturating_sub(offset);
    // A single-cell word or line selection is a real range, so every
    // selection is drawn. A plain click is discarded on mouse release.
    let selection = input.selection;

    // Cursor geometry.
    let cursor = input.cursor;
    let cursor_active = cursor.visible && cursor.on && cursor.row < rows && cursor.col < cols;
    let cursor_style = if cursor_active {
        Some(cursor.style)
    } else {
        None
    };
    let cursor_cell = cursor_style.map(|style| (cursor.row, cursor.col, style));

    let view_rows = emu.rows_for_view(offset);
    let grid_line_count = view_rows.len().min(rows);

    for (row_idx, (cells, _wrapped)) in view_rows.iter().take(grid_line_count).enumerate() {
        let global_line = view_top + row_idx;
        let y = grid_y + row_idx as f32 * cell_h;
        let count = cols.min(cells.len());

        // Pass 1: background runs and text runs.
        let mut runs: Vec<RowRun> = Vec::new();
        let mut run_key: Option<(theme::Rgb, bool, bool)> = None;
        let mut bg_runs: Vec<(usize, usize, theme::Rgb)> = Vec::new();
        let mut bg_start: Option<(usize, theme::Rgb)> = None;
        let mut decor: Vec<(f32, f32, f32, f32, [u8; 4])> = Vec::new();

        for col in 0..count {
            let cell = &cells[col];
            let attrs = cell.attrs;
            let (fg, bg_opt) = resolve_colors(palette, &attrs);

            // Background run grouping.
            if let Some(bg) = bg_opt {
                match bg_start {
                    Some((_, cur)) if cur == bg && col > 0 => {}
                    Some((start, cur)) => {
                        bg_runs.push((start, col, cur));
                        bg_start = Some((col, bg));
                    }
                    None => bg_start = Some((col, bg)),
                }
            } else if let Some((start, cur)) = bg_start.take() {
                bg_runs.push((start, col, cur));
            }

            if cell.width == 0 {
                continue;
            }

            let hidden = attrs.has(Attrs::HIDDEN);
            let bold = attrs.has(Attrs::BOLD);
            let italic = attrs.has(Attrs::ITALIC);
            let is_cursor_block = matches!(
                cursor_cell,
                Some((cr, cc, CursorStyle::Block)) if cr == row_idx && cc == col
            );
            let text_fg = if is_cursor_block {
                [0x0b, 0x0c, 0x0f]
            } else {
                fg
            };
            let key = (text_fg, bold, italic);
            if run_key != Some(key) {
                run_key = Some(key);
                runs.push(RowRun {
                    text: String::new(),
                    color: rgba(text_fg, 255),
                    bold,
                    italic,
                });
            }
            if let Some(run) = runs.last_mut() {
                if hidden {
                    for _ in 0..cell.width.max(1) {
                        run.text.push(' ');
                    }
                } else {
                    run.text.push(cell.ch);
                    for &mark in cell.combining.iter().take(cell.combining_len as usize) {
                        run.text.push(mark);
                    }
                }
            }

            if attrs.has(Attrs::UNDERLINE) || attrs.has(Attrs::STRIKE) {
                let deco_rgb = match attrs.underline_color {
                    Color::Default => fg,
                    Color::Indexed(i) => palette.indexed_color(i),
                    Color::Rgb(r, g, b) => [r, g, b],
                };
                let x0 = grid_x + col as f32 * cell_w;
                let span = cell.width.max(1) as f32 * cell_w;
                if attrs.has(Attrs::UNDERLINE) {
                    let th = (1.6 * s).max(1.0);
                    decor.push((x0, y + cell_h - th - 1.6 * s, span, th, rgba(deco_rgb, 235)));
                }
                if attrs.has(Attrs::STRIKE) {
                    let th = (1.3 * s).max(1.0);
                    decor.push((x0, y + cell_h * 0.54, span, th, rgba(deco_rgb, 235)));
                }
            }
        }
        if let Some((start, cur)) = bg_start.take() {
            bg_runs.push((start, count, cur));
        }

        // Background rectangles.
        for (start, end, bg) in bg_runs {
            if end <= start {
                continue;
            }
            let x0 = grid_x + start as f32 * cell_w;
            let x1 = grid_x + end as f32 * cell_w;
            scene
                .rects
                .push(Rect::solid(x0, y, x1 - x0, cell_h, bg, 0.0));
        }

        // Selection highlight for this row.
        if let Some(sel) = selection {
            let (st, en) = sel.normalized();
            if global_line >= st.line && global_line <= en.line {
                let from = if global_line == st.line { st.col } else { 0 };
                let to = if global_line == en.line {
                    en.col + 1
                } else {
                    cols
                };
                let from = from.min(cols);
                let to = to.min(cols);
                if to > from {
                    let x0 = grid_x + from as f32 * cell_w;
                    let x1 = grid_x + to as f32 * cell_w;
                    scene
                        .rects
                        .push(Rect::fill(x0, y, x1 - x0, cell_h, palette.selection, 0.0));
                }
            }
        }

        // Underlines and strikethroughs.
        for (x0, y0, w, h, color) in decor {
            scene.rects.push(Rect::fill(x0, y0, w, h, color, h * 0.5));
        }

        // Text row.
        trim_runs(&mut runs);
        if !runs.is_empty() {
            scene.rows.push(RowSpec {
                slot: row_idx as u32,
                x: grid_x,
                y,
                width: cols as f32 * cell_w,
                clip: l.grid_clip,
                runs,
            });
        }
    }

    // Cursor.
    if let Some(style) = cursor_style {
        let (crow, ccol) = (cursor.row.min(rows - 1), cursor.col.min(cols - 1));
        let cx = grid_x + ccol as f32 * cell_w;
        let cy = grid_y + crow as f32 * cell_h;
        let mut wide = 1.0f32;
        if let Some((cells, _)) = emu.rows_for_view(offset).get(crow) {
            if let Some(cell) = cells.get(ccol) {
                if cell.width == 2 {
                    wide = 2.0;
                }
            }
        }
        let alpha: u8 = if cursor.focused { 0xcc } else { 0x55 };
        match style {
            CursorStyle::Block => {
                scene.rects.push(Rect::fill(
                    cx,
                    cy,
                    cell_w * wide,
                    cell_h,
                    [0x30, 0xb0, 0xf0, alpha],
                    1.5 * s,
                ));
            }
            CursorStyle::Bar => {
                let bw = (2.0 * s).max(1.5);
                scene.rects.push(Rect::fill(
                    cx,
                    cy + 1.5 * s,
                    bw,
                    (cell_h - 3.0 * s).max(2.0),
                    [0x30, 0xb0, 0xf0, alpha],
                    bw * 0.5,
                ));
            }
            CursorStyle::Underline => {
                let bh = (2.2 * s).max(1.5);
                scene.rects.push(Rect::fill(
                    cx,
                    cy + cell_h - bh - 1.0 * s,
                    cell_w * wide,
                    bh,
                    [0x30, 0xb0, 0xf0, alpha],
                    bh * 0.5,
                ));
            }
        }
    }

    // IME preedit text, drawn at the cursor cell until it is committed.
    if let Some(preedit) = input.preedit.filter(|p| !p.is_empty()) {
        let crow = cursor.row.min(rows - 1);
        let ccol = cursor.col.min(cols - 1);
        let cx = grid_x + ccol as f32 * cell_w;
        let cy = grid_y + crow as f32 * cell_h;
        let avail = (grid_x + cols as f32 * cell_w - cx).max(cell_w * 2.0);
        scene.labels.push(Label {
            slot: 3001,
            text: preedit.to_string(),
            x: cx,
            y: cy,
            box_w: avail,
            max_width: Some(avail),
            size: (cell_h / 1.32).clamp(6.0, 64.0),
            line_h: cell_h,
            color: [0x58, 0xc8, 0xff, 255],
            bold: false,
            family: FontFamily::Mono,
            align: TextAlign::Left,
            clip: l.grid_clip,
        });
        let uw = (avail).min(cell_w * preedit.chars().count().max(1) as f32);
        scene.rects.push(Rect::fill(
            cx,
            cy + cell_h - (2.0 * s).max(1.5),
            uw,
            (1.5 * s).max(1.0),
            [0x58, 0xc8, 0xff, 220],
            0.5,
        ));
    }

    // Scrollbar (only for the main screen with scrollback).
    if !emu.alt_screen() && emu.scrollback_len() > 0 {
        let total_lines = emu.scrollback_len() + emu.rows();
        if let Some(thumb) = scrollbar_thumb(l, total_lines, offset) {
            let track = l.scrollbar_track;
            let radius = track[2] * 0.5;
            let track_hover = hover == Hit::Scrollbar;
            scene.rects.push(Rect::fill(
                track[0],
                track[1],
                track[2],
                track[3],
                [0xd8, 0xde, 0xe4, if track_hover { 0x1e } else { 0x12 }],
                radius,
            ));
            let thumb_color = if track_hover || offset > 0 {
                [0x30, 0xb0, 0xf0, 0xcc]
            } else {
                [0xc8, 0xd0, 0xd8, 0x66]
            };
            scene.rects.push(Rect::fill(
                thumb[0],
                thumb[1],
                thumb[2],
                thumb[3],
                thumb_color,
                radius,
            ));
        }
    }

    // ------------------------------------------------------------ exit notice
    if let (Some(exit), Some(content)) = (&l.exit, &input.exit) {
        let r = exit.rect;
        let radius = 12.0 * s;
        scene.rects.push(Rect::fill(
            r[0],
            r[1] + 4.0 * s,
            r[2],
            r[3],
            [0, 0, 0, 0x66],
            radius,
        ));
        scene.rects.push(Rect::fill(
            r[0],
            r[1],
            r[2],
            r[3],
            [0x16, 0x19, 0x1e, 0xf7],
            radius,
        ));
        scene.rects.push(Rect::stroke(
            r[0],
            r[1],
            r[2],
            r[3],
            [0x3a, 0x43, 0x4d, 0xff],
            radius,
            (1.0 * s).max(1.0),
        ));
        // Accent bar on the left of the card.
        let bar_w = (3.0 * s).max(2.0);
        scene.rects.push(Rect::fill(
            r[0] + 0.5 * s,
            r[1] + 13.0 * s,
            bar_w,
            r[3] - 26.0 * s,
            [0x17, 0x93, 0xd1, 0xff],
            bar_w * 0.5,
        ));
        let card_clip = [
            r[0].floor() as i32,
            r[1].floor() as i32,
            (r[0] + r[2]).ceil() as i32,
            (r[1] + r[3]).ceil() as i32,
        ];
        scene.labels.push(Label {
            slot: 2001,
            text: content.title.to_string(),
            x: exit.text_x,
            y: exit.title_y,
            box_w: exit.max_text_w,
            max_width: Some(exit.max_text_w),
            size: 13.2 * s,
            line_h: 18.0 * s,
            color: [0xed, 0xf0, 0xf3, 255],
            bold: true,
            family: FontFamily::Sans,
            align: TextAlign::Left,
            clip: card_clip,
        });
        scene.labels.push(Label {
            slot: 2002,
            text: content.detail.to_string(),
            x: exit.text_x,
            y: exit.detail_y,
            box_w: exit.max_text_w,
            max_width: Some(exit.max_text_w),
            size: 11.6 * s,
            line_h: 16.0 * s,
            color: [0x9a, 0xa4, 0xae, 255],
            bold: false,
            family: FontFamily::Sans,
            align: TextAlign::Left,
            clip: card_clip,
        });
        let btn = exit.button;
        let btn_hover = hover == Hit::ExitRestart;
        let btn_rgb = if btn_hover {
            [0x2c, 0xa6, 0xe2]
        } else {
            palette.accent
        };
        scene.rects.push(Rect::solid(
            btn[0],
            btn[1],
            btn[2],
            btn[3],
            btn_rgb,
            7.0 * s,
        ));
        scene.labels.push(Label {
            slot: 2003,
            text: "Restart".to_string(),
            x: btn[0],
            y: exit.button_label_y,
            box_w: btn[2],
            max_width: None,
            size: 12.4 * s,
            line_h: 17.0 * s,
            color: [255, 255, 255, 255],
            bold: true,
            family: FontFamily::Sans,
            align: TextAlign::Center,
            clip: [
                btn[0].floor() as i32,
                btn[1].floor() as i32,
                (btn[0] + btn[2]).ceil() as i32,
                (btn[1] + btn[3]).ceil() as i32,
            ],
        });
    }

    if input.customize {
        let c = customize_layout(l);
        draw_customize(&mut scene, input, &c);
    }

    scene
}

fn chip_label(slot: u64, text: &str, r: [f32; 4], size: f32, line_h: f32, color: [u8; 4]) -> Label {
    Label {
        slot,
        text: text.to_string(),
        x: r[0],
        y: r[1] + ((r[3] - line_h) * 0.5).max(0.0),
        box_w: r[2],
        max_width: None,
        size,
        line_h,
        color,
        bold: false,
        family: FontFamily::Sans,
        align: TextAlign::Center,
        clip: [
            r[0].floor() as i32,
            r[1].floor() as i32,
            (r[0] + r[2]).ceil() as i32,
            (r[1] + r[3]).ceil() as i32,
        ],
    }
}

fn draw_customize(scene: &mut Scene, input: &FrameInput, c: &CustomizeLayout) {
    let s = c.scale;
    let palette = input.theme.palette();
    let p = c.panel;
    let stroke_w = (1.0 * s).max(1.0);
    scene.rects.push(Rect::fill(
        p[0],
        p[1] + 4.0 * s,
        p[2],
        p[3],
        [0, 0, 0, 0x66],
        12.0 * s,
    ));
    scene.rects.push(Rect::fill(
        p[0],
        p[1],
        p[2],
        p[3],
        rgba(palette.tab_bar_bg, 0xfa),
        12.0 * s,
    ));
    scene.rects.push(Rect::stroke(
        p[0],
        p[1],
        p[2],
        p[3],
        rgba(palette.tab_bar_border, 0xff),
        12.0 * s,
        stroke_w,
    ));
    let panel_clip = [
        p[0].floor() as i32,
        p[1].floor() as i32,
        (p[0] + p[2]).ceil() as i32,
        (p[1] + p[3]).ceil() as i32,
    ];
    let text_x = p[0] + 14.0 * s;
    scene.labels.push(Label {
        slot: 4001,
        text: "Customize".to_string(),
        x: text_x,
        y: c.title_y,
        box_w: (p[2] - 60.0 * s).max(20.0),
        max_width: Some((p[2] - 60.0 * s).max(20.0)),
        size: 13.5 * s,
        line_h: 18.0 * s,
        color: rgba(palette.foreground, 255),
        bold: true,
        family: FontFamily::Sans,
        align: TextAlign::Left,
        clip: panel_clip,
    });

    // Close button.
    let r = c.close;
    let close_hover = input.hover == Hit::CustomizeClose;
    if close_hover {
        scene.rects.push(Rect::solid(
            r[0],
            r[1],
            r[2],
            r[3],
            palette.close_hover_bg,
            5.0 * s,
        ));
    }
    let cx = r[0] + r[2] * 0.5;
    let cy = r[1] + r[3] * 0.5;
    let len = 9.0 * s;
    let thick = (1.5 * s).max(1.2);
    let half = std::f32::consts::FRAC_PI_4;
    let x_col = if close_hover {
        [255, 255, 255, 255]
    } else {
        rgba(palette.tab_text_inactive, 255)
    };
    for angle in [half, -half] {
        scene.rects.push(Rect::rotated(
            cx - len * 0.5,
            cy - thick * 0.5,
            len,
            thick,
            x_col,
            thick * 0.5,
            angle,
        ));
    }

    for (slot, text, y) in [
        (4002u64, "Theme", c.themes_label_y),
        (4003, "Glass", c.glass_label_y),
        (4004, "Icon", c.icons_label_y),
    ] {
        scene.labels.push(Label {
            slot,
            text: text.to_string(),
            x: text_x,
            y,
            box_w: (p[2] - 28.0 * s).max(20.0),
            max_width: Some((p[2] - 28.0 * s).max(20.0)),
            size: 10.5 * s,
            line_h: 14.0 * s,
            color: rgba(palette.tab_text_inactive, 255),
            bold: false,
            family: FontFamily::Sans,
            align: TextAlign::Left,
            clip: panel_clip,
        });
    }

    for (i, r) in c.themes.iter().enumerate() {
        let id = theme::ThemeId::ALL[i];
        let selected = id == input.theme;
        let hovered = input.hover == Hit::CustomizeTheme(i);
        let bg = if selected {
            palette.accent
        } else if hovered {
            palette.tab_hover_bg
        } else {
            palette.tab_active_bg
        };
        scene
            .rects
            .push(Rect::solid(r[0], r[1], r[2], r[3], bg, 6.0 * s));
        if !selected {
            scene.rects.push(Rect::stroke(
                r[0],
                r[1],
                r[2],
                r[3],
                rgba(palette.tab_bar_border, 0xff),
                6.0 * s,
                stroke_w,
            ));
        }
        let color = if selected {
            palette.on_accent
        } else {
            palette.tab_text_active
        };
        scene.labels.push(chip_label(
            4100 + i as u64,
            id.label(),
            *r,
            10.5 * s,
            14.0 * s,
            rgba(color, 255),
        ));
    }

    for (i, r) in c.glasses.iter().enumerate() {
        let id = theme::GlassMode::ALL[i];
        let selected = id == input.glass;
        let hovered = input.hover == Hit::CustomizeGlass(i);
        let bg = if selected {
            palette.accent
        } else if hovered {
            palette.tab_hover_bg
        } else {
            palette.tab_active_bg
        };
        scene
            .rects
            .push(Rect::solid(r[0], r[1], r[2], r[3], bg, 6.0 * s));
        if !selected {
            scene.rects.push(Rect::stroke(
                r[0],
                r[1],
                r[2],
                r[3],
                rgba(palette.tab_bar_border, 0xff),
                6.0 * s,
                stroke_w,
            ));
        }
        let color = if selected {
            palette.on_accent
        } else {
            palette.tab_text_active
        };
        scene.labels.push(chip_label(
            4200 + i as u64,
            id.label(),
            *r,
            10.5 * s,
            14.0 * s,
            rgba(color, 255),
        ));
    }

    for (i, r) in c.icons.iter().enumerate() {
        let id = theme::AppIcon::ALL[i];
        let selected = id == input.icon;
        let hovered = input.hover == Hit::CustomizeIcon(i);
        let bg = if hovered {
            palette.tab_hover_bg
        } else {
            palette.tab_active_bg
        };
        scene
            .rects
            .push(Rect::solid(r[0], r[1], r[2], r[3], bg, 6.0 * s));
        let border = if selected {
            rgba(palette.accent, 0xff)
        } else {
            rgba(palette.tab_bar_border, 0xff)
        };
        let bw = if selected {
            (2.0 * s).max(1.5)
        } else {
            stroke_w
        };
        scene
            .rects
            .push(Rect::stroke(r[0], r[1], r[2], r[3], border, 6.0 * s, bw));
        let size = (r[3] - 12.0 * s).min(r[2] - 12.0 * s).max(8.0);
        let ix = r[0] + (r[2] - size) * 0.5;
        let iy = r[1] + (r[3] - size) * 0.5;
        match theme::icon_atlas_uv(id) {
            Some(uv) => scene.images.push(ImageQuad {
                rect: [ix, iy, size, size],
                uv,
                tint: [1.0, 1.0, 1.0, 1.0],
                radius: 5.0 * s,
            }),
            None => {
                scene
                    .rects
                    .push(Rect::solid(ix, iy, size, size, palette.accent, 5.0 * s));
                let cell_clip = [
                    r[0].floor() as i32,
                    r[1].floor() as i32,
                    (r[0] + r[2]).ceil() as i32,
                    (r[1] + r[3]).ceil() as i32,
                ];
                scene.labels.push(Label {
                    slot: 4300,
                    text: ">_".to_string(),
                    x: ix,
                    y: iy + ((size - 12.0 * s) * 0.5).max(0.0),
                    box_w: size,
                    max_width: None,
                    size: 10.0 * s,
                    line_h: 12.0 * s,
                    color: rgba(palette.on_accent, 255),
                    bold: true,
                    family: FontFamily::Mono,
                    align: TextAlign::Center,
                    clip: cell_clip,
                });
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Tests

#[cfg(test)]
mod tests {
    use super::*;
    use crate::terminal::Terminal;

    fn metrics() -> FontMetrics {
        FontMetrics {
            font_size_px: 15.0,
            cell_width: 9.0,
            cell_height: 20.0,
            logical_font_size: 15.0,
            scale: 1.0,
        }
    }

    #[test]
    fn layout_computes_grid_and_chrome() {
        let l = compute_layout(1000, 700, 1.0, &metrics(), 2, false);
        assert_eq!(l.chrome_h, 32.0);
        assert_eq!(l.cols, (1000.0 - 32.0) as usize / 9);
        assert_eq!(l.rows, (700.0 - 32.0 - 24.0) as usize / 20);
        assert_eq!(l.bar.win_close[0], 1000.0 - 36.0);
        assert_eq!(l.bar.tabs.len(), 2);
        assert!(l.bar.tabs[0].x >= 104.0);
    }

    #[test]
    fn hit_testing_chrome_and_grid() {
        let l = compute_layout(1000, 700, 1.0, &metrics(), 3, false);
        assert_eq!(hit_test(&l, 980.0, 20.0), Hit::WinClose);
        assert_eq!(hit_test(&l, 940.0, 20.0), Hit::WinMax);
        assert_eq!(hit_test(&l, 900.0, 20.0), Hit::WinMin);
        assert_eq!(hit_test(&l, 30.0, 20.0), Hit::Customize);
        let free_x = l.bar.plus[0] + l.bar.plus[2] + 10.0;
        assert_eq!(hit_test(&l, free_x, 16.0), Hit::DragBar);
        let tab0 = &l.bar.tabs[0];
        assert_eq!(hit_test(&l, tab0.x + 10.0, 20.0), Hit::Tab(0));
        let c = tab0.close;
        assert_eq!(
            hit_test(&l, c[0] + c[2] * 0.5, c[1] + c[3] * 0.5),
            Hit::TabClose(0)
        );
        assert_eq!(hit_test(&l, l.grid_x + 5.0, l.grid_y + 5.0), Hit::Grid);
        let plus = l.bar.plus;
        assert_eq!(
            hit_test(&l, plus[0] + plus[2] * 0.5, plus[1] + plus[3] * 0.5),
            Hit::NewTab
        );
    }

    #[test]
    fn many_tabs_still_fit_before_window_buttons() {
        let l = compute_layout(900, 600, 1.0, &metrics(), 14, false);
        let last = l.bar.tabs.last().unwrap();
        assert!(last.x + last.w <= l.bar.win_min[0] + 0.5);
        assert!(last.w >= 14.0);
    }

    #[test]
    fn selection_text_handles_soft_wrap_and_trim() {
        let mut t = Terminal::new(10, 3);
        // 12 chars wrap onto a second row inside a 10-col grid.
        t.feed(b"0123456789ab\r\nnext line");
        let emu = t.emulator();
        // Scrollback is empty: global line 0 is screen row 0.
        let sel = Selection::new(CellPos { line: 0, col: 2 }, CellPos { line: 0, col: 5 });
        assert_eq!(sel.text(emu), "2345");
        let sel2 = Selection::new(CellPos { line: 0, col: 8 }, CellPos { line: 1, col: 1 });
        // Row 0 soft-wraps into row 1: no newline inserted.
        assert_eq!(sel2.text(emu), "89ab");
        let sel3 = Selection::new(CellPos { line: 1, col: 0 }, CellPos { line: 2, col: 3 });
        assert_eq!(sel3.text(emu), "ab\nnext");
        assert!(sel2.contains(0, 9));
        assert!(sel2.contains(1, 0));
        assert!(!sel2.contains(1, 2));
    }

    #[test]
    fn word_and_line_selection() {
        let mut t = Terminal::new(20, 2);
        t.feed(b"  hello-world.rs  ");
        let emu = t.emulator();
        let w = Selection::word_at(emu, 0, 4).unwrap();
        assert_eq!(w.text(emu), "hello");
        let w2 = Selection::word_at(emu, 0, 7).unwrap();
        assert_eq!(w2.text(emu), "-");
        let w3 = Selection::word_at(emu, 0, 12).unwrap();
        assert_eq!(w3.text(emu), "world");
        assert!(Selection::word_at(emu, 0, 0).is_none());
        let line = Selection::line_at(emu, 0).unwrap();
        assert_eq!(line.text(emu), "  hello-world.rs");
    }

    #[test]
    fn scrollbar_round_trip() {
        let l = compute_layout(800, 600, 1.0, &metrics(), 1, false);
        // 100 rows total in a ~26 row viewport.
        let thumb = scrollbar_thumb(&l, 100, 0).unwrap();
        let max_offset = 100 - l.rows;
        assert_eq!(
            scrollbar_thumb(&l, 100, max_offset).unwrap()[1],
            l.scrollbar_track[1]
        );
        let off = offset_from_scrollbar(&l, 100, thumb[1], 0.0);
        assert_eq!(off, 0);
        let top = offset_from_scrollbar(&l, 100, l.scrollbar_track[1], 0.0);
        assert_eq!(top, max_offset);
        assert!(scrollbar_thumb(&l, l.rows, 0).is_none());
    }

    #[test]
    fn scene_has_chrome_rows_and_cursor() {
        let mut term = Terminal::new(40, 8);
        term.feed(b"\x1b[31mred\x1b[0m \x1b[44mblue bg\x1b[0m \x1b[4munder\x1b[0m");
        let emu = term.emulator();
        let l = compute_layout(800, 400, 1.0, &metrics(), 2, false);
        assert_eq!(emu.cols(), 40);
        let tabs = [
            TabInfo {
                title: "zsh",
                active: true,
                bell: false,
            },
            TabInfo {
                title: "pacman",
                active: false,
                bell: true,
            },
        ];
        let input = FrameInput {
            layout: &l,
            tabs: &tabs,
            emulator: emu,
            scroll_offset: 0,
            selection: Some(Selection::new(
                CellPos { line: 0, col: 0 },
                CellPos { line: 0, col: 2 },
            )),
            cursor: CursorInfo {
                row: 0,
                col: 11,
                style: CursorStyle::Block,
                on: true,
                focused: true,
                visible: true,
            },
            hover: Hit::WinClose,
            exit: None,
            preedit: None,
            theme: theme::ThemeId::Arch,
            glass: theme::GlassMode::Frosted,
            icon: theme::AppIcon::Classic,
            customize: false,
        };
        let scene = build_scene(&input);
        assert!(!scene.rows.is_empty());
        let first = &scene.rows[0];
        assert!(first.runs.iter().any(|r| r.text.contains("red")));
        // Label slots: wordmark 901/902, tab titles 1000/1001.
        assert!(scene.labels.iter().any(|l| l.slot == 901 && l.text == ">_"));
        assert!(scene
            .labels
            .iter()
            .any(|l| l.slot == 902 && l.text == "Infinitty"));
        assert!(scene
            .labels
            .iter()
            .any(|l| l.slot == 1001 && l.text == "pacman"));
        // Selection accent + close hover red + tab active fill exist.
        let palette = theme::ThemeId::Arch.palette();
        assert!(scene.rects.iter().any(|r| r.color == palette.selection));
        assert!(scene
            .rects
            .iter()
            .any(|r| r.color[..3] == palette.close_hover_bg && r.color[3] == 255));
    }

    #[test]
    fn customize_picker_covers_every_option_and_reports_hits() {
        let l = compute_layout(1000, 700, 1.0, &metrics(), 1, false);
        let c = customize_layout(&l);
        assert_eq!(c.themes.len(), theme::ThemeId::ALL.len());
        assert_eq!(c.glasses.len(), theme::GlassMode::ALL.len());
        assert_eq!(c.icons.len(), theme::AppIcon::ALL.len());
        // Panel stays inside the viewport even on a phone-width window.
        assert!(c.panel[0] >= 0.0 && c.panel[0] + c.panel[2] <= 1000.0);
        let narrow = compute_layout(360, 640, 1.0, &metrics(), 1, false);
        let cn = customize_layout(&narrow);
        assert!(cn.panel[0] >= 0.0 && cn.panel[0] + cn.panel[2] <= 360.0);
        let center = |r: [f32; 4]| (r[0] + r[2] * 0.5, r[1] + r[3] * 0.5);
        let (x, y) = center(c.icons[1]);
        assert_eq!(customize_hit(&l, x, y), Some(Hit::CustomizeIcon(1)));
        let (x, y) = center(c.themes[2]);
        assert_eq!(customize_hit(&l, x, y), Some(Hit::CustomizeTheme(2)));
        let (x, y) = center(c.close);
        assert_eq!(customize_hit(&l, x, y), Some(Hit::CustomizeClose));
        assert_eq!(customize_hit(&l, 999.0, 699.0), None);
    }

    #[test]
    fn exit_card_layout_and_hit() {
        let l = compute_layout(900, 600, 1.0, &metrics(), 1, true);
        let exit = l.exit.as_ref().unwrap();
        let b = exit.button;
        assert_eq!(
            hit_test(&l, b[0] + b[2] * 0.5, b[1] + b[3] * 0.5),
            Hit::ExitRestart
        );
        // Narrow phone-width window keeps the card inside the viewport.
        let narrow = compute_layout(380, 700, 1.0, &metrics(), 1, true);
        let r = narrow.exit.as_ref().unwrap().rect;
        assert!(r[0] >= 0.0 && r[0] + r[2] <= 380.0);
    }
}
