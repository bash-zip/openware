# OpenWare

**OpenWare** is an open-source software organisation dedicated to bringing useful,
lightweight desktop utilities to Linux. Our goal is to recreate the convenience of
popular Windows utilities as proper Linux-native applications — free, offline-first,
and with no accounts, telemetry or artificial restrictions.

All OpenWare software is released under the [MIT License](LICENSE).

## Applications

| Application | Inspired by | Purpose | Documentation |
|---|---|---|---|
| **OpenWare Macro** | TinyTask | Mouse and keyboard macro recorder and player | [Macro/README.md](Macro/README.md) |
| **OpenWare DirectStats** | WinDirStat | Visual disk usage analyser with treemap | [DirectStats/README.md](DirectStats/README.md) |
| **OpenWare Unsearchable** | Everything Search | Extremely fast file search with instant indexing | [Unsearchable/README.md](Unsearchable/README.md) |
| **OpenWare AutoClicker** | OP Auto Clicker | Automatic mouse clicking with configurable interval and position | [AutoClicker/README.md](AutoClicker/README.md) |

Each application is independently usable, has its own build system and can be
packaged on its own.

## Platform support

- **Primary targets:** Arch Linux, Fedora, Ubuntu, Debian and other mainstream
  distributions.
- **Primary development environment:** Arch Linux / KDE Plasma, Wayland with X11
  support where possible.
- **Technology:** C++20 and Qt 6 (Widgets), with native Linux APIs (X11 XRecord/XTest,
  inotify, SQLite). No Electron, no background daemons, no required network access.

Every application documents its exact Wayland and X11 capabilities honestly —
including what Wayland security model makes impossible — in its own README.

## Building all applications

Each application builds independently with CMake:

```bash
# Required build dependencies (Arch):
sudo pacman -S --needed base-devel cmake qt6-base qt6-tools libx11 libxtst
# Ubuntu/Debian:
sudo apt install build-essential cmake qt6-base-dev qt6-base-dev-tools libx11-dev libxtst-dev

git clone https://github.com/bash-zip/openware.git
cd openware

for app in Macro DirectStats Unsearchable AutoClicker; do
  cmake -S $app -B $app/build -DCMAKE_BUILD_TYPE=Release
  cmake --build $app/build -j"$(nproc)"
done
```

Binaries land in `Macro/build/src/`, `DirectStats/build/src/`,
`Unsearchable/build/src/` and `AutoClicker/build/src/`. See each application's
README for installation, packaging (PKGBUILD / Flatpak / Debian / AppImage)
and usage instructions.

## Repository structure

```
openware/
├── README.md, LICENSE, CONTRIBUTING.md, CODE_OF_CONDUCT.md, SECURITY.md
├── .github/workflows/ci.yml        # CI: builds + unit tests on Ubuntu
├── Macro/                          # OpenWare Macro (TinyTask-style recorder)
├── DirectStats/                    # OpenWare DirectStats (WinDirStat-style analyser)
├── Unsearchable/                   # OpenWare Unsearchable (Everything-style search)
└── AutoClicker/                    # OpenWare AutoClicker (automatic mouse clicking)
```

Each application directory contains: `README.md`, `LICENSE`, `CMakeLists.txt`,
`src/`, `include/`, `resources/`, `icons/`, `tests/` and `packaging/`.

## Roadmap

- **v1.0 (current)** — Macro, DirectStats, Unsearchable functional with unit
  tests, PKGBUILD + Flatpak manifests, Debian packaging metadata, AppImage
  scripts.
- **v1.1 (current)** — OpenWare AutoClicker joins the family.
- **v1.2** — Wayland remote-desktop portal based macro/autoclicker input
  (where the desktop environment supports it); DirectStats: per-treemap
  colour scheme settings.
- **Ongoing** — distro packaging (AUR, Flathub, Debian/Ubuntu PPAs).

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). Code of Conduct:
[CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md). Security policy: [SECURITY.md](SECURITY.md).

## Licence

All code is MIT licensed. Third-party dependencies (Qt 6, X11, SQLite) are used
under their respective licences and are documented in each application's README.
OpenWare is not affiliated with, nor does it contain code from, TinyTask,
WinDirStat, Everything or JAM Software. The applications are independent
re-implementations of similar functionality.
