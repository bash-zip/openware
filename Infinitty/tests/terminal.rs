use infinitty::terminal::{Attrs, Color, CursorStyle, MouseMode, Terminal};

fn text(term: &Terminal, row: usize) -> String {
    let cells = term.screen_row(row);
    let mut s = String::new();
    for c in cells.iter() {
        if c.width == 0 {
            continue;
        }
        s.push(c.ch);
    }
    s.trim_end().to_string()
}

#[test]
fn prints_text_and_moves_cursor() {
    let mut t = Terminal::new(20, 5);
    t.feed(b"hello\r\nworld");
    assert_eq!(text(&t, 0), "hello");
    assert_eq!(text(&t, 1), "world");
    assert_eq!(t.cursor(), (1, 5));
}

#[test]
fn wraps_at_right_edge() {
    let mut t = Terminal::new(5, 3);
    t.feed(b"abcdefg");
    assert_eq!(text(&t, 0), "abcde");
    assert_eq!(text(&t, 1), "fg");
    assert!(t.screen_row_wrapped(0));
    assert_eq!(t.cursor(), (1, 2));
}

#[test]
fn pending_wrap_is_cancelled_by_cr() {
    let mut t = Terminal::new(5, 3);
    t.feed(b"abcde\rX");
    assert_eq!(text(&t, 0), "Xbcde");
    assert_eq!(t.cursor(), (0, 1));
}

#[test]
fn scrolls_into_scrollback() {
    let mut t = Terminal::new(10, 3);
    t.feed(b"1\r\n2\r\n3\r\n4\r\n5");
    assert_eq!(t.scrollback_len(), 2);
    assert_eq!(t.global_line_text(0).unwrap(), "1");
    assert_eq!(t.global_line_text(1).unwrap(), "2");
    assert_eq!(text(&t, 0), "3");
    assert_eq!(text(&t, 2), "5");
    let view = t.rows_for_view(2);
    assert_eq!(view.len(), 3);
    assert_eq!(t.rows_for_view(1)[0].0[0].ch, '2');
}

#[test]
fn sgr_colors_and_flags() {
    let mut t = Terminal::new(30, 2);
    t.feed(b"\x1b[1;3;4;31mA\x1b[38;5;196mB\x1b[48;2;1;2;3;38;2;10;20;30mC\x1b[0mD");
    let a = t.cell(0, 0);
    assert!(a.attrs.has(Attrs::BOLD));
    assert!(a.attrs.has(Attrs::ITALIC));
    assert!(a.attrs.has(Attrs::UNDERLINE));
    assert_eq!(a.attrs.fg, Color::Indexed(1));
    let b = t.cell(0, 1);
    assert_eq!(b.attrs.fg, Color::Indexed(196));
    assert!(b.attrs.has(Attrs::BOLD));
    let c = t.cell(0, 2);
    assert_eq!(c.attrs.fg, Color::Rgb(10, 20, 30));
    assert_eq!(c.attrs.bg, Color::Rgb(1, 2, 3));
    let d = t.cell(0, 3);
    assert_eq!(d.attrs, Attrs::default());
}

#[test]
fn sgr_colon_truecolor_and_bright_colors() {
    let mut t = Terminal::new(20, 2);
    t.feed(b"\x1b[38:2::1:2:3;48:5:200mA\x1b[91;104mB");
    let a = t.cell(0, 0);
    assert_eq!(a.attrs.fg, Color::Rgb(1, 2, 3));
    assert_eq!(a.attrs.bg, Color::Indexed(200));
    let b = t.cell(0, 1);
    assert_eq!(b.attrs.fg, Color::Indexed(9));
    assert_eq!(b.attrs.bg, Color::Indexed(12));
}

#[test]
fn erase_display_and_line() {
    let mut t = Terminal::new(10, 3);
    t.feed(b"0123456789\r\nabcdefghij\r\nABCDEFGHIJ");
    t.feed(b"\x1b[2;5H\x1b[K");
    assert_eq!(text(&t, 1), "abcd");
    t.feed(b"\x1b[2J");
    assert_eq!(text(&t, 0), "");
    assert_eq!(text(&t, 2), "");
    t.feed(b"\x1b[H12345\x1b[3D\x1b[1K");
    assert_eq!(text(&t, 0), "   45");
}

