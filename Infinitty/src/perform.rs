// Infinitty - VT sequence dispatcher layered on the screen model.
// SPDX-License-Identifier: MIT

use vte::{Params, Perform};

use crate::terminal::{Attrs, Color, Emulator};
pub const VERSION: &str = env!("CARGO_PKG_VERSION");

fn first(group: &[u16]) -> u16 {
    group.first().copied().unwrap_or(0)
}

fn nz(value: u16) -> usize {
    value.max(1) as usize
}

impl Emulator {
    /// Drain a pending OSC 52 clipboard write, if any.
    pub fn take_clipboard(&mut self) -> Option<String> {
        self.clipboard.take()
    }

    fn sgr(&mut self, params: &[&[u16]]) {
        if params.is_empty() {
            self.pen = Attrs::default();
            return;
        }
        let mut i = 0;
        while i < params.len() {
            let group = params[i];
            let code = first(group);
            match code {
                0 => self.pen = Attrs::default(),
                1 => self.pen.set(Attrs::BOLD),
                2 => self.pen.set(Attrs::DIM),
                3 => self.pen.set(Attrs::ITALIC),
                4 => {
                    if group.len() > 1 && group[1] == 0 {
                        self.pen.clear(Attrs::UNDERLINE);
                    } else {
                        self.pen.set(Attrs::UNDERLINE);
                    }
                }
                5 | 6 => self.pen.set(Attrs::BLINK),
                7 => self.pen.set(Attrs::REVERSE),
                8 => self.pen.set(Attrs::HIDDEN),
                9 => self.pen.set(Attrs::STRIKE),
                21 => self.pen.set(Attrs::UNDERLINE),
                22 => {
                    self.pen.clear(Attrs::BOLD);
                    self.pen.clear(Attrs::DIM);
                }
                23 => self.pen.clear(Attrs::ITALIC),
                24 => self.pen.clear(Attrs::UNDERLINE),
                25 => self.pen.clear(Attrs::BLINK),
                27 => self.pen.clear(Attrs::REVERSE),
                28 => self.pen.clear(Attrs::HIDDEN),
                29 => self.pen.clear(Attrs::STRIKE),
                30..=37 => self.pen.fg = Color::Indexed((code - 30) as u8),
                38 | 48 | 58 => {
                    let mut color: Option<Color> = None;
                    if group.len() > 1 {
                        // Colon-separated form: 38:5:n or 38:2:[cs]:r:g:b.
                        match group[1] {
                            5 => {
                                if let Some(v) = group.get(2) {
                                    color = Some(Color::Indexed((*v).min(255) as u8));
                                }
                            }
                            2 => {
                                let (r, g, b) = if group.len() >= 6 {
                                    (group[3], group[4], group[5])
                                } else if group.len() >= 5 {
                                    (group[2], group[3], group[4])
                                } else {
                                    (0, 0, 0)
                                };
                                color = Some(Color::Rgb(
                                    r.min(255) as u8,
                                    g.min(255) as u8,
                                    b.min(255) as u8,
                                ));
                            }
                            _ => {}
                        }
                    } else {
                        let mode = params.get(i + 1).map(|p| first(p)).unwrap_or(0);
                        match mode {
                            5 => {
                                if let Some(v) = params.get(i + 2) {
                                    color = Some(Color::Indexed(first(v).min(255) as u8));
                                }
                                i += 2;
                            }
                            2 => {
                                let r = params.get(i + 2).map(|p| first(p)).unwrap_or(0);
                                let g = params.get(i + 3).map(|p| first(p)).unwrap_or(0);
                                let b = params.get(i + 4).map(|p| first(p)).unwrap_or(0);
                                color = Some(Color::Rgb(
                                    r.min(255) as u8,
                                    g.min(255) as u8,
                                    b.min(255) as u8,
                                ));
                                i += 4;
                            }
                            _ => {
                                i += 1;
                            }
                        }
                    }
                    if let Some(c) = color {
                        match code {
                            38 => self.pen.fg = c,
                            48 => self.pen.bg = c,
                            _ => self.pen.underline_color = c,
                        }
                    }
                }
                39 => self.pen.fg = Color::Default,
                40..=47 => self.pen.bg = Color::Indexed((code - 40) as u8),
                49 => self.pen.bg = Color::Default,
                59 => self.pen.underline_color = Color::Default,
                90..=97 => self.pen.fg = Color::Indexed((code - 90 + 8) as u8),
                100..=107 => self.pen.bg = Color::Indexed((code - 100 + 8) as u8),
                _ => {}
            }
            i += 1;
        }
    }

