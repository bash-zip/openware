# Infinitty

**Infinitty** is a GPU-accelerated, tabbed terminal emulator for Linux, written
in Rust. It pairs a wgpu renderer (Vulkan / OpenGL ES) with cosmic-text shaping
through [glyphon](https://github.com/grovesNL/glyphon), a VT screen model built
on the [vte](https://github.com/alacritty/vte) parser, and a real PTY shell.

Part of [OpenWare](https://github.com/bash-zip/openware). MIT licensed.

![Infinitty — GPU-accelerated tabbed terminal showing an Arch Linux fastfetch demo](screenshots/mainwindow.png)

## Features

- **GPU-rendered UI:** full terminal gradient and custom tab strip drawn with a
  wgpu instanced SDF pipeline, glyphs shaped and cached by cosmic-text/glyphon.
  The surface uses a non-sRGB format so the 16-colour palette and 24-bit colour
  output keep their exact values.
- **Tabs:** open (`+` or `Ctrl+Shift+T`), close (`×`, middle-click or
  `Ctrl+Shift+W`), switch (`Ctrl+Tab`, `Ctrl+Shift+Tab`, `Ctrl+PageUp/Down`,
  `Alt+1..9`), or cycle by wheeling over the tab strip. Each tab owns its own
  shell and terminal state, and shows a bell dot when a background tab rings.
- **Real shells:** spawns `$SHELL` (or `--shell PATH`) in a PTY sized to the
  window, with `--cwd PATH` for the starting directory. `TERM=xterm-256color`,
  `COLORTERM=truecolor` and `TERM_PROGRAM=Infinitty` are set for child shells.
- **Terminal compatibility:** UTF-8 with wide and combining characters, ANSI
  attributes (bold, dim, italic, underline, blink, reverse, hidden,
  strikethrough), 16/256/truecolor, cursor styles and blinking, alternate
  screen, bracketed paste, focus events, application cursor keys, SGR and
  legacy mouse reporting, IME preedit, OSC 0/2 title updates with push/pop
  (OSC 22/23), OSC 52 clipboard, and common DSR/DA queries.
- **Scrollback:** 8,000 lines; scroll with the mouse wheel, the overlay
  scrollbar, `Shift+PageUp/PageDown`, and jump with `Ctrl+Shift+Home/End`.
  Output stays pinned if you scroll back in a tab.
- **Selection and clipboard:** drag to select, double-click for a word,
  triple-click for a line, then copy with `Ctrl+Shift+C` or `Ctrl+Insert` and
  paste with `Ctrl+Shift+V` or `Shift+Insert` (bracketed paste aware).
- **Window:** custom undecorated title bar with the Infinitty wordmark, drag to
  move, double-click to maximise, edge dragging to resize, minimise / maximise /
  close buttons, HiDPI scaling, font zoom and fullscreen.
- **Finished sessions:** when a shell exits, its exit status is shown in a card
  with a **Restart** button; pressing `Enter` restarts the tab as well.

## Requirements

- **Runtime:** Linux with a Vulkan or OpenGL ES driver (Mesa, Intel, AMD,
  NVIDIA; software adapters such as llvmpipe/lavapipe also work), X11 or
  Wayland, and at least one installed monospace font. No Qt or other toolkit
  runtime is required.
- **Build:** a stable Rust toolchain and Cargo (tested with Rust 1.101).

The only dynamic libraries the binary links directly are glibc, libm and
libgcc; X11, Wayland, Vulkan and GLES are loaded at runtime.

## Build

```bash
cd Infinitty
cargo build --release --locked
```

The binary is `Infinitty/target/release/Infinitty`.

```bash
cargo fmt --all -- --check
cargo clippy --all-targets --locked -- -D warnings
cargo test --locked
```

Tests cover the terminal screen model and parser, UI layout/selection/hit
testing, and real PTY shell sessions (47 tests).

## Usage

```text
Infinitty [OPTIONS]

  -s, --shell <PATH>        Shell to run (default: $SHELL)
      --cwd <PATH>          Working directory for new shells
      --font-size <PX>      Initial font size in logical pixels (default: 15)
      --screenshot <PATH>   Render the demo scene to a PNG and exit
      --size <WxH>          Screenshot size in pixels (default: 1920x1200)
      --scale <FACTOR>      Screenshot scale factor (default: 1.5)
  -h, --help                Print help
  -V, --version             Print version
```

`--screenshot` is headless: it builds the same GPU renderer and scene as the
interactive app, writes a PNG (default demo font size 11 logical px, matching
the reference's ~22 px row pitch at scale 1.5) and exits without opening a
window.

### Keyboard shortcuts

| Shortcut | Action |
|---|---|
| `Ctrl+Shift+T` | New tab |
| `Ctrl+Shift+W` | Close tab |
| `Ctrl+Shift+Q` | Close window |
| `Ctrl+Tab` / `Ctrl+Shift+Tab` | Next / previous tab |
| `Ctrl+PageDown` / `Ctrl+PageUp` | Next / previous tab |
| `Alt+1..9` | Select tab by index |
| `Ctrl+Shift+C` / `Ctrl+Insert` | Copy selection |
| `Ctrl+Shift+V` / `Shift+Insert` | Paste clipboard |
| `Shift+PageUp` / `Shift+PageDown` | Scroll back / forward |
| `Ctrl+Shift+Home` / `Ctrl+Shift+End` | Jump to top / bottom |
| `Ctrl+Plus` / `Ctrl+Minus` / `Ctrl+0` | Zoom font in / out / reset |
| `F11` | Toggle fullscreen |

Hold `Shift` while clicking or dragging in the grid to override a program's
mouse reporting and make a local selection instead.

## Installation

### Arch Linux (PKGBUILD)

```bash
cd Infinitty/packaging
makepkg -si
```

### Any distribution (AppImage)

```bash
cd Infinitty/packaging
./build-appimage.sh /path/to/appimagetool
# -> Infinitty/packaging/Infinitty-x86_64.AppImage
```

The AppImage bundles the binary; it uses the host's Vulkan/GLES driver and
X11/Wayland stack.

### From source

```bash
cargo install --path Infinitty --locked
```

## Wayland and X11

Infinitty is built on winit 0.30 and runs on both Wayland and X11 (including
XWayland). Rendering uses wgpu's Vulkan backend where available and falls back
to OpenGL ES. Clipboard integration uses arboard with the Wayland data-control
protocol on Wayland and X11 selections on X11. Window moving, resizing and
controls use client-side decorations on both backends.

## Known limitations

- Linux only; there are no Windows or macOS builds.
- One window per process; no split panes, tab reordering, or session restore.
- No scrollback search, clickable hyperlinks or font ligatures.
- Scrollback is fixed at 8,000 lines and is not configurable from the CLI.
- Requires a working GPU or software Vulkan/GLES driver; if neither is
  available, startup fails with an error message.

## Contributing

See the top-level [CONTRIBUTING.md](../CONTRIBUTING.md). Formatting, Clippy
(`-D warnings`) and the full test suite are expected to pass before a change
is merged.

## Licence

MIT — see [LICENSE](LICENSE). Third-party crates: winit (Apache-2.0),
wgpu (MIT/Apache-2.0), glyphon and cosmic-text (MIT/Apache-2.0/Zlib),
vte (Apache-2.0/MIT), portable-pty (MIT), unicode-width (MIT/Apache-2.0),
arboard (MIT/Apache-2.0), bytemuck (Zlib/Apache-2.0/MIT), png (MIT/Apache-2.0)
and pollster (Apache-2.0/MIT).