#[test]
fn insert_delete_chars_and_lines() {
    let mut t = Terminal::new(8, 3);
    t.feed(b"abcdef\x1b[1;3H\x1b[2@");
    assert_eq!(text(&t, 0), "ab  cdef");
    t.feed(b"\x1b[2P");
    assert_eq!(text(&t, 0), "abcdef");
    t.feed(b"\r\nline2\r\nline3\x1b[1;1H\x1b[1L");
    assert_eq!(text(&t, 0), "");
    assert_eq!(text(&t, 1), "abcdef");
    t.feed(b"\x1b[1M");
    assert_eq!(text(&t, 0), "abcdef");
    assert_eq!(text(&t, 1), "line2");
}

#[test]
fn scroll_region_limits_scrolling() {
    let mut t = Terminal::new(10, 5);
    t.feed(b"top\r\n2\r\n3\r\n4\r\nbottom");
    t.feed(b"\x1b[2;4r");
    assert_eq!(t.scroll_top(), 1);
    assert_eq!(t.scroll_bottom(), 3);
    // Home is inside the region when origin mode is off -> row 0.
    t.feed(b"\x1b[4;1H\nX");
    assert_eq!(text(&t, 0), "top");
    assert_eq!(text(&t, 1), "3");
    assert_eq!(text(&t, 2), "4");
    assert_eq!(text(&t, 3), "X");
    assert_eq!(text(&t, 4), "bottom");
    assert_eq!(t.scrollback_len(), 0);
    t.feed(b"\x1b[r");
    assert_eq!(t.scroll_bottom(), 4);
}

#[test]
fn origin_mode_is_relative_to_scroll_region() {
    let mut t = Terminal::new(10, 5);
    t.feed(b"\x1b[2;4r\x1b[?6h");
    assert_eq!(t.cursor(), (1, 0));
    t.feed(b"\x1b[2;3HX");
    assert_eq!(t.cursor(), (2, 3));
    assert_eq!(t.cell(2, 2).ch, 'X');
    t.feed(b"\x1b[?6l");
    assert_eq!(t.cursor(), (0, 0));
}

#[test]
fn reverse_index_scrolls_down_at_top_margin() {
    let mut t = Terminal::new(8, 4);
    t.feed(b"a\r\nb\r\nc\r\nd\x1b[1;1H\x1bM");
    assert_eq!(text(&t, 0), "");
    assert_eq!(text(&t, 1), "a");
    assert_eq!(text(&t, 2), "b");
    assert_eq!(text(&t, 3), "c");
    assert_eq!(t.scrollback_len(), 0);
}

#[test]
fn alt_screen_round_trip() {
    let mut t = Terminal::new(10, 3);
    t.feed(b"main\r\nprompt$ ");
    let before = t.cursor();
    t.feed(b"\x1b[?1049h");
    assert!(t.alt_screen());
    assert_eq!(text(&t, 0), "");
    t.feed(b"alt content\r\nmore");
    assert_eq!(text(&t, 0), "alt conten");
    t.feed(b"\x1b[?1049l");
    assert!(!t.alt_screen());
    assert_eq!(text(&t, 0), "main");
    assert_eq!(text(&t, 1), "prompt$");
    assert_eq!(t.cursor(), before);
    assert_eq!(t.scrollback_len(), 0);
}

#[test]
fn alt_screen_scroll_does_not_touch_scrollback() {
    let mut t = Terminal::new(5, 2);
    t.feed(b"a\r\nb");
    t.feed(b"\x1b[?1049h");
    t.feed(b"1\r\n2\r\n3\r\n4");
    assert_eq!(t.scrollback_len(), 0);
    t.feed(b"\x1b[?1049l");
    assert_eq!(text(&t, 0), "a");
    assert_eq!(text(&t, 1), "b");
}

#[test]
fn wide_chars_and_combining_marks() {
    let mut t = Terminal::new(6, 2);
    t.feed("a\u{4e2d}b".as_bytes());
    assert_eq!(t.cell(0, 0).ch, 'a');
    assert_eq!(t.cell(0, 1).ch, '中');
    assert_eq!(t.cell(0, 1).width, 2);
    assert!(t.cell(0, 2).is_continuation());
    assert_eq!(t.cell(0, 3).ch, 'b');
    assert_eq!(t.cursor(), (0, 4));

    t.feed("e\u{0301}".as_bytes());
    let e = t.cell(0, 4);
    assert_eq!(e.ch, 'e');
    assert_eq!(e.combining_len, 1);
    assert_eq!(e.combining[0], '\u{0301}');

    t.feed("123456".as_bytes());
    // Wide char that would start in the last column wraps to the next line.
    let mut t = Terminal::new(4, 2);
    t.feed("abc中".as_bytes());
    assert_eq!(t.cell(0, 0).ch, 'a');
    assert_eq!(t.cell(0, 2).ch, 'c');
    assert_eq!(t.cell(1, 0).ch, '中');
    assert!(t.cell(1, 1).is_continuation());
    assert_eq!(t.cursor(), (1, 2));
}

