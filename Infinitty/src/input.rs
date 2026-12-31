// Infinitty - keyboard and mouse encoding for terminal input.
// SPDX-License-Identifier: MIT

use winit::keyboard::{Key, ModifiersState, NamedKey};

fn modifier_param(mods: ModifiersState) -> u8 {
    1 + (if mods.shift_key() { 1 } else { 0 })
        + (if mods.alt_key() { 2 } else { 0 })
        + (if mods.control_key() { 4 } else { 0 })
}

fn cursor_final(final_byte: char, app_cursor: bool, mods: ModifiersState) -> Vec<u8> {
    let modified = mods.shift_key() || mods.alt_key() || mods.control_key();
    if modified {
        format!("\x1b[1;{}{}", modifier_param(mods), final_byte).into_bytes()
    } else if app_cursor {
        format!("\x1bO{final_byte}").into_bytes()
    } else {
        format!("\x1b[{final_byte}").into_bytes()
    }
}

fn tilde_key(number: u8, mods: ModifiersState) -> Vec<u8> {
    let modified = mods.shift_key() || mods.alt_key() || mods.control_key();
    if modified {
        format!("\x1b[{};{}~", number, modifier_param(mods)).into_bytes()
    } else {
        format!("\x1b[{number}~").into_bytes()
    }
}

fn function_key(final_byte: char, mods: ModifiersState) -> Vec<u8> {
    let modified = mods.shift_key() || mods.alt_key() || mods.control_key();
    if modified {
        format!("\x1b[1;{}{}", modifier_param(mods), final_byte).into_bytes()
    } else {
        format!("\x1bO{final_byte}").into_bytes()
    }
}

fn control_byte(c: char) -> Option<u8> {
    let lower = c.to_ascii_lowercase();
    let byte = match lower {
        'a'..='z' => (lower as u8) & 0x1f,
        '@' | ' ' | '2' => 0x00,
        '[' | '3' => 0x1b,
        '\\' | '4' => 0x1c,
        ']' | '5' => 0x1d,
        '^' | '6' => 0x1e,
        '_' | '7' | '/' | '-' => 0x1f,
        '?' | '8' => 0x7f,
        _ => return None,
    };
    Some(byte)
}

/// Encode a key press into the bytes a terminal application expects.
///
/// `logical` is winit's logical key, `text` the text produced by the key
/// (if any), `app_cursor` the DECCKM state and `new_line` the LNM state.
pub fn encode_key(
    logical: &Key,
    mods: ModifiersState,
    text: Option<&str>,
    app_cursor: bool,
    new_line: bool,
) -> Option<Vec<u8>> {
    let ctrl = mods.control_key();
    let alt = mods.alt_key();
    let shift = mods.shift_key();

    if let Key::Named(named) = logical {
        let encoded: Option<Vec<u8>> = match named {
            NamedKey::Enter => {
                let mut v = if new_line {
                    b"\r\n".to_vec()
                } else {
                    b"\r".to_vec()
                };
                if alt {
                    v.insert(0, 0x1b);
                }
                Some(v)
            }
            NamedKey::Tab => {
                if shift {
                    Some(b"\x1b[Z".to_vec())
                } else {
                    let mut v = b"\t".to_vec();
                    if alt {
                        v.insert(0, 0x1b);
                    }
                    Some(v)
                }
            }
            NamedKey::Backspace => {
                let mut v = if ctrl { vec![0x08] } else { vec![0x7f] };
                if alt {
                    v.insert(0, 0x1b);
                }
                Some(v)
            }
            NamedKey::Escape => Some(if alt { vec![0x1b, 0x1b] } else { vec![0x1b] }),
            NamedKey::Space => {
                if ctrl {
                    Some(vec![0x00])
                } else if alt {
                    Some(b"\x1b ".to_vec())
                } else {
                    Some(b" ".to_vec())
                }
            }
            NamedKey::ArrowUp => Some(cursor_final('A', app_cursor, mods)),
            NamedKey::ArrowDown => Some(cursor_final('B', app_cursor, mods)),
            NamedKey::ArrowRight => Some(cursor_final('C', app_cursor, mods)),
            NamedKey::ArrowLeft => Some(cursor_final('D', app_cursor, mods)),
            NamedKey::Home => Some(cursor_final('H', app_cursor, mods)),
            NamedKey::End => Some(cursor_final('F', app_cursor, mods)),
            NamedKey::Insert => Some(tilde_key(2, mods)),
            NamedKey::Delete => Some(tilde_key(3, mods)),
            NamedKey::PageUp => Some(tilde_key(5, mods)),
            NamedKey::PageDown => Some(tilde_key(6, mods)),
            NamedKey::F1 => Some(function_key('P', mods)),
            NamedKey::F2 => Some(function_key('Q', mods)),
            NamedKey::F3 => Some(function_key('R', mods)),
            NamedKey::F4 => Some(function_key('S', mods)),
            NamedKey::F5 => Some(tilde_key(15, mods)),
            NamedKey::F6 => Some(tilde_key(17, mods)),
            NamedKey::F7 => Some(tilde_key(18, mods)),
            NamedKey::F8 => Some(tilde_key(19, mods)),
            NamedKey::F9 => Some(tilde_key(20, mods)),
            NamedKey::F10 => Some(tilde_key(21, mods)),
            NamedKey::F11 => Some(tilde_key(23, mods)),
            NamedKey::F12 => Some(tilde_key(24, mods)),
            _ => None,
        };
        if encoded.is_some() {
            return encoded;
        }
    }

    if let Key::Character(chars) = logical {
        if ctrl {
            if let Some(c) = chars.chars().next() {
                if let Some(byte) = control_byte(c) {
                    if alt {
                        return Some(vec![0x1b, byte]);
                    }
                    return Some(vec![byte]);
                }
            }
            return None;
        }
        if alt {
            let body = text.filter(|t| !t.is_empty()).unwrap_or(chars.as_str());
            let mut out = Vec::with_capacity(body.len() + 1);
            out.push(0x1b);
            out.extend_from_slice(body.as_bytes());
            return Some(out);
        }
        if let Some(t) = text {
            if !t.is_empty() {
                return Some(t.as_bytes().to_vec());
            }
        }
        if !chars.is_empty() {
            return Some(chars.as_bytes().to_vec());
        }
        return None;
    }

    // Fallback for dead keys / IME commits delivered as text.
    if !ctrl && !alt {
        if let Some(t) = text {
            if !t.is_empty() {
                return Some(t.as_bytes().to_vec());
            }
        }
    }
    None
}

