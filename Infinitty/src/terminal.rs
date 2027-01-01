// Infinitty - terminal screen model.
// SPDX-License-Identifier: MIT

use std::collections::VecDeque;
use std::ops::{Deref, DerefMut};

use unicode_width::UnicodeWidthChar;

pub const DEFAULT_COLS: usize = 100;
pub const DEFAULT_ROWS: usize = 30;
pub const DEFAULT_SCROLLBACK: usize = 8000;
pub const MAX_COMBINING: usize = 2;

/// A terminal colour as stored in a cell attribute.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Color {
    #[default]
    Default,
    Indexed(u8),
    Rgb(u8, u8, u8),
}

/// Cell attributes (SGR state).
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Attrs {
    pub fg: Color,
    pub bg: Color,
    pub flags: u16,
    pub underline_color: Color,
}

impl Attrs {
    pub const BOLD: u16 = 1 << 0;
    pub const DIM: u16 = 1 << 1;
    pub const ITALIC: u16 = 1 << 2;
    pub const UNDERLINE: u16 = 1 << 3;
    pub const BLINK: u16 = 1 << 4;
    pub const REVERSE: u16 = 1 << 5;
    pub const HIDDEN: u16 = 1 << 6;
    pub const STRIKE: u16 = 1 << 7;

    pub fn has(&self, flag: u16) -> bool {
        self.flags & flag != 0
    }

    pub fn set(&mut self, flag: u16) {
        self.flags |= flag;
    }

    pub fn clear(&mut self, flag: u16) {
        self.flags &= !flag;
    }
}

/// One character cell in the grid. Wide characters occupy two cells: the lead
/// has `width == 2` and the following continuation cell has `width == 0`.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Cell {
    pub ch: char,
    pub combining: [char; MAX_COMBINING],
    pub combining_len: u8,
    pub width: u8,
    pub attrs: Attrs,
}

impl Cell {
    pub fn blank(attrs: Attrs) -> Self {
        Self {
            ch: ' ',
            combining: ['\0'; MAX_COMBINING],
            combining_len: 0,
            width: 1,
            attrs,
        }
    }

    pub fn is_continuation(&self) -> bool {
        self.width == 0
    }

    pub fn is_wide_lead(&self) -> bool {
        self.width == 2
    }