    fn report_cursor(&mut self, private: bool) {
        let (mut row, col) = self.cursor();
        if self.origin_mode && row >= self.scroll_top() {
            row -= self.scroll_top();
        }
        let text = if private {
            format!("\x1b[?{};{}R", row + 1, col + 1)
        } else {
            format!("\x1b[{};{}R", row + 1, col + 1)
        };
        self.queue_response(text.as_bytes());
    }

    fn xtwinops(&mut self, params: &[&[u16]]) {
        let op = params.first().map(|p| first(p)).unwrap_or(0);
        match op {
            18 => {
                let text = format!("\x1b[8;{};{}t", self.rows(), self.cols());
                self.queue_response(text.as_bytes());
            }
            22 => self.push_title(),
            23 => self.pop_title(),
            _ => {}
        }
    }

    fn csi_dispatch_impl(
        &mut self,
        params: &Params,
        intermediates: &[u8],
        ignore: bool,
        action: char,
    ) {
        if ignore {
            return;
        }
        let groups: Vec<&[u16]> = params.iter().collect();
        let p0 = groups.first().map(|p| first(p)).unwrap_or(0);
        let p1 = groups.get(1).map(|p| first(p)).unwrap_or(0);
        let private = intermediates.first() == Some(&b'?');
        let gt = intermediates.first() == Some(&b'>');
        let bang = intermediates.first() == Some(&b'!');
        let space = intermediates.first() == Some(&b' ');

        if private {
            match action {
                'h' | 'l' => {
                    let enable = action == 'h';
                    for group in &groups {
                        self.set_dec_mode(first(group), enable);
                    }
                }
                'J' => self.erase_display(p0),
                'K' => self.erase_line(p0),
                'n' => {
                    if p0 == 6 {
                        self.report_cursor(true);
                    } else if p0 == 15 {
                        self.queue_response(b"\x1b[?19n");
                    }
                }
                'u' => {
                    // Kitty keyboard protocol query: report no enhancements.
                    self.queue_response(b"\x1b[?0u");
                }
                't' if p0 == 18 => {
                    let text = format!("\x1b[?8;{};{}t", self.rows(), self.cols());
                    self.queue_response(text.as_bytes());
                }
                _ => {}
            }
            return;
        }

        if gt {
            match action {
                'c' => self.queue_response(b"\x1b[>1;10;0c"),
                'q' => {
                    let text = format!("\x1bP>|Infinitty({})\x1b\\", VERSION);
                    self.queue_response(text.as_bytes());
                }
                _ => {}
            }
            return;
        }

        if space {
            if action == 'q' {
                self.set_cursor_style(if groups.is_empty() { 0 } else { p0 });
            }
            return;
        }

        if bang {
            if action == 'p' {
                self.soft_reset();
            }
            return;
        }

        match action {
            '@' => self.insert_chars(nz(p0)),
            'A' => self.cursor_up(nz(p0)),
            'B' | 'e' => self.cursor_down(nz(p0)),
            'C' | 'a' => self.cursor_right(nz(p0)),
            'D' => self.cursor_left(nz(p0)),
            'E' => self.next_line(nz(p0)),
            'F' => self.prev_line(nz(p0)),
            'G' | '`' => self.set_col(nz(p0) - 1),
            'H' | 'f' => {
                let row = nz(p0) - 1;
                let col = nz(p1) - 1;
                self.set_cursor(row, col);
            }
            'I' => self.tab_forward(nz(p0)),
            'J' => self.erase_display(p0),
            'K' => self.erase_line(p0),
            'L' => self.insert_lines(nz(p0)),
            'M' => self.delete_lines(nz(p0)),
            'P' => self.delete_chars(nz(p0)),
            'S' => self.scroll_up(nz(p0)),
            'T' => {
                if groups.len() <= 1 {
                    self.scroll_down(nz(p0));
                }
            }
            'X' => self.erase_chars(nz(p0)),
            'Z' => self.tab_backward(nz(p0)),
            'b' => self.repeat_last(nz(p0)),
            'c' => {
                if p0 == 0 {
                    self.queue_response(b"\x1b[?62;22c");
                }
            }
            'd' => self.set_row(nz(p0) - 1),
            'g' => match p0 {
                0 => self.clear_tab_stop(self.cursor().1, false),
                3 => self.clear_tab_stop(0, true),
                _ => {}
            },
            'h' | 'l' => {
                let enable = action == 'h';
                for group in &groups {
                    self.set_ansi_mode(first(group), enable);
                }
            }
            'm' => self.sgr(&groups),
            'n' => match p0 {
                5 => self.queue_response(b"\x1b[0n"),
                6 => self.report_cursor(false),
                _ => {}
            },
            'r' => {
                let top = if groups.is_empty() || p0 == 0 { 1 } else { p0 };
                let bottom = if groups.len() < 2 || p1 == 0 {
                    self.rows() as u16
                } else {
                    p1
                };
                self.set_scroll_region(top as usize - 1, bottom as usize - 1);
            }
            's' => {
                if groups.is_empty() {
                    self.save_cursor();
                }
            }
            't' => self.xtwinops(&groups),
            'u' => {
                if groups.is_empty() {
                    self.restore_cursor();
                }
            }
            'x' => {
                // DECREQTPARM: report normal parity, no transmission limits.
                self.queue_response(b"\x1b[2;1;1;112;112;1;0x");
            }
            _ => {}
        }
    }

