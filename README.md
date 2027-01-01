# OpenWare

**OpenWare** is an open-source software organisation dedicated to bringing useful,
lightweight desktop utilities to Linux. Our goal is to recreate the convenience of
popular Windows utilities as proper Linux-native applications — free, offline-first,
and with no accounts, telemetry or artificial restrictions.

All OpenWare software is released under the [MIT License](LICENSE).

## Install (one line, no root needed)

Installs the latest released versions of **all eight apps** as
self-contained AppImages into `~/.local/bin`, with menu entries — no root,
no daemon, no repository setup, and re-running it updates everything:

```bash
curl -fsSL https://raw.githubusercontent.com/bash-zip/openware/main/install.sh | bash
```

Install only specific apps (`bash install.sh Macro Imager`), uninstall
(`bash install.sh --uninstall`), or download the AppImages directly from the
[Releases page](https://github.com/bash-zip/openware/releases) — they run
anywhere with a double-click. To install just the terminal and make it your
preferred default terminal:

```bash
curl -fsSL https://raw.githubusercontent.com/bash-zip/openware/main/install.sh | bash -s -- Infinitty
curl -fsSL https://raw.githubusercontent.com/bash-zip/openware/main/install.sh | bash -s -- --set-default-terminal
```

Prefer native packages? Flatpak, AUR and PPA options are described in each
app's README and in the roadmap below.

## Applications

| Application | Inspired by | Purpose | Documentation |
|---|---|---|---|
| **OpenWare Macro** | TinyTask | Mouse and keyboard macro recorder and player | [Macro/README.md](Macro/README.md) |
| **OpenWare DirectStats** | WinDirStat | Visual disk usage analyser with treemap | [DirectStats/README.md](DirectStats/README.md) |
| **OpenWare Unsearchable** | Everything Search | Extremely fast file search with instant indexing | [Unsearchable/README.md](Unsearchable/README.md) |
| **OpenWare AutoClicker** | OP Auto Clicker | Automatic mouse clicking with configurable interval and position | [AutoClicker/README.md](AutoClicker/README.md) |
| **OpenWare Hashographic** | dedicated hashers | File hashing & verification (MD5, SHA-1/256/512, BLAKE2b, BLAKE3) | [Hashographic/README.md](Hashographic/README.md) |
| **OpenWare Squash** | archive managers | Create & extract zip, 7z, tar, tar.gz/xz/zst and more (libarchive) | [Squash/README.md](Squash/README.md) |
| **OpenWare Imager** | Etcher | Write disk images (incl. .gz/.xz/.zst) to USB/SD with SHA-256 verification | [Imager/README.md](Imager/README.md) |
| **Infinitty** | GPU terminals | GPU-accelerated tabbed terminal emulator, written in Rust (wgpu + cosmic-text) | [Infinitty/README.md](Infinitty/README.md) |

Each application is independently usable, has its own build system and can be
packaged on its own.

## Screenshots

| | | |
|---|---|---|
| **Macro** | **DirectStats** | **Unsearchable** |
| ![](Macro/screenshots/mainwindow.png) | ![](DirectStats/screenshots/mainwindow.png) | ![](Unsearchable/screenshots/mainwindow.png) |
| **AutoClicker** | **Hashographic** | **Squash** |
| ![](AutoClicker/screenshots/mainwindow.png) | ![](Hashographic/screenshots/mainwindow.png) | ![](Squash/screenshots/mainwindow.png) |
| **Imager** | **Infinitty** | |
| ![](Imager/screenshots/mainwindow.png) | ![](Infinitty/screenshots/mainwindow.png) | |


## Platform support

- **Primary targets:** Arch Linux, Fedora, Ubuntu, Debian and other mainstream
  distributions.
- **Primary development environment:** Arch Linux / KDE Plasma, Wayland with X11
  support where possible.
- **Technology:** C++20 and Qt 6 (Widgets) for the utility suite, with native
  Linux APIs (X11 XRecord/XTest, inotify, SQLite); **Infinitty** is written in
  Rust with wgpu, winit and cosmic-text. No Electron, no background daemons, no
  required network access.

Every application documents its exact Wayland and X11 capabilities honestly —
including what Wayland security model makes impossible — in its own README.

## Building all applications

Each application builds independently with CMake:

```bash
# Required build dependencies (Arch):
sudo pacman -S --needed base-devel cmake qt6-base qt6-tools libx11 libxtst libarchive libblake3 zstd xz zlib
# Ubuntu/Debian:
sudo apt install build-essential cmake qt6-base-dev qt6-base-dev-tools libx11-dev libxtst-dev libarchive-dev libblake3-dev libzstd-dev liblzma-dev zlib1g-dev
# Rust toolchain for Infinitty (Arch: sudo pacman -S rust; or use rustup):
sudo apt install cargo rustc

git clone https://github.com/bash-zip/openware.git
cd openware

for app in Macro DirectStats Unsearchable AutoClicker Hashographic Squash Imager; do
  cmake -S $app -B $app/build -DCMAKE_BUILD_TYPE=Release
  cmake --build $app/build -j"$(nproc)"
done

# Infinitty (Rust, GPU-accelerated terminal):
cargo build --release --locked --manifest-path Infinitty/Cargo.toml
cargo test --locked --manifest-path Infinitty/Cargo.toml
```

Qt binaries land in `<App>/build/src/`; Infinitty lands in
`Infinitty/target/release/Infinitty`. Optional
dependencies enable optional features: without `libblake3` Hashographic
disables BLAKE3, without `libzstd` Imager disables `.zst` images — both
reported at configure time. See each application's README for installation,
packaging (PKGBUILD / Flatpak / Debian / AppImage) and usage instructions.

## Repository structure

```
openware/
├── README.md, LICENSE, CONTRIBUTING.md, CODE_OF_CONDUCT.md, SECURITY.md
├── .github/workflows/ci.yml        # CI: builds + unit tests on Ubuntu
├── Macro/                          # OpenWare Macro (TinyTask-style recorder)
├── DirectStats/                    # OpenWare DirectStats (WinDirStat-style analyser)
├── Unsearchable/                   # OpenWare Unsearchable (Everything-style search)
├── AutoClicker/                    # OpenWare AutoClicker (automatic mouse clicking)
├── Hashographic/                   # OpenWare Hashographic (file hashing & verification)
├── Squash/                         # OpenWare Squash (archive create/extract)
├── Imager/                         # OpenWare Imager (USB/SD image writer)
└── Infinitty/                      # Infinitty (Rust/wgpu tabbed terminal emulator)
```

The Qt application directories contain: `README.md`, `LICENSE`, `CMakeLists.txt`,
`src/`, `include/`, `resources/`, `icons/`, `tests/` and `packaging/`.
Infinitty is a Rust crate with `Cargo.toml`, `src/`, `tests/`, `resources/`,
`icons/`, `screenshots/` and `packaging/`.

## Roadmap

- **v1.0** — Macro, DirectStats, Unsearchable functional with unit
  tests, PKGBUILD + Flatpak manifests, Debian packaging metadata, AppImage
  scripts.
- **v1.1** — OpenWare AutoClicker joins the family.
- **v1.2 (current)** — OpenWare **Hashographic** (file hashing & verification),
  **Squash** (archive manager) and **Imager** (USB/SD image writer) join the
  family, alongside **Infinitty** (GPU-accelerated tabbed terminal emulator in
  Rust).
- **v1.3** — Wayland remote-desktop portal based macro/autoclicker input
  (where the desktop environment supports it); DirectStats: per-treemap
  colour scheme settings; Squash: password-protected archives.
- **Ongoing** — distro packaging (AUR, Flathub, Debian/Ubuntu PPAs).

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). Code of Conduct:
[CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md). Security policy: [SECURITY.md](SECURITY.md).

## Licence

All code is MIT licensed. Third-party dependencies (Qt 6, X11, SQLite, wgpu,
winit, cosmic-text) are used under their respective licences and are documented
in each application's README.
OpenWare is not affiliated with, nor does it contain code from, TinyTask,
WinDirStat, Everything or JAM Software. The applications are independent
re-implementations of similar functionality.