    /// The full text of this cell, including any combining marks.
    pub fn text(&self) -> String {
        let mut s = String::with_capacity(4);
        if self.width != 0 {
            s.push(self.ch);
        }
        for &mark in self.combining.iter().take(self.combining_len as usize) {
            s.push(mark);
        }
        s
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum CursorStyle {
    Block,
    Underline,
    Bar,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum MouseMode {
    None,
    Click,
    Drag,
    Move,
}

#[derive(Clone, Copy, Debug)]
struct SavedCursor {
    row: usize,
    col: usize,
    pen: Attrs,
    pending_wrap: bool,
    origin_mode: bool,
    auto_wrap: bool,
    g0: Charset,
    g1: Charset,
    gl: u8,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Charset {
    Ascii,
    DecSpecialGraphics,
}

/// A single screen buffer. The terminal owns a main and an alternate grid.
#[derive(Clone, Debug)]
struct Grid {
    rows: Vec<Vec<Cell>>,
    /// `wrapped[r]` is true when row `r` soft-wrapped into row `r + 1`.
    wrapped: Vec<bool>,
    row: usize,
    col: usize,
    pending_wrap: bool,
    saved: Option<SavedCursor>,
    scroll_top: usize,
    scroll_bottom: usize,
}

impl Grid {
    fn new(cols: usize, rows: usize) -> Self {
        let blank = Cell::blank(Attrs::default());
        Self {
            rows: vec![vec![blank; cols]; rows],
            wrapped: vec![false; rows],
            row: 0,
            col: 0,
            pending_wrap: false,
            saved: None,
            scroll_top: 0,
            scroll_bottom: rows.saturating_sub(1),
        }
    }
}

/// Core terminal emulation state. `Terminal` wraps this together with the VTE
/// parser so callers mostly interact with `Terminal` directly.
#[derive(Debug)]
pub struct Emulator {
    cols: usize,
    rows: usize,
    main: Grid,
    alt: Grid,
    alt_screen: bool,
    scrollback: VecDeque<Vec<Cell>>,
    scrollback_wrapped: VecDeque<bool>,
    scrollback_limit: usize,

    pub pen: Attrs,
    pub auto_wrap: bool,
    pub origin_mode: bool,
    pub insert_mode: bool,
    pub new_line_mode: bool,
    pub cursor_visible: bool,
    pub cursor_style: CursorStyle,
    pub app_cursor_keys: bool,
    pub app_keypad: bool,
    pub bracketed_paste: bool,
    pub focus_events: bool,
    pub mouse_click: bool,
    pub mouse_drag: bool,
    pub mouse_motion: bool,
    pub mouse_sgr: bool,
    pub title: String,
    theme: crate::theme::ThemeId,

    title_stack: Vec<String>,
    tabs: Vec<bool>,
    g0: Charset,
    g1: Charset,
    gl: u8,
    last_printed: Option<char>,
    responses: Vec<u8>,
    pub bell_count: u64,
    pub clipboard: Option<String>,
    pub dirty: u64,
}

impl Emulator {
    pub fn new(cols: usize, rows: usize) -> Self {
        let cols = cols.max(1);
        let rows = rows.max(1);
        let tabs = (0..cols).map(|c| c % 8 == 0).collect();
        Self {
            cols,
            rows,
            main: Grid::new(cols, rows),
            alt: Grid::new(cols, rows),
            alt_screen: false,
            scrollback: VecDeque::new(),
            scrollback_wrapped: VecDeque::new(),
            scrollback_limit: DEFAULT_SCROLLBACK,
            pen: Attrs::default(),
            auto_wrap: true,
            origin_mode: false,
            insert_mode: false,
            new_line_mode: false,
            cursor_visible: true,
            cursor_style: CursorStyle::Block,
            app_cursor_keys: false,
            app_keypad: false,
            bracketed_paste: false,
            focus_events: false,
            mouse_click: false,
            mouse_drag: false,
            mouse_motion: false,
            mouse_sgr: false,
            title: String::new(),
            theme: crate::theme::ThemeId::default(),
            title_stack: Vec::new(),
            tabs,
            g0: Charset::Ascii,
            g1: Charset::Ascii,
            gl: 0,
            last_printed: None,
            responses: Vec::new(),
            bell_count: 0,
            clipboard: None,
            dirty: 1,
        }
    }

    // ---------------------------------------------------------------- accessors

    pub fn cols(&self) -> usize {
        self.cols
    }

    pub fn rows(&self) -> usize {
        self.rows
    }

    /// Active colour palette used for OSC colour queries and default colours.
    pub fn theme(&self) -> crate::theme::ThemeId {
        self.theme
    }

    pub fn set_theme(&mut self, theme: crate::theme::ThemeId) {
        self.theme = theme;
    }

    pub fn cursor(&self) -> (usize, usize) {
        let g = self.grid();
        (g.row, g.col)
    }

    pub fn pending_wrap(&self) -> bool {
        self.grid().pending_wrap
    }

    pub fn alt_screen(&self) -> bool {
        self.alt_screen
    }

    pub fn scrollback_len(&self) -> usize {
        self.scrollback.len()
    }

    pub fn scrollback_limit(&self) -> usize {
        self.scrollback_limit
    }

    pub fn set_scrollback_limit(&mut self, limit: usize) {
        self.scrollback_limit = limit;
        while self.scrollback.len() > limit {
            self.scrollback.pop_front();
            self.scrollback_wrapped.pop_front();
        }
    }

    pub fn mouse_mode(&self) -> MouseMode {
        if self.mouse_motion {
            MouseMode::Move
        } else if self.mouse_drag {
            MouseMode::Drag
        } else if self.mouse_click {
            MouseMode::Click
        } else {
            MouseMode::None
        }
    }

    fn grid(&self) -> &Grid {
        if self.alt_screen {
            &self.alt
        } else {
            &self.main
        }
    }

    fn grid_mut(&mut self) -> &mut Grid {
        if self.alt_screen {
            &mut self.alt
        } else {
            &mut self.main
        }
    }

    pub fn scroll_top(&self) -> usize {
        self.grid().scroll_top
    }

    pub fn scroll_bottom(&self) -> usize {
        self.grid().scroll_bottom
    }

    /// Cell at a visible screen position (not scrollback).
    pub fn cell(&self, row: usize, col: usize) -> Cell {
        if row < self.rows && col < self.cols {
            self.grid().rows[row][col]
        } else {
            Cell::blank(Attrs::default())
        }
    }

    /// Visible screen row, regardless of scrollback offset.
    pub fn screen_row(&self, row: usize) -> &[Cell] {
        &self.grid().rows[row.min(self.rows - 1)]
    }

    /// True when the given visible row soft-wrapped into the next row.
    pub fn screen_row_wrapped(&self, row: usize) -> bool {
        self.grid().wrapped.get(row).copied().unwrap_or(false)
    }

    /// Lines shown in the viewport when scrolled up by `offset` lines.
    /// The returned slice borrows rows from scrollback and the live grid.
    pub fn view_lines(&self, offset: usize) -> Vec<&[Cell]> {
        let offset = offset.min(self.scrollback.len());
        let mut out: Vec<&[Cell]> = Vec::with_capacity(self.rows);
        let start = self.scrollback.len() - offset;
        for line in self.scrollback.iter().skip(start) {
            out.push(&line[..]);
        }
        let grid = self.main_grid_for_view();
        let take_screen = self.rows.saturating_sub(out.len());
        for row in grid.rows.iter().take(take_screen) {
            out.push(&row[..]);
        }
        out
    }

    /// Scrollback is only ever populated from the main screen. If the alt
    /// screen is active, the viewport shows the alt grid and hides scrollback.
    fn main_grid_for_view(&self) -> &Grid {
        if self.alt_screen {
            &self.alt
        } else {
            &self.main
        }
    }

    pub fn rows_for_view(&self, offset: usize) -> Vec<(&[Cell], bool)> {
        if self.alt_screen {
            let grid = &self.alt;
            return grid
                .rows
                .iter()
                .enumerate()
                .map(|(i, r)| (&r[..], grid.wrapped[i]))
                .collect();
        }
        let offset = offset.min(self.scrollback.len());
        let mut out: Vec<(&[Cell], bool)> = Vec::with_capacity(self.rows);
        let start = self.scrollback.len() - offset;
        for i in start..self.scrollback.len() {
            out.push((&self.scrollback[i][..], self.scrollback_wrapped[i]));
        }
        let take_screen = self.rows.saturating_sub(out.len());
        for row in 0..take_screen {
            out.push((&self.main.rows[row][..], self.main.wrapped[row]));
        }
        out
    }

    /// Total logical lines addressable for selection: scrollback + screen.
    pub fn total_lines(&self) -> usize {
        self.scrollback.len() + self.rows
    }

    /// Fetch a line by global index (0 = oldest scrollback line).
    pub fn global_line(&self, index: usize) -> Option<(&[Cell], bool)> {
        if self.alt_screen {
            self.alt
                .rows
                .get(index)
                .map(|r| (&r[..], self.alt.wrapped[index]))
        } else if index < self.scrollback.len() {
            Some((&self.scrollback[index][..], self.scrollback_wrapped[index]))
        } else {
            let row = index - self.scrollback.len();
            self.main
                .rows
                .get(row)
                .map(|r| (&r[..], self.main.wrapped[row]))
        }
    }

    /// Plain text of a global line with trailing blanks trimmed.
    pub fn global_line_text(&self, index: usize) -> Option<String> {
        let (cells, _) = self.global_line(index)?;
        Some(cells_to_text(cells).trim_end().to_string())
    }

    pub fn take_responses(&mut self) -> Vec<u8> {
        std::mem::take(&mut self.responses)
    }

    pub fn queue_response(&mut self, bytes: &[u8]) {
        self.responses.extend_from_slice(bytes);
    }

    fn touch(&mut self) {
        self.dirty = self.dirty.wrapping_add(1);
    }

    // ---------------------------------------------------------------- attr helpers

    /// Attributes used for erased cells: the current background colour is
    /// preserved (background colour erase), everything else resets.
    fn erase_attrs(&self) -> Attrs {
        Attrs {
            fg: Color::Default,
            bg: self.pen.bg,
            flags: 0,
            underline_color: Color::Default,
        }
    }

    pub fn blank_cell(&self) -> Cell {
        Cell::blank(self.erase_attrs())
    }

    // ---------------------------------------------------------------- cursor & scrolling

    fn active_position_in_region(&self) -> bool {
        let g = self.grid();
        g.row >= g.scroll_top && g.row <= g.scroll_bottom
    }

    pub fn cursor_home(&mut self) {
        let origin = self.origin_mode;
        let g = self.grid_mut();
        g.row = if origin { g.scroll_top } else { 0 };
        g.col = 0;
        g.pending_wrap = false;
        self.touch();
    }

    pub fn set_cursor(&mut self, row: usize, col: usize) {
        let (rows, cols) = (self.rows, self.cols);
        let origin = self.origin_mode;
        let g = self.grid_mut();
        let top = g.scroll_top;
        let bottom = g.scroll_bottom;
        let row = if origin {
            (top + row).min(bottom)
        } else {
            row.min(rows - 1)
        };
        g.row = row;
        g.col = col.min(cols - 1);
        g.pending_wrap = false;
        self.touch();
    }

    pub fn set_col(&mut self, col: usize) {
        let cols = self.cols;
        let g = self.grid_mut();
        g.col = col.min(cols - 1);
        g.pending_wrap = false;
        self.touch();
    }

    pub fn set_row(&mut self, row: usize) {
        let rows = self.rows;
        let origin = self.origin_mode;
        let g = self.grid_mut();
        let top = g.scroll_top;
        let bottom = g.scroll_bottom;
        let target = if origin {
            (top + row).min(bottom)
        } else {
            row.min(rows - 1)
        };
        g.row = target;
        g.pending_wrap = false;
        self.touch();
    }

    pub fn cursor_up(&mut self, n: usize) {
        let within = self.active_position_in_region();
        let g = self.grid_mut();
        let limit = if within { g.scroll_top } else { 0 };
        g.row = g.row.saturating_sub(n).max(limit);
        g.pending_wrap = false;
        self.touch();
    }

    pub fn cursor_down(&mut self, n: usize) {
        let within = self.active_position_in_region();
        let (rows, g) = (self.rows, self.grid_mut());
        let limit = if within { g.scroll_bottom } else { rows - 1 };
        g.row = (g.row + n).min(limit);
        g.pending_wrap = false;
        self.touch();
    }

    pub fn cursor_left(&mut self, n: usize) {
        let g = self.grid_mut();
        g.col = g.col.saturating_sub(n);
        g.pending_wrap = false;
        self.touch();
    }

    pub fn cursor_right(&mut self, n: usize) {
        let cols = self.cols;
        let g = self.grid_mut();
        g.col = (g.col + n).min(cols - 1);
        g.pending_wrap = false;
        self.touch();
    }

    pub fn next_line(&mut self, n: usize) {
        self.cursor_down(n);
        let g = self.grid_mut();
        g.col = 0;
        g.pending_wrap = false;
    }

    pub fn prev_line(&mut self, n: usize) {
        self.cursor_up(n);
        let g = self.grid_mut();
        g.col = 0;
        g.pending_wrap = false;
    }

    pub fn save_cursor(&mut self) {
        let saved = {
            let g = self.grid();
            SavedCursor {
                row: g.row,
                col: g.col,
                pen: self.pen,
                pending_wrap: g.pending_wrap,
                origin_mode: self.origin_mode,
                auto_wrap: self.auto_wrap,
                g0: self.g0,
                g1: self.g1,
                gl: self.gl,
            }
        };
        self.grid_mut().saved = Some(saved);
    }

    pub fn restore_cursor(&mut self) {
        let Some(saved) = self.grid().saved else {
            return;
        };
        self.pen = saved.pen;
        self.origin_mode = saved.origin_mode;
        self.auto_wrap = saved.auto_wrap;
        self.g0 = saved.g0;
        self.g1 = saved.g1;
        self.gl = saved.gl;
        let (rows, cols) = (self.rows, self.cols);
        let g = self.grid_mut();
        g.row = saved.row.min(rows - 1);
        g.col = saved.col.min(cols - 1);
        g.pending_wrap = saved.pending_wrap;
        self.touch();
    }

    /// Scroll a region up by `n` lines. Lines removed from the top of a
    /// full-screen main buffer are pushed into scrollback.
    pub fn scroll_up_region(&mut self, top: usize, bottom: usize, n: usize) {
        let rows = self.rows;
        let top = top.min(rows - 1);
        let bottom = bottom.min(rows - 1);
        if top > bottom {
            return;
        }
        let count = n.min(bottom - top + 1);
        if count == 0 {
            return;
        }
        let erase = self.erase_attrs();
        let alt = self.alt_screen;
        let full = top == 0 && bottom == rows - 1;
        let mut removed: Vec<(Vec<Cell>, bool)> = Vec::new();
        {
            let grid = if alt { &mut self.alt } else { &mut self.main };
            for _ in 0..count {
                let line = grid.rows.remove(top);
                let wrapped = grid.wrapped.remove(top);
                let blank_row = vec![Cell::blank(erase); self.cols];
                grid.rows.insert(bottom, blank_row);
                grid.wrapped.insert(bottom, false);
                if !alt && full {
                    removed.push((line, wrapped));
                }
            }
        }
        for (line, wrapped) in removed {
            self.scrollback.push_back(line);
            self.scrollback_wrapped.push_back(wrapped);
            while self.scrollback.len() > self.scrollback_limit {
                self.scrollback.pop_front();
                self.scrollback_wrapped.pop_front();
            }
        }
        self.touch();
    }

    /// Scroll a region down by `n` lines (blank lines appear at the top).
    pub fn scroll_down_region(&mut self, top: usize, bottom: usize, n: usize) {
        let rows = self.rows;
        let top = top.min(rows - 1);
        let bottom = bottom.min(rows - 1);
        if top > bottom {
            return;
        }
        let count = n.min(bottom - top + 1);
        if count == 0 {
            return;
        }
        let erase = self.erase_attrs();
        let cols = self.cols;
        let alt = self.alt_screen;
        let grid = if alt { &mut self.alt } else { &mut self.main };
        for _ in 0..count {
            grid.rows.remove(bottom);
            grid.wrapped.remove(bottom);
            let blank_row = vec![Cell::blank(erase); cols];
            grid.rows.insert(top, blank_row);
            grid.wrapped.insert(top, false);
        }
        self.touch();
    }

    pub fn scroll_up(&mut self, n: usize) {
        let (top, bottom) = {
            let g = self.grid();
            (g.scroll_top, g.scroll_bottom)
        };
        self.scroll_up_region(top, bottom, n);
    }

    pub fn scroll_down(&mut self, n: usize) {
        let (top, bottom) = {
            let g = self.grid();
            (g.scroll_top, g.scroll_bottom)
        };
        self.scroll_down_region(top, bottom, n);
    }

    pub fn set_scroll_region(&mut self, top: usize, bottom: usize) {
        let rows = self.rows;
        let top = top.min(rows - 1);
        let bottom = bottom.min(rows - 1);
        if top < bottom {
            let g = self.grid_mut();
            g.scroll_top = top;
            g.scroll_bottom = bottom;
        } else {
            let g = self.grid_mut();
            g.scroll_top = 0;
            g.scroll_bottom = rows - 1;
        }
        self.cursor_home();
    }

    pub fn reset_scroll_region(&mut self) {
        let rows = self.rows;
        let g = self.grid_mut();
        g.scroll_top = 0;
        g.scroll_bottom = rows - 1;
        self.cursor_home();
    }

    /// Index: move down one line, scrolling the region when at the bottom.
    pub fn index(&mut self) {
        let g = self.grid();
        let (row, top, bottom) = (g.row, g.scroll_top, g.scroll_bottom);
        if row == bottom {
            self.scroll_up_region(top, bottom, 1);
        } else {
            let rows = self.rows;
            let g = self.grid_mut();
            g.row = (g.row + 1).min(rows - 1);
        }
        let g = self.grid_mut();
        g.pending_wrap = false;
        self.touch();
    }

    /// Reverse index: move up one line, scrolling down at the top margin.
    pub fn reverse_index(&mut self) {
        let g = self.grid();
        let (row, top, bottom) = (g.row, g.scroll_top, g.scroll_bottom);
        if row == top {
            self.scroll_down_region(top, bottom, 1);
        } else {
            let g = self.grid_mut();
            g.row = g.row.saturating_sub(1);
        }
        let g = self.grid_mut();
        g.pending_wrap = false;
        self.touch();
    }

    pub fn line_feed(&mut self) {
        if self.new_line_mode {
            let g = self.grid_mut();
            g.col = 0;
        }
        self.index();
    }

    pub fn carriage_return(&mut self) {
        let g = self.grid_mut();
        g.col = 0;
        g.pending_wrap = false;
        self.touch();
    }

    pub fn backspace(&mut self) {
        let g = self.grid_mut();
        if g.pending_wrap {
            g.pending_wrap = false;
        } else if g.col > 0 {
            g.col -= 1;
        }
        self.touch();
    }

    pub fn tab_forward(&mut self, n: usize) {
        let cols = self.cols;
        let g = self.grid_mut();
        let mut col = g.col;
        for _ in 0..n {
            let mut next = None;
            for c in (col + 1)..cols {
                if self.tabs.get(c).copied().unwrap_or(false) {
                    next = Some(c);
                    break;
                }
            }
            col = next.unwrap_or(cols - 1);
        }
        let g = self.grid_mut();
        g.col = col.min(cols - 1);
        g.pending_wrap = false;
        self.touch();
    }

    pub fn tab_backward(&mut self, n: usize) {
        let g = self.grid_mut();
        let mut col = g.col;
        for _ in 0..n {
            let mut prev = None;
            for c in (0..col).rev() {
                if self.tabs.get(c).copied().unwrap_or(false) {
                    prev = Some(c);
                    break;
                }
            }
            col = prev.unwrap_or(0);
        }
        let g = self.grid_mut();
        g.col = col;
        g.pending_wrap = false;
        self.touch();
    }

    pub fn set_tab_stop(&mut self) {
        let col = self.grid().col;
        if let Some(stop) = self.tabs.get_mut(col) {
            *stop = true;
        }
    }

    pub fn clear_tab_stop(&mut self, col: usize, all: bool) {
        if all {
            self.tabs.fill(false);
        } else if let Some(stop) = self.tabs.get_mut(col) {
            *stop = false;
        }
    }

    pub fn bell(&mut self) {
        self.bell_count = self.bell_count.wrapping_add(1);
    }

    // ---------------------------------------------------------------- printing

    fn charset_char(&self, c: char) -> char {
        let charset = if self.gl == 1 { self.g1 } else { self.g0 };
        if charset == Charset::DecSpecialGraphics {
            dec_special(c).unwrap_or(c)
        } else {
            c
        }
    }

    /// Blank out any wide-character pair damaged by writing at (row, col).
    fn break_wide_at(&mut self, row: usize, col: usize) {
        let cols = self.cols;
        let (cell, left, right) = {
            let cells = &self.grid().rows[row];
            (
                cells[col],
                if col > 0 { Some(cells[col - 1]) } else { None },
                if col + 1 < cols {
                    Some(cells[col + 1])
                } else {
                    None
                },
            )
        };
        let mut blank_positions: Vec<(usize, Attrs)> = Vec::new();
        if cell.width == 0 {
            if let Some(l) = left {
                blank_positions.push((col - 1, l.attrs));
            }
        } else if cell.width == 2 {
            if let Some(r) = right {
                if r.width == 0 {
                    blank_positions.push((col + 1, r.attrs));
                }
            }
        }
        let grid = self.grid_mut();
        for (c, attrs) in blank_positions {
            if c < cols {
                grid.rows[row][c] = Cell::blank(attrs);
            }
        }
    }

    fn fix_row_wide(cells: &mut [Cell]) {
        let n = cells.len();
        for i in 0..n {
            if cells[i].width == 2 {
                let valid = i + 1 < n && cells[i + 1].width == 0;
                if !valid {
                    let attrs = cells[i].attrs;
                    cells[i] = Cell::blank(attrs);
                    if i + 1 < n && cells[i + 1].width == 0 {
                        cells[i + 1] = Cell::blank(attrs);
                    }
                }
            } else if cells[i].width == 0 {
                let valid = i > 0 && cells[i - 1].width == 2;
                if !valid {
                    let attrs = cells[i].attrs;
                    cells[i] = Cell::blank(attrs);
                }
            }
        }
    }

    fn wrap_next_line(&mut self) {
        let auto = self.auto_wrap;
        let (row, bottom, top) = {
            let g = self.grid();
            (g.row, g.scroll_bottom, g.scroll_top)
        };
        let rows = self.rows;
        {
            let g = self.grid_mut();
            if auto && row < rows {
                g.wrapped[row] = true;
            }
            g.pending_wrap = false;
        }
        if row == bottom {
            self.scroll_up_region(top, bottom, 1);
            let g = self.grid_mut();
            g.col = 0;
        } else {
            let rows = self.rows;
            let g = self.grid_mut();
            g.row = (row + 1).min(rows - 1);
            g.col = 0;
        }
        self.touch();
    }

    pub fn print(&mut self, raw: char) {
        let c = self.charset_char(raw);
        let width = UnicodeWidthChar::width(c).unwrap_or(0);

        if width == 0 {
            self.attach_combining(c);
            return;
        }

        let cols = self.cols;
        let mut w = width.min(2) as u8;
        if w == 2 && cols < 2 {
            w = 1;
        }

        // Wrap handling before placing a character.
        {
            let g = self.grid();
            if g.pending_wrap {
                if self.auto_wrap {
                    self.wrap_next_line();
                } else {
                    self.grid_mut().pending_wrap = false;
                }
            }
        }

        if w == 2 && self.grid().col == cols - 1 {
            if self.auto_wrap {
                self.wrap_next_line();
            } else {
                // Not enough room for a double-width glyph at the right edge.
                return;
            }
        }

        let (row, col) = {
            let g = self.grid();
            (g.row, g.col)
        };

        if self.insert_mode {
            let shift = w as usize;
            let blank = self.blank_cell();
            let row_cells = &mut self.grid_mut().rows[row];
            if col + shift < cols {
                for c in (col..cols - shift).rev() {
                    row_cells[c + shift] = row_cells[c];
                }
                for slot in &mut row_cells[col..col + shift] {
                    *slot = blank;
                }
            } else {
                for slot in &mut row_cells[col..] {
                    *slot = blank;
                }
            }
            Self::fix_row_wide(row_cells);
        }

        self.break_wide_at(row, col);
        if w == 2 {
            self.break_wide_at(row, col + 1);
        }

        let attrs = self.pen;
        let new_col = col + w as usize;
        {
            let blank = self.blank_cell();
            let g = self.grid_mut();
            let row_cells = &mut g.rows[row];
            if w == 2 {
                row_cells[col] = Cell {
                    ch: c,
                    combining: ['\0'; MAX_COMBINING],
                    combining_len: 0,
                    width: 2,
                    attrs,
                };
                row_cells[col + 1] = Cell::blank(attrs);
                row_cells[col + 1].width = 0;
                row_cells[col + 1].ch = ' ';
            } else {
                row_cells[col] = Cell {
                    ch: c,
                    combining: ['\0'; MAX_COMBINING],
                    combining_len: 0,
                    width: 1,
                    attrs,
                };
                // If the old cell was wide and we broke it above, its
                // continuation has already been blanked. Avoid unused warning.
                let _ = &blank;
            }
        }

        self.last_printed = Some(c);
        let g = self.grid_mut();
        if new_col >= cols {
            g.col = cols - 1;
            g.pending_wrap = true;
        } else {
            g.col = new_col;
        }
        self.touch();
    }

    fn attach_combining(&mut self, c: char) {
        let cols = self.cols;
        let (row, col, pending) = {
            let g = self.grid();
            (g.row, g.col, g.pending_wrap)
        };
        let (tr, tc) = if pending {
            (row, col)
        } else if col > 0 {
            let mut tc = col - 1;
            if self.grid().rows[row][tc].width == 0 && tc > 0 {
                tc -= 1;
            }
            (row, tc)
        } else if row > 0 && self.grid().wrapped[row - 1] {
            (row - 1, cols - 1)
        } else {
            return;
        };
        let g = self.grid_mut();
        let cell = &mut g.rows[tr][tc];
        if cell.width == 0 {
            return;
        }
        if (cell.combining_len as usize) < MAX_COMBINING {
            cell.combining[cell.combining_len as usize] = c;
            cell.combining_len += 1;
        }
        self.touch();
    }

    pub fn repeat_last(&mut self, n: usize) {
        if let Some(c) = self.last_printed {
            let n = n.min(self.cols * self.rows).max(1);
            for _ in 0..n {
                self.print(c);
            }
        }
    }

    // ---------------------------------------------------------------- erasing & editing

    fn clear_row_range(&mut self, row: usize, start: usize, end: usize) {
        let cols = self.cols;
        let start = start.min(cols);
        let end = end.min(cols);
        if start >= end {
            return;
        }
        let blank = self.blank_cell();
        let mut to_blank: Vec<(usize, Attrs)> = Vec::new();
        {
            let cells = &self.grid().rows[row];
            for (c, cell) in cells.iter().enumerate().take(end).skip(start) {
                if cell.width == 0 {
                    // Erasing half of a wide glyph blanks the lead cell too
                    // unless the lead itself is inside the range.
                    if c == start && c > 0 {
                        to_blank.push((c - 1, cells[c - 1].attrs));
                    }
                }
                to_blank.push((c, cell.attrs));
            }
        }
        let erase_attrs = self.erase_attrs();
        let mut extra_right: Option<usize> = None;
        {
            let cells = &self.grid().rows[row];
            if end < cols && cells[end].width == 0 {
                extra_right = Some(end);
            }
        }
        let g = self.grid_mut();
        let cells = &mut g.rows[row];
        for (c, _) in to_blank {
            if c < cols {
                cells[c] = blank;
            }
        }
        if let Some(c) = extra_right {
            cells[c] = Cell::blank(erase_attrs);
        }
        self.touch();
    }

    pub fn erase_display(&mut self, mode: u16) {
        let (row, col) = {
            let g = self.grid();
            (g.row, g.col)
        };
        let rows = self.rows;
        let cols = self.cols;
        match mode {
            0 => {
                self.clear_row_range(row, col, cols);
                for r in (row + 1)..rows {
                    self.clear_row_range(r, 0, cols);
                }
            }
            1 => {
                for r in 0..row {
                    self.clear_row_range(r, 0, cols);
                }
                self.clear_row_range(row, 0, col + 1);
            }
            2 => {
                for r in 0..rows {
                    self.clear_row_range(r, 0, cols);
                }
            }
            3 => {
                self.scrollback.clear();
                self.scrollback_wrapped.clear();
                self.touch();
            }
            _ => {}
        }
    }

    pub fn erase_line(&mut self, mode: u16) {
        let (row, col) = {
            let g = self.grid();
            (g.row, g.col)
        };
        let cols = self.cols;
        match mode {
            0 => self.clear_row_range(row, col, cols),
            1 => self.clear_row_range(row, 0, col + 1),
            2 => self.clear_row_range(row, 0, cols),
            _ => {}
        }
    }

    pub fn erase_chars(&mut self, n: usize) {
        let (row, col) = {
            let g = self.grid();
            (g.row, g.col)
        };
        self.clear_row_range(row, col, col.saturating_add(n));
    }

    pub fn insert_chars(&mut self, n: usize) {
        if n == 0 {
            return;
        }
        let cols = self.cols;
        let (row, col) = {
            let g = self.grid();
            (g.row, g.col)
        };
        self.break_wide_at(row, col);
        let blank = self.blank_cell();
        {
            let cells = &mut self.grid_mut().rows[row];
            if n >= cols - col {
                for cell in &mut cells[col..] {
                    *cell = blank;
                }
            } else {
                cells[col..].rotate_right(n);
                for cell in &mut cells[col..col + n] {
                    *cell = blank;
                }
            }
            Self::fix_row_wide(cells);
        }
        self.touch();
    }

    pub fn delete_chars(&mut self, n: usize) {
        if n == 0 {
            return;
        }
        let cols = self.cols;
        let (row, col) = {
            let g = self.grid();
            (g.row, g.col)
        };
        self.break_wide_at(row, col);
        let blank = self.blank_cell();
        {
            let cells = &mut self.grid_mut().rows[row];
            if n >= cols - col {
                for cell in &mut cells[col..] {
                    *cell = blank;
                }
            } else {
                cells[col..].rotate_left(n);
                for cell in &mut cells[cols - n..] {
                    *cell = blank;
                }
            }
            Self::fix_row_wide(cells);
        }
        self.touch();
    }

    pub fn insert_lines(&mut self, n: usize) {
        let within = self.active_position_in_region();
        if !within {
            return;
        }
        let (row, bottom) = {
            let g = self.grid();
            (g.row, g.scroll_bottom)
        };
        self.scroll_down_region(row, bottom, n);
        let g = self.grid_mut();
        g.col = 0;
        g.pending_wrap = false;
        self.touch();
    }

    pub fn delete_lines(&mut self, n: usize) {
        let within = self.active_position_in_region();
        if !within {
            return;
        }
        let (row, bottom) = {
            let g = self.grid();
            (g.row, g.scroll_bottom)
        };
        self.scroll_up_region(row, bottom, n);
        let g = self.grid_mut();
        g.col = 0;
        g.pending_wrap = false;
        self.touch();
    }

    // ---------------------------------------------------------------- modes

    pub fn set_alt_screen(&mut self, on: bool, save_cursor: bool, clear: bool) {
        if on == self.alt_screen {
            if on && clear {
                self.clear_alt_grid();
            }
            return;
        }
        if on {
            if save_cursor {
                self.save_cursor();
            }
            self.alt_screen = true;
            if clear {
                self.clear_alt_grid();
            }
            let cols = self.cols;
            let rows = self.rows;
            let g = &mut self.alt;
            g.row = 0;
            g.col = 0;
            g.pending_wrap = false;
            g.scroll_top = 0;
            g.scroll_bottom = rows - 1;
            let _ = cols;
        } else {
            self.alt_screen = false;
            if save_cursor {
                self.restore_cursor();
            } else {
                let (rows, cols) = (self.rows, self.cols);
                let g = &mut self.main;
                g.row = g.row.min(rows - 1);
                g.col = g.col.min(cols - 1);
                g.pending_wrap = false;
            }
        }
        self.touch();
    }

    fn clear_alt_grid(&mut self) {
        let cols = self.cols;
        let blank = self.blank_cell();
        let g = &mut self.alt;
        for row in &mut g.rows {
            for cell in row.iter_mut() {
                *cell = blank;
            }
        }
        g.wrapped.fill(false);
        let _ = cols;
    }

    pub fn set_dec_mode(&mut self, mode: u16, enable: bool) {
        match mode {
            1 => self.app_cursor_keys = enable,
            6 => {
                self.origin_mode = enable;
                self.cursor_home();
            }
            7 => self.auto_wrap = enable,
            25 => self.cursor_visible = enable,
            47 | 1047 => self.set_alt_screen(enable, false, false),
            1048 => {
                if enable {
                    self.save_cursor();
                } else {
                    self.restore_cursor();
                }
            }
            1049 => self.set_alt_screen(enable, true, true),
            1000 => self.mouse_click = enable,
            1002 => self.mouse_drag = enable,
            1003 => self.mouse_motion = enable,
            1004 => self.focus_events = enable,
            1006 => self.mouse_sgr = enable,
            2004 => self.bracketed_paste = enable,
            _ => {}
        }
        if matches!(mode, 1000 | 1002 | 1003) && !enable {
            // If an app disables the highest mode, keep any remaining mode.
            if mode == 1003 {
                self.mouse_motion = false;
            } else if mode == 1002 {
                self.mouse_drag = false;
            } else if mode == 1000 {
                self.mouse_click = false;
            }
        }
        self.touch();
    }

    pub fn set_ansi_mode(&mut self, mode: u16, enable: bool) {
        match mode {
            4 => self.insert_mode = enable,
            20 => self.new_line_mode = enable,
            _ => {}
        }
        self.touch();
    }

    pub fn set_cursor_style(&mut self, param: u16) {
        self.cursor_style = match param {
            0..=2 => CursorStyle::Block,
            3 | 4 => CursorStyle::Underline,
            5 | 6 => CursorStyle::Bar,
            _ => CursorStyle::Block,
        };
        self.touch();
    }

    pub fn push_title(&mut self) {
        if self.title_stack.len() >= 16 {
            self.title_stack.remove(0);
        }
        self.title_stack.push(self.title.clone());
    }

    pub fn pop_title(&mut self) {
        if let Some(t) = self.title_stack.pop() {
            self.title = t;
            self.touch();
        }
    }

    pub fn set_title(&mut self, title: String) {
        let cleaned: String = title
            .chars()
            .filter(|c| !c.is_control())
            .take(512)
            .collect();
        if cleaned != self.title {
            self.title = cleaned;
            self.touch();
        }
    }

    pub fn set_charset(&mut self, which: u8, charset: Charset) {
        match which {
            0 => self.g0 = charset,
            1 => self.g1 = charset,
            _ => {}
        }
    }

    pub fn shift_out(&mut self) {
        self.gl = 1;
    }

    pub fn shift_in(&mut self) {
        self.gl = 0;
    }

    /// DECALN: fill the screen with 'E' for alignment testing.
    pub fn alignment_pattern(&mut self) {
        let cols = self.cols;
        let rows = self.rows;
        let cell = Cell {
            ch: 'E',
            combining: ['\0'; MAX_COMBINING],
            combining_len: 0,
            width: 1,
            attrs: Attrs::default(),
        };
        let g = self.grid_mut();
        for row in g.rows.iter_mut().take(rows) {
            for c in row.iter_mut().take(cols) {
                *c = cell;
            }
        }
        g.row = 0;
        g.col = 0;
        g.pending_wrap = false;
        g.scroll_top = 0;
        g.scroll_bottom = rows - 1;
        self.touch();
    }

    /// Full reset (RIS / ESC c).
    pub fn hard_reset(&mut self) {
        let cols = self.cols;
        let rows = self.rows;
        self.main = Grid::new(cols, rows);
        self.alt = Grid::new(cols, rows);
        self.alt_screen = false;
        self.pen = Attrs::default();
        self.auto_wrap = true;
        self.origin_mode = false;
        self.insert_mode = false;
        self.new_line_mode = false;
        self.cursor_visible = true;
        self.cursor_style = CursorStyle::Block;
        self.app_cursor_keys = false;
        self.app_keypad = false;
        self.bracketed_paste = false;
        self.focus_events = false;
        self.mouse_click = false;
        self.mouse_drag = false;
        self.mouse_motion = false;
        self.mouse_sgr = false;
        self.tabs = (0..cols).map(|c| c % 8 == 0).collect();
        self.g0 = Charset::Ascii;
        self.g1 = Charset::Ascii;
        self.gl = 0;
        self.last_printed = None;
        self.title_stack.clear();
        self.touch();
    }

    /// Soft terminal reset (CSI ! p): reset attributes and modes without
    /// clearing the screen contents.
    pub fn soft_reset(&mut self) {
        self.pen = Attrs::default();
        self.auto_wrap = true;
        self.origin_mode = false;
        self.insert_mode = false;
        self.new_line_mode = false;
        self.cursor_visible = true;
        self.cursor_style = CursorStyle::Block;
        self.app_cursor_keys = false;
        self.app_keypad = false;
        self.g0 = Charset::Ascii;
        self.g1 = Charset::Ascii;
        self.gl = 0;
        let rows = self.rows;
        {
            let g = self.grid_mut();
            g.scroll_top = 0;
            g.scroll_bottom = rows - 1;
            g.saved = None;
        }
        self.cursor_home();
    }

    /// Clear the visible screen and move the cursor home (Ctrl+L helper).
    pub fn clear_screen(&mut self) {
        self.alt_screen = false;
        self.pen = Attrs::default();
        let cols = self.cols;
        let rows = self.rows;
        let blank = Cell::blank(Attrs::default());
        for row in &mut self.main.rows {
            for cell in row.iter_mut() {
                *cell = blank;
            }
        }
        self.main.wrapped.fill(false);
        self.main.row = 0;
        self.main.col = 0;
        self.main.pending_wrap = false;
        self.main.scroll_top = 0;
        self.main.scroll_bottom = rows - 1;
        let _ = cols;
        self.touch();
    }

    // ---------------------------------------------------------------- resize

    /// Resize the terminal. The cursor is kept inside the grid, and rows that
    /// would fall off the top of the main screen are pushed into scrollback so
    /// growing the window again brings them back.
    pub fn resize(&mut self, new_cols: usize, new_rows: usize) {
        let new_cols = new_cols.max(2);
        let new_rows = new_rows.max(1);
        if new_cols == self.cols && new_rows == self.rows {
            return;
        }

        // Adjust tab stops.
        let mut tabs = vec![false; new_cols];
        for (c, stop) in self.tabs.iter().enumerate() {
            if c < new_cols {
                tabs[c] = *stop;
            }
        }
        for (c, stop) in tabs.iter_mut().enumerate() {
            if c >= self.tabs.len() && c % 8 == 0 {
                *stop = true;
            }
        }
        self.tabs = tabs;

        let blank_default = Cell::blank(Attrs::default());
        let old_cols = self.cols;
        let old_rows = self.rows;

        // Columns: truncate or pad for every stored line.
        if new_cols != old_cols {
            let reshape = |rows: &mut Vec<Vec<Cell>>| {
                for row in rows.iter_mut() {
                    if new_cols < old_cols {
                        row.truncate(new_cols);
                        Self::fix_row_wide(row);
                    } else {
                        row.resize(new_cols, blank_default);
                    }
                }
            };
            reshape(&mut self.main.rows);
            reshape(&mut self.alt.rows);
            for line in self.scrollback.iter_mut() {
                if new_cols < old_cols {
                    line.truncate(new_cols);
                    Self::fix_row_wide(line);
                } else {
                    line.resize(new_cols, blank_default);
                }
            }
        }

        // Rows: main screen pushes/pulls scrollback lines; alt screen just
        // truncates or extends.
        if new_rows < old_rows {
            // Truncate alt from the bottom.
            self.alt.rows.truncate(new_rows);
            self.alt.wrapped.truncate(new_rows);
            // Main: drop lines from the top into scrollback.
            let drop = old_rows - new_rows;
            for _ in 0..drop {
                let line = self.main.rows.remove(0);
                let wrapped = self.main.wrapped.remove(0);
                self.scrollback.push_back(line);
                self.scrollback_wrapped.push_back(wrapped);
                while self.scrollback.len() > self.scrollback_limit {
                    self.scrollback.pop_front();
                    self.scrollback_wrapped.pop_front();
                }
            }
            self.main.row = self.main.row.saturating_sub(drop);
        } else if new_rows > old_rows {
            let grow = new_rows - old_rows;
            self.alt
                .rows
                .resize_with(new_rows, || vec![blank_default; new_cols]);
            self.alt.wrapped.resize(new_rows, false);
            // Pull lines back from scrollback before appending blank lines.
            for _ in 0..grow {
                if let Some(line) = self.scrollback.pop_back() {
                    let wrapped = self.scrollback_wrapped.pop_back().unwrap_or(false);
                    self.main.rows.insert(0, line);
                    self.main.wrapped.insert(0, wrapped);
                    self.main.row = (self.main.row + 1).min(new_rows - 1);
                } else {
                    self.main.rows.push(vec![blank_default; new_cols]);
                    self.main.wrapped.push(false);
                }
            }
        }

        self.cols = new_cols;
        self.rows = new_rows;

        for g in [&mut self.main, &mut self.alt] {
            g.scroll_top = 0;
            g.scroll_bottom = new_rows - 1;
            g.row = g.row.min(new_rows - 1);
            g.col = g.col.min(new_cols - 1);
            g.pending_wrap = false;
            if let Some(saved) = &mut g.saved {
                saved.row = saved.row.min(new_rows - 1);
                saved.col = saved.col.min(new_cols - 1);
            }
        }
        self.touch();
    }
}

fn dec_special(c: char) -> Option<char> {
    if !('`'..='~').contains(&c) {
        return None;
    }
    Some(match c {
        '`' => '◆',
        'a' => '▒',
        'b' => '␉',
        'c' => '␌',
        'd' => '␍',
        'e' => '␊',
        'f' => '°',
        'g' => '±',
        'h' => '␤',
        'i' => '␋',
        'j' => '┘',
        'k' => '┐',
        'l' => '┌',
        'm' => '└',
        'n' => '┼',
        'o' => '⎺',
        'p' => '⎻',
        'q' => '─',
        'r' => '⎼',
        's' => '⎽',
        't' => '├',
        'u' => '┤',
        'v' => '┴',
        'w' => '┬',
        'x' => '│',
        'y' => '≤',
        'z' => '≥',
        '{' => 'π',
        '|' => '≠',
        '}' => '£',
        '~' => '·',
        _ => return None,
    })
}

pub fn cells_to_text(cells: &[Cell]) -> String {
    let mut out = String::with_capacity(cells.len());
    for cell in cells {
        if cell.width == 0 {
            continue;
        }
        out.push(cell.ch);
        for &mark in cell.combining.iter().take(cell.combining_len as usize) {
            out.push(mark);
        }
    }
    out
}

/// Terminal emulator with its streaming VTE parser.
pub struct Terminal {
    parser: vte::Parser,
    emu: Emulator,
}

impl std::fmt::Debug for Terminal {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.debug_struct("Terminal")
            .field("cols", &self.emu.cols)
            .field("rows", &self.emu.rows)
            .finish()
    }
}

impl Terminal {
    pub fn new(cols: usize, rows: usize) -> Self {
        Self {
            parser: vte::Parser::new(),
            emu: Emulator::new(cols, rows),
        }
    }

    pub fn feed(&mut self, bytes: &[u8]) {
        self.parser.advance(&mut self.emu, bytes);
    }

    pub fn emulator(&self) -> &Emulator {
        &self.emu
    }

    pub fn emulator_mut(&mut self) -> &mut Emulator {
        &mut self.emu
    }
}

impl Deref for Terminal {
    type Target = Emulator;

    fn deref(&self) -> &Self::Target {
        &self.emu
    }
}

impl DerefMut for Terminal {
    fn deref_mut(&mut self) -> &mut Self::Target {
        &mut self.emu
    }
}