    fn osc_dispatch_impl(&mut self, params: &[&[u8]], _bell_terminated: bool) {
        let Some(id_bytes) = params.first() else {
            return;
        };
        let Ok(id_str) = std::str::from_utf8(id_bytes) else {
            return;
        };
        let Ok(id) = id_str.trim().parse::<u16>() else {
            return;
        };
        match id {
            0 | 2 => {
                let title = params[1..]
                    .iter()
                    .map(|p| String::from_utf8_lossy(p))
                    .collect::<Vec<_>>()
                    .join(";");
                self.set_title(title);
            }
            10..=12 => {
                if params.get(1).map(|p| *p == b"?") == Some(true) {
                    let palette = self.theme().palette();
                    let rgb = match id {
                        10 => palette.foreground,
                        11 => palette.background,
                        _ => palette.accent,
                    };
                    let text = format!(
                        "\x1b]{};rgb:{:02x}{:02x}/{:02x}{:02x}/{:02x}{:02x}\x1b\\",
                        id, rgb[0], rgb[0], rgb[1], rgb[1], rgb[2], rgb[2]
                    );
                    self.queue_response(text.as_bytes());
                }
            }
            4 => {
                // OSC 4 ; index ; ? ST  -> palette query
                let palette = self.theme().palette();
                let mut replies = String::new();
                let mut i = 1;
                while i + 1 < params.len() {
                    if params[i + 1] == b"?" {
                        if let Ok(text) = std::str::from_utf8(params[i]) {
                            if let Ok(index) = text.trim().parse::<u8>() {
                                let c = palette.indexed_color(index);
                                replies.push_str(&format!(
                                    "\x1b]4;{};rgb:{:02x}{:02x}/{:02x}{:02x}/{:02x}{:02x}\x1b\\",
                                    index, c[0], c[0], c[1], c[1], c[2], c[2]
                                ));
                            }
                        }
                    }
                    i += 2;
                }
                if !replies.is_empty() {
                    self.queue_response(replies.as_bytes());
                }
            }
            52 => {
                // OSC 52 ; selection ; base64 [ST]
                if params.len() >= 3 {
                    let selection = params[1];
                    let data = params[2];
                    if data == b"?" {
                        return;
                    }
                    let clipboard_selection = selection.is_empty()
                        || selection.contains(&b'c')
                        || selection.contains(&b'p');
                    if clipboard_selection {
                        if data.is_empty() {
                            self.clipboard = Some(String::new());
                        } else if let Some(bytes) = base64_decode(data) {
                            if let Ok(text) = String::from_utf8(bytes) {
                                self.clipboard = Some(text);
                            }
                        }
                    }
                }
            }
            _ => {}
        }
    }

