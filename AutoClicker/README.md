# OpenWare AutoClicker

**OpenWare AutoClicker** clicks the mouse for you: pick an interval, a button,
single or double click, and where to click — then start it with a click or a
global hotkey.

Part of [OpenWare](https://github.com/bash-zip/openware). MIT licensed.

![OpenWare AutoClicker screenshot placeholder: compact settings form with interval, button, position and start button](screenshots/placeholder.png)

## Features

- **Interval** from 1 ms to 1 hour, with a live "clicks/second" hint.
- **Mouse button:** left, middle or right.
- **Click type:** single or double click.
- **Position:** follow the mouse, or a **fixed point** picked with a
  3-2-1 countdown.
- **Repeats:** finite count or infinite, with a live click counter.
- **Global toggle hotkey** (default **F6**, configurable) — works on X11.
- Settings persist between launches.
- Uses only the X11 **X TEST** extension — no daemons, no background service
  beyond the running app, no network, no telemetry.

## Platform support

| Environment | Clicking | Global hotkey |
|---|---|---|
| X11 (any desktop) | Yes | Yes |
| Wayland (KDE/GNOME/…) | XWayland apps only | No |

**Why?** Wayland's security model forbids synthesising input into other native
Wayland clients. The app detects Wayland sessions, explains the limitation on
first run, and still works for X11/XWayland applications where an X server is
available. See also [OpenWare Macro](../Macro/README.md) for the same
discussion.

**Fair use:** an autoclicker can violate the terms of service of some games
and applications. Use it responsibly — you are responsible for how you use it.

## Dependencies

Runtime: `qt6-base` (Qt 6 Widgets), `libx11`, `libxtst`
Build: `cmake`, a C++20 compiler, Qt 6 development headers

Arch Linux: `sudo pacman -S base-devel cmake qt6-base libx11 libxtst`
Ubuntu/Debian: `sudo apt install build-essential cmake qt6-base-dev libx11-dev libxtst-dev`
Fedora: `sudo dnf install gcc-c++ cmake qt6-qtbase-devel libX11-devel libXtst-devel`

## Build

```bash
cmake -S AutoClicker -B AutoClicker/build -DCMAKE_BUILD_TYPE=Release
cmake --build AutoClicker/build -j"$(nproc)"
ctest --test-dir AutoClicker/build --output-on-failure   # unit tests
```

The binary is `AutoClicker/build/src/OpenWareAutoClicker`.

## Installation

### Arch Linux (PKGBUILD)

```bash
cd AutoClicker/packaging
makepkg -si
```

### Any distribution (from source)

```bash
cmake --install AutoClicker/build --prefix /usr/local
```

### Flatpak

```bash
flatpak-builder --user --install --force-clean build packaging/flatpak/com.openware.AutoClicker.json
```

### AppImage

```bash
./packaging/build-appimage.sh   # requires linuxdeployqt
```

### Debian (untested — metadata provided, not built on a Debian host)

Use `AutoClicker/packaging/debian/` as the `debian/` directory of a source tree.

## Usage

1. Set the interval (the label under the field shows the effective rate).
2. Choose button, click type and position.
   - *Fixed point*: press **Pick…**, move the mouse onto the target and wait
     through the 3-2-1 countdown.
3. Press **Start Clicking** or the **F6** hotkey. The status line counts the
   clicks sent; finite repeats stop automatically.
4. Press the same button/hotkey again to stop at any time.

## Known limitations

- Clicking and global hotkeys require X11/XWayland (see above).
- Clicks land at the current pointer position each time in "follow mouse"
  mode; in "fixed point" mode the pointer is moved to the target before each
  click (XTest button events have no separate coordinates).
- At extreme rates (below ~10 ms) the compositor and target application may
  not keep up; the interval is honoured as closely as the scheduler allows.

## Wayland and X11 compatibility

See the table above. All other OpenWare-style functionality (settings,
counters, UI) is environment-independent.

## Troubleshooting

- **"Cannot open X display"** — Wayland session without XWayland, or `DISPLAY`
  unset; log into an X11 session.
- **Hotkey doesn't fire** — another application may hold the grab, or you are
  on Wayland (not supported). Try a different key.
- **Clicks don't register in the target app** — some applications ignore
  synthetic events when they are not focused; click it once first so it has
  input focus.

## Contributing

See the top-level [CONTRIBUTING.md](../CONTRIBUTING.md). Unit tests cover the
click plan model (`tests/`, run with `ctest`).

## Licence

MIT — see [LICENSE](LICENSE). Third-party runtime dependencies: Qt 6
(LGPL-3.0-only / GPL), libX11, libXtst (MIT-class X11 licences).
