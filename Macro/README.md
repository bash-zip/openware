# OpenWare Macro

**OpenWare Macro** is a lightweight mouse and keyboard macro recorder for Linux,
inspired by TinyTask. Record what you do and replay it automatically — no
scripting required.

Part of [OpenWare](https://github.com/bash-zip/openware). MIT licensed.

> Screenshots: *to be added — see `screenshots/` (compact toolbar with Open, Save, Rec, Play and Actions buttons plus a status line).*

## Features

- Start and stop recording with one click or a global hotkey.
- Records mouse movement (throttled to ~60 Hz), mouse button press/release
  (including wheel), and key press/release.
- Records the exact timing (delays) between actions.
- Replays macros with **pause/resume**, configurable **loop count** or
  **continuous playback**.
- **Playback speed** scaling from 0.1x to 100x.
- Save/load macros as human-readable `.owmacro` JSON files.
- Action list editor: view the recorded timeline, edit action times, remove
  actions, clear all.
- Global hotkeys (default: **F8** record, **F9** play) — configurable.
- Always-on-top mini toolbar; system-theme aware.

## Platform support

| Environment | Recording | Playback | Global hotkeys |
|---|---|---|---|
| X11 (any desktop) | Yes | Yes | Yes |
| Wayland (KDE/GNOME/…) | No | XWayland apps only | No |

**Why?** Wayland's security model forbids applications from capturing global
input or synthesising input into other native Wayland clients — there is no
general API for this, and OpenWare Macro will not bypass desktop security.
The app detects Wayland sessions, explains the limitation on first run, and
still works for X11/XWayland applications where an X server is available.
This is an honest limitation of the platform, not a missing feature we can
simply add. (A future release may add optional support via the
`xdg-desktop-portal` RemoteDesktop API on compositors that implement it.)

**Privacy:** recordings are stored only in the file you choose, never leave
your machine, and no telemetry exists anywhere in the code. Recordings can
contain sensitive text you typed — treat saved macros accordingly.

## Dependencies

Runtime: `qt6-base` (Qt 6 Widgets), `libx11`, `libxtst`
Build: `cmake`, a C++20 compiler, Qt 6 development headers

Arch Linux: `sudo pacman -S base-devel cmake qt6-base libx11 libxtst`
Ubuntu/Debian: `sudo apt install build-essential cmake qt6-base-dev libx11-dev libxtst-dev`
Fedora: `sudo dnf install gcc-c++ cmake qt6-qtbase-devel libX11-devel libXtst-devel`

## Build

```bash
cmake -S Macro -B Macro/build -DCMAKE_BUILD_TYPE=Release
cmake --build Macro/build -j"$(nproc)"
ctest --test-dir Macro/build --output-on-failure   # unit tests
```

The binary is `Macro/build/src/OpenWareMacro`.

## Installation

### Arch Linux (PKGBUILD)

```bash
cd Macro/packaging
makepkg -si
```

### Any distribution (from source)

```bash
cmake --install Macro/build --prefix /usr/local
```

### Flatpak

```bash
flatpak-builder --user --install --force-clean build packaging/flatpak/com.openware.Macro.json
```

### AppImage

```bash
./packaging/build-appimage.sh   # requires linuxdeployqt
```

### Debian (untested — metadata provided, not built on a Debian host)

Use `Macro/packaging/debian/` as the `debian/` directory of a source tree.

## Usage

- **Record:** click *Rec* or press the recording hotkey (F8). Perform your
  actions, then press the hotkey again to stop.
- **Play:** click *Play* or press the playback hotkey (F9). Pause/resume and
  stop are also available from the same hotkey/button.
- **Options menu:** playback speed, loop count / continuous playback, hotkeys,
  always-on-top, captions.
- **Actions:** open the editor to inspect the timeline, edit delays or delete
  actions.
- **Save/Open:** macros are `.owmacro` JSON files; default folder is
  `~/.local/share/OpenWare/Macro`.

## Known limitations

- Recording and global hotkeys require X11/XWayland (see above).
- Speed scaling rescales delays; applications that sample cursor position at
  high rates may behave differently at extreme speeds.
- Clicks are replayed at their recorded screen coordinates — dialogs that
  change layout between recording and playback can receive clicks in the
  wrong place (same behaviour as TinyTask).

## Troubleshooting

- **"Cannot open X display"** — you are on a Wayland session without an X
  server running, or `DISPLAY` is unset. Log into an X11 session or start
  XWayland-enabled apps.
- **Hotkeys don't fire** — another application may hold the grab, or you are
  on Wayland (not supported). Try different keys.
- **Recording stops accidentally** — pressing F8 again stops the recording;
  the hotkey press itself is not recorded.

## Contributing

See the top-level [CONTRIBUTING.md](../CONTRIBUTING.md). Unit tests live in
`tests/` and run with `ctest`. Bug reports: open a GitHub issue with your
desktop environment and X11/Wayland session type.

## Licence

MIT — see [LICENSE](LICENSE). Third-party runtime dependencies: Qt 6
(LGPL-3.0-only / GPL), libX11, libXtst (MIT-class X11 licences).