#[test]
fn resize_pushes_to_scrollback_and_restores() {
    let mut t = Terminal::new(6, 4);
    t.feed(b"l1\r\nl2\r\nl3\r\nl4");
    t.resize(6, 2);
    assert_eq!(t.rows(), 2);
    assert_eq!(t.scrollback_len(), 2);
    assert_eq!(t.global_line_text(0).unwrap(), "l1");
    assert_eq!(text(&t, 0), "l3");
    assert_eq!(text(&t, 1), "l4");
    assert_eq!(t.cursor(), (1, 2));
    t.resize(6, 4);
    assert_eq!(t.scrollback_len(), 0);
    assert_eq!(text(&t, 0), "l1");
    assert_eq!(text(&t, 3), "l4");
    assert_eq!(t.cursor(), (3, 2));
}

#[test]
fn resize_columns_truncates_and_pads() {
    let mut t = Terminal::new(10, 3);
    t.feed(b"0123456789");
    assert_eq!(t.cursor(), (0, 9));
    t.resize(5, 3);
    assert_eq!(text(&t, 0), "01234");
    assert_eq!(t.cursor(), (0, 4));
    assert_eq!(t.screen_row(0).len(), 5);
    t.resize(8, 3);
    assert_eq!(t.screen_row(0).len(), 8);
}

#[test]
fn title_and_xtversion() {
    let mut t = Terminal::new(10, 2);
    t.feed(b"\x1b]2;user@host: ~\x07");
    assert_eq!(t.title, "user@host: ~");
    t.feed(b"\x1b]0;new title\x1b\\");
    assert_eq!(t.title, "new title");
    t.feed(b"\x1b[>q");
    let resp = t.take_responses();
    let s = String::from_utf8(resp).unwrap();
    assert!(s.starts_with("\x1bP>|Infinitty("), "response was {s:?}");
}

#[test]
fn device_attributes_and_cursor_reports() {
    let mut t = Terminal::new(20, 5);
    t.feed(b"\x1b[c");
    assert_eq!(t.take_responses(), b"\x1b[?62;22c");
    t.feed(b"\x1b[2;5H\x1b[6n");
    assert_eq!(t.take_responses(), b"\x1b[2;5R");
    t.feed(b"\x1b[?6n");
    assert_eq!(t.take_responses(), b"\x1b[?2;5R");
    t.feed(b"\x1b[5n");
    assert_eq!(t.take_responses(), b"\x1b[0n");
}

#[test]
fn osc_color_queries() {
    let mut t = Terminal::new(10, 2);
    t.feed(b"\x1b]11;?\x07");
    let s = String::from_utf8(t.take_responses()).unwrap();
    assert_eq!(s, "\x1b]11;rgb:1e1e/2121/2525\x1b\\");
    t.feed(b"\x1b]4;1;?\x07");
    let s = String::from_utf8(t.take_responses()).unwrap();
    assert!(s.contains("rgb:c0c0/0000/0000"), "{s:?}");
}

#[test]
fn dec_special_graphics_line_drawing() {
    let mut t = Terminal::new(10, 2);
    t.feed(b"\x1b(0lqk\x1b(B x");
    assert_eq!(t.cell(0, 0).ch, '┌');
    assert_eq!(t.cell(0, 1).ch, '─');
    assert_eq!(t.cell(0, 2).ch, '┐');
    assert_eq!(t.cell(0, 4).ch, 'x');
    t.feed(b"\x0e\x0f");
    assert_eq!(t.cell(0, 4).ch, 'x');
}

#[test]
fn saved_cursor_and_tabs() {
    let mut t = Terminal::new(20, 3);
    t.feed(b"\x1b[1;31mAB\x1b7\x1b[2;10H\x1b[32mCD\x1b8X");
    assert_eq!(t.cursor(), (0, 3));
    assert_eq!(t.cell(0, 2).ch, 'X');
    assert_eq!(t.cell(0, 2).attrs.fg, Color::Indexed(1));
    let mut t = Terminal::new(20, 2);
    t.feed(b"\tA\tB");
    assert_eq!(t.cell(0, 8).ch, 'A');
    assert_eq!(t.cell(0, 16).ch, 'B');
    t.feed(b"\x1b[1;12H\x1b[Z");
    assert_eq!(t.cursor(), (0, 8));
}