    fn esc_dispatch_impl(&mut self, intermediates: &[u8], _ignore: bool, byte: u8) {
        if let Some(&first) = intermediates.first() {
            match first {
                b'(' => {
                    let cs = if byte == b'0' {
                        crate::terminal::Charset::DecSpecialGraphics
                    } else {
                        crate::terminal::Charset::Ascii
                    };
                    self.set_charset(0, cs);
                }
                b')' => {
                    let cs = if byte == b'0' {
                        crate::terminal::Charset::DecSpecialGraphics
                    } else {
                        crate::terminal::Charset::Ascii
                    };
                    self.set_charset(1, cs);
                }
                b'#' if byte == b'8' => self.alignment_pattern(),
                _ => {}
            }
            return;
        }
        match byte {
            b'7' => self.save_cursor(),
            b'8' => self.restore_cursor(),
            b'D' => self.index(),
            b'E' => {
                self.carriage_return();
                self.index();
            }
            b'H' => self.set_tab_stop(),
            b'M' => self.reverse_index(),
            b'Z' => self.queue_response(b"\x1b[?62;22c"),
            b'c' => self.hard_reset(),
            b'=' => self.app_keypad = true,
            b'>' => self.app_keypad = false,
            _ => {}
        }
    }
}

impl Perform for Emulator {
    fn print(&mut self, c: char) {
        Emulator::print(self, c);
    }

    fn execute(&mut self, byte: u8) {
        match byte {
            0x07 => self.bell(),
            0x08 => self.backspace(),
            0x09 => self.tab_forward(1),
            0x0A..=0x0C => self.line_feed(),
            0x0D => self.carriage_return(),
            0x0E => self.shift_out(),
            0x0F => self.shift_in(),
            _ => {}
        }
    }

    fn osc_dispatch(&mut self, params: &[&[u8]], bell_terminated: bool) {
        self.osc_dispatch_impl(params, bell_terminated);
    }

    fn csi_dispatch(&mut self, params: &Params, intermediates: &[u8], ignore: bool, action: char) {
        self.csi_dispatch_impl(params, intermediates, ignore, action);
    }

    fn esc_dispatch(&mut self, intermediates: &[u8], ignore: bool, byte: u8) {
        self.esc_dispatch_impl(intermediates, ignore, byte);
    }
}

fn base64_decode(input: &[u8]) -> Option<Vec<u8>> {
    let mut out = Vec::with_capacity(input.len() * 3 / 4);
    let mut buffer: u32 = 0;
    let mut bits: u8 = 0;
    for &b in input {
        if b == b'=' || b.is_ascii_whitespace() {
            continue;
        }
        let value = match b {
            b'A'..=b'Z' => b - b'A',
            b'a'..=b'z' => b - b'a' + 26,
            b'0'..=b'9' => b - b'0' + 52,
            b'+' => 62,
            b'/' => 63,
            _ => return None,
        } as u32;
        buffer = (buffer << 6) | value;
        bits += 6;
        if bits >= 8 {
            bits -= 8;
            out.push(((buffer >> bits) & 0xff) as u8);
        }
    }
    Some(out)
}