/// Prepare pasted text for a terminal: normalise newlines to CR and wrap in
/// bracketed-paste markers when the application requested them.
pub fn encode_paste(text: &str, bracketed: bool) -> Vec<u8> {
    let normalized = text.replace("\r\n", "\r").replace('\n', "\r");
    // A pasted string must not be able to terminate bracketed paste early.
    let safe = if bracketed {
        normalized.replace("\x1b[201~", "")
    } else {
        normalized
    };
    if bracketed {
        let mut out = Vec::with_capacity(safe.len() + 12);
        out.extend_from_slice(b"\x1b[200~");
        out.extend_from_slice(safe.as_bytes());
        out.extend_from_slice(b"\x1b[201~");
        out
    } else {
        safe.into_bytes()
    }
}

/// Terminal button codes used for mouse reporting.
pub const MOUSE_LEFT: u16 = 0;
pub const MOUSE_MIDDLE: u16 = 1;
pub const MOUSE_RIGHT: u16 = 2;
pub const MOUSE_RELEASE: u16 = 3;
pub const MOUSE_WHEEL_UP: u16 = 64;
pub const MOUSE_WHEEL_DOWN: u16 = 65;
pub const MOUSE_DRAG: u16 = 32;

/// Encode a mouse event in SGR (1006) or legacy X10 form.
pub fn mouse_report(
    button: u16,
    col: usize,
    row: usize,
    mods: ModifiersState,
    sgr: bool,
) -> Vec<u8> {
    let mut code = button;
    if mods.shift_key() {
        code |= 4;
    }
    if mods.alt_key() {
        code |= 8;
    }
    if mods.control_key() {
        code |= 16;
    }
    let release = button == MOUSE_RELEASE;
    let col1 = col + 1;
    let row1 = row + 1;
    if sgr {
        let final_byte = if release { 'm' } else { 'M' };
        format!("\x1b[<{code};{col1};{row1}{final_byte}").into_bytes()
    } else {
        let cb = if release { 3 } else { code & 0x7f };
        let cx = (col1 + 32).min(255) as u8;
        let cy = (row1 + 32).min(255) as u8;
        vec![0x1b, b'[', b'M', 32 + cb as u8, cx, cy]
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn key_for(c: char) -> Key {
        Key::Character(c.to_string().into())
    }

    #[test]
    fn plain_characters() {
        let mods = ModifiersState::empty();
        assert_eq!(
            encode_key(&key_for('a'), mods, Some("a"), false, false),
            Some(b"a".to_vec())
        );
        // Shift already applied in text/logical key.
        assert_eq!(
            encode_key(
                &key_for('A'),
                ModifiersState::SHIFT,
                Some("A"),
                false,
                false
            ),
            Some(b"A".to_vec())
        );
        // UTF-8 text passes through.
        assert_eq!(
            encode_key(&key_for('é'), mods, Some("é"), false, false),
            Some("é".as_bytes().to_vec())
        );
    }

    #[test]
    fn control_codes() {
        let mods = ModifiersState::CONTROL;
        assert_eq!(
            encode_key(&key_for('c'), mods, None, false, false),
            Some(vec![0x03])
        );
        assert_eq!(
            encode_key(&key_for('C'), mods, None, false, false),
            Some(vec![0x03])
        );
        assert_eq!(
            encode_key(&key_for('['), mods, None, false, false),
            Some(vec![0x1b])
        );
        assert_eq!(
            encode_key(&key_for('?'), mods, None, false, false),
            Some(vec![0x7f])
        );
        // Ctrl+Alt+C sends ESC followed by ETX (meta prefix).
        let both = ModifiersState::CONTROL | ModifiersState::ALT;
        assert_eq!(
            encode_key(&key_for('c'), both, None, false, false),
            Some(vec![0x1b, 0x03])
        );
    }

    #[test]
    fn alt_prefixes_escape() {
        let mods = ModifiersState::ALT;
        assert_eq!(
            encode_key(&key_for('b'), mods, Some("b"), false, false),
            Some(b"\x1bb".to_vec())
        );
    }

    #[test]
    fn named_keys_and_cursor_modes() {
        let none = ModifiersState::empty();
        assert_eq!(
            encode_key(&Key::Named(NamedKey::Enter), none, None, false, false),
            Some(b"\r".to_vec())
        );
        assert_eq!(
            encode_key(&Key::Named(NamedKey::Backspace), none, None, false, false),
            Some(vec![0x7f])
        );
        assert_eq!(
            encode_key(&Key::Named(NamedKey::ArrowUp), none, None, false, false),
            Some(b"\x1b[A".to_vec())
        );
        assert_eq!(
            encode_key(&Key::Named(NamedKey::ArrowUp), none, None, true, false),
            Some(b"\x1bOA".to_vec())
        );
        assert_eq!(
            encode_key(
                &Key::Named(NamedKey::ArrowRight),
                ModifiersState::CONTROL,
                None,
                false,
                false
            ),
            Some(b"\x1b[1;5C".to_vec())
        );
        assert_eq!(
            encode_key(
                &Key::Named(NamedKey::Tab),
                ModifiersState::SHIFT,
                None,
                false,
                false
            ),
            Some(b"\x1b[Z".to_vec())
        );
        assert_eq!(
            encode_key(&Key::Named(NamedKey::F5), none, None, false, false),
            Some(b"\x1b[15~".to_vec())
        );
        assert_eq!(
            encode_key(&Key::Named(NamedKey::Home), none, None, true, false),
            Some(b"\x1bOH".to_vec())
        );
        assert_eq!(
            encode_key(&Key::Named(NamedKey::Delete), none, None, false, false),
            Some(b"\x1b[3~".to_vec())
        );
    }

    #[test]
    fn paste_normalises_newlines_and_brackets() {
        assert_eq!(encode_paste("a\nb\r\nc", false), b"a\rb\rc".to_vec());
        assert_eq!(encode_paste("hi", true), b"\x1b[200~hi\x1b[201~".to_vec());
        let evil = encode_paste("x\x1b[201~y", true);
        assert_eq!(evil, b"\x1b[200~xy\x1b[201~".to_vec());
    }

    #[test]
    fn mouse_sgr_and_legacy() {
        let none = ModifiersState::empty();
        assert_eq!(
            mouse_report(MOUSE_LEFT, 0, 0, none, true),
            b"\x1b[<0;1;1M".to_vec()
        );
        assert_eq!(
            mouse_report(MOUSE_RELEASE, 4, 2, none, true),
            b"\x1b[<3;5;3m".to_vec()
        );
        assert_eq!(
            mouse_report(MOUSE_LEFT, 0, 0, none, false),
            vec![0x1b, b'[', b'M', 32, 33, 33]
        );
        assert_eq!(
            mouse_report(MOUSE_WHEEL_UP, 3, 1, none, true),
            b"\x1b[<64;4;2M".to_vec()
        );
    }
}
