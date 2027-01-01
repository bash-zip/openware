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
- **Customization:** six colour themes (Arch, Catppuccin, Nord, Gruvbox,
  Solarized, Dracula), four glass effects (frosted, clear, smoked, solid) and
  eleven app icons (the classic `>_` mark plus ten bundled icons) that also
  become the window icon. Pick them live from the customization panel
  (`Ctrl+,` or click the wordmark), or start with `--theme`, `--glass` and
  `--icon`.
- **Finished sessions:** when a shell exits (for example after typing `exit`),
  its tab closes; when it was the last tab the window closes too. Pass
  `--hold` to keep the tab open with an exit card and a **Restart** button;
  pressing `Enter` restarts the tab as well.
- **Terminal integration:** a standard desktop entry with the
  `TerminalEmulator` category and `xdg-terminal-exec` argument keys, plus a
  Linux terminal command line (`-e` / `--`, `--title`, `--working-directory`,
  `--app-id`, `--hold`) so Infinitty works as a menu launcher, as `Infinitty`
  in a shell, and as the system's default terminal.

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
testing, themes/glass/icons, CLI parsing, and real PTY shell and command
sessions (63 tests).

## Usage

```text
Infinitty [OPTIONS]
Infinitty [OPTIONS] -e COMMAND [ARG...]
Infinitty [OPTIONS] -- COMMAND [ARG...]

  -s, --shell <PATH>              Shell to run (default: $SHELL)
  -d, --directory <PATH>          Working directory for new sessions
      --working-directory <PATH>  Alias for --directory (xdg-terminal-exec)
      --cwd <PATH>                Alias for --directory
  -t, --title <TITLE>             Initial tab and window title
      --app-id <ID>               Wayland app-id / X11 WM_CLASS
                                  (default: com.openware.Infinitty)
      --hold                      Keep the window open after a command exits
  -e COMMAND [ARG...]             Run COMMAND instead of the shell (must be last)
  -- COMMAND [ARG...]             Same as -e (xterm-style)
      --font-size <PX>            Initial font size in logical pixels (default: 15)
      --theme <NAME>              Colour theme: arch, catppuccin, nord, gruvbox,
                                  solarized, dracula (default: arch)
      --glass <MODE>              Glass effect: frosted, clear, smoked, solid
                                  (default: frosted)
      --icon <NAME>               Window icon: classic, night-sky, pen-paper,
                                  sakura, cyan, yellow, violet, crimson,
                                  amethyst, emerald, orchid (default: classic)
      --screenshot <PATH>         Render the demo scene to a PNG and exit
      --size <WxH>                Screenshot size in pixels (default: 1920x1200)
      --scale <FACTOR>            Screenshot scale factor (default: 1.5)
  -h, --help                      Print help
  -V, --version                   Print version
```

A new window starts your login shell. With `-e` or `--`, the initial tab runs
the given command directly in the PTY with its arguments preserved verbatim
and without an interactive shell or login flag. In command mode the window
closes when the command exits and Infinitty returns the command's exit status
(launch failures exit with status 127); `--hold` keeps the tab and window open
with the exit card instead, and pressing `Enter` restarts the same command.
Tabs opened with `Ctrl+Shift+T` always start the normal shell. `--title`,
`--working-directory` and `--app-id` set the initial title, starting directory
and window identity.

`--screenshot` is headless: it builds the same GPU renderer and scene as the
interactive app, writes a PNG (default demo font size 11 logical px, matching
the reference's ~22 px row pitch at scale 1.5) and exits without opening a
window.

### Customization

Click the wordmark (or the icon at the left of the tab strip) or press
`Ctrl+,` to open the customization panel. Choose a **Theme**, a **Glass**
effect and an **Icon**; changes apply immediately to every tab. Theme and
icon also drive the 16-colour palette reported to programs (OSC 4/10-12) and
the window icon. `Esc`, the panel's close button or a click outside closes the
panel. The same choices are available at launch via `--theme`, `--glass` and
`--icon` (case-insensitive slugs or display names).

The window is created as a transparent surface, so **Frosted**, **Clear** and
**Smoked** let the desktop show through, and the frost effect requests
compositor blur on KWin Wayland (`with_blur`). On X11, or on compositors
without a blur protocol, the translucent palette still applies but there is no
background blur; **Solid** is always fully opaque. If the GPU surface does not
offer a premultiplied alpha mode the app falls back to the solid backdrop.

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
| `Ctrl+,` | Open / close customization panel |
| `F11` | Toggle fullscreen |

Hold `Shift` while clicking or dragging in the grid to override a program's
mouse reporting and make a local selection instead.

## Installation

### One-line installer (AppImage, no root)

The OpenWare installer downloads the latest `Infinitty-x86_64.AppImage` into
`~/.local/bin/Infinitty`, installs its icon, and writes the
`com.openware.Infinitty.desktop` menu entry:

```bash
curl -fsSL https://raw.githubusercontent.com/bash-zip/openware/main/install.sh | bash -s -- Infinitty
```

To also make Infinitty the preferred default terminal for `xdg-terminal-exec`
(writes `~/.config/xdg-terminals.list`):

```bash
curl -fsSL https://raw.githubusercontent.com/bash-zip/openware/main/install.sh | bash -s -- --set-default-terminal
```

Most desktop environments also let you pick Infinitty directly under
**Settings → Default Applications**. Make sure `~/.local/bin` is on your
`PATH` to launch it as `Infinitty` from a shell.

### Arch Linux (PKGBUILD)

```bash
cd Infinitty/packaging
makepkg -si
```

### Any distribution (AppImage)

Download `Infinitty-x86_64.AppImage` from the
[Releases page](https://github.com/bash-zip/openware/releases) and run it, or
build one locally:

```bash
cd Infinitty/packaging
./build-appimage.sh /path/to/appimagetool
# -> Infinitty/packaging/Infinitty-x86_64.AppImage
```

The AppImage bundles the binary; it uses the host's Vulkan/GLES driver and
X11/Wayland stack. It needs FUSE 2 to run (`fuse2` on Arch,
`libfuse2`/`libfuse2t64` on Debian/Ubuntu). If FUSE is unavailable, launch the
AppImage with `APPIMAGE_EXTRACT_AND_RUN=1`.

### Debian and Flathub metadata

`packaging/debian/` contains the `debhelper` metadata for `openware-infinitty`,
and `packaging/flatpak/com.openware.Infinitty.json` plus the generated
`cargo-sources.json` provide an offline-buildable Flatpak manifest. Install
the `org.freedesktop.Sdk.Extension.rust-stable` extension matching the runtime
branch before building the Flatpak.

### From source

```bash
cargo install --path Infinitty --locked
```

## Terminal integration

The installed desktop entry (`resources/com.openware.Infinitty.desktop`)
advertises the `System;TerminalEmulator;` categories and the
`xdg-terminal-exec` keys `X-TerminalArgExec=-e`, `X-TerminalArgDir=`,
`X-TerminalArgTitle=`, `X-TerminalArgHold=` and `X-TerminalArgAppId=`. On
Wayland the window sets `app_id` to `com.openware.Infinitty`; on X11 its
`WM_CLASS` is `Infinitty` / `com.openware.Infinitty`, matching
`StartupWMClass`. Command launchers and default-terminal selectors that follow
the desktop-entry and xdg-terminal-exec conventions therefore discover
Infinitty like any other terminal. You can also wire it into scripts:

```bash
Infinitty --title "Build" --working-directory=/path/to/project -e make -j4
Infinitty --hold -- bash -c 'echo done; read -r'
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