#[test]
fn modes_for_input_and_mouse() {
    let mut t = Terminal::new(10, 2);
    assert_eq!(t.mouse_mode(), MouseMode::None);
    t.feed(b"\x1b[?1h\x1b[?2004h\x1b[?1000h\x1b[?1002h\x1b[?1006h\x1b[?1004h");
    assert!(t.app_cursor_keys);
    assert!(t.bracketed_paste);
    assert!(t.mouse_sgr);
    assert!(t.focus_events);
    assert_eq!(t.mouse_mode(), MouseMode::Drag);
    t.feed(b"\x1b[?1002l");
    assert_eq!(t.mouse_mode(), MouseMode::Click);
    t.feed(b"\x1b[?1000l");
    assert_eq!(t.mouse_mode(), MouseMode::None);
}

#[test]
fn cursor_style_and_visibility_and_title_stack() {
    let mut t = Terminal::new(10, 2);
    t.feed(b"\x1b[3 q\x1b[?25l\x1b]2;one\x07\x1b[22t\x1b]2;two\x07\x1b[23t");
    assert_eq!(t.cursor_style, CursorStyle::Underline);
    assert!(!t.cursor_visible);
    assert_eq!(t.title, "one");
    t.feed(b"\x1b[6 q");
    assert_eq!(t.cursor_style, CursorStyle::Bar);
}

#[test]
fn osc52_clipboard_write() {
    let mut t = Terminal::new(10, 2);
    t.feed(b"\x1b]52;c;aGVsbG8gd29ybGQ=\x07");
    assert_eq!(t.take_clipboard().as_deref(), Some("hello world"));
    assert_eq!(t.take_clipboard(), None);
}

#[test]
fn bell_and_scrollback_limit() {
    let mut t = Terminal::new(5, 2);
    t.feed(b"\x07\x07");
    assert_eq!(t.bell_count, 2);
    t.set_scrollback_limit(3);
    for i in 0..10 {
        t.feed(format!("{i}\r\n").as_bytes());
    }
    assert_eq!(t.scrollback_len(), 3);
}

#[test]
fn alignment_pattern_and_hard_reset() {
    let mut t = Terminal::new(4, 2);
    t.feed(b"\x1b#8");
    assert_eq!(text(&t, 0), "EEEE");
    assert_eq!(text(&t, 1), "EEEE");
    t.feed(b"\x1b[31m\x1b[?1049h\x1bc");
    assert_eq!(text(&t, 0), "");
    assert!(!t.alt_screen());
    assert_eq!(t.pen, Attrs::default());
}

#[test]
fn repeat_last_and_erase_chars() {
    let mut t = Terminal::new(10, 2);
    t.feed(b"x\x1b[3b\x1b[2D\x1b[2X");
    assert_eq!(text(&t, 0), "xx");
    assert_eq!(t.cursor(), (0, 2));
}

#[test]
fn line_feed_new_line_mode() {
    let mut t = Terminal::new(10, 3);
    t.feed(b"ab\x1b[20h\ncd");
    assert_eq!(text(&t, 0), "ab");
    assert_eq!(text(&t, 1), "cd");
}

#[test]
fn soft_reset_clears_modes_but_keeps_screen() {
    let mut t = Terminal::new(10, 3);
    t.feed(b"\x1b[31;1mhi\x1b[?1h\x1b[?6h\x1b[2;3r\x1b[!p");
    assert_eq!(t.pen, Attrs::default());
    assert!(!t.app_cursor_keys);
    assert!(!t.origin_mode);
    assert_eq!(t.scroll_top(), 0);
    assert_eq!(t.scroll_bottom(), 2);
    assert_eq!(text(&t, 0), "hi");
}

#[test]
fn view_offset_shows_scrollback() {
    let mut t = Terminal::new(8, 3);
    t.feed(b"a\r\nb\r\nc\r\nd\r\ne");
    // screen shows c d e; scrollback has a b
    let v = t.rows_for_view(0);
    assert_eq!(v[0].0[0].ch, 'c');
    let v = t.rows_for_view(2);
    assert_eq!(v[0].0[0].ch, 'a');
    assert_eq!(v[1].0[0].ch, 'b');
    assert_eq!(v[2].0[0].ch, 'c');
}

#[test]
fn blink_flag_and_overline_ignored_safely() {
    let mut t = Terminal::new(10, 2);
    t.feed(b"\x1b[5;9;53mA\x1b[25;29mB");
    assert!(t.cell(0, 0).attrs.has(Attrs::BLINK));
    assert!(t.cell(0, 0).attrs.has(Attrs::STRIKE));
    assert!(!t.cell(0, 1).attrs.has(Attrs::BLINK));
}
