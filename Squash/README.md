# OpenWare Squash

**OpenWare Squash** is a simple archive manager for Linux: create and extract
zip, 7z, tar and compressed-tar archives through a clean two-tab interface.
Powered by [libarchive](https://www.libarchive.org/).

Part of [OpenWare](https://github.com/bash-zip/openware). MIT licensed.

![OpenWare Squash — Extract tab listing the contents of a tar.gz archive](screenshots/mainwindow.png)

## Features

- **Create:** zip, 7z, tar, tar.gz, tar.bz2, tar.xz, tar.zst, tar.lzma, tar.lzo
- **Extract:** all of the above **plus** formats Squash cannot create
  (see capability matrix below) — libarchive auto-detects the format.
- Adjustable compression level (1–9) for filters that support it.
- **List contents** before extracting (name, size, modification time).
- Drag-and-drop: drop files to compress them; drop an archive to switch to
  the Extract tab.
- Safe extraction: entries with absolute paths, `..` segments or Windows
  drive-letter paths are skipped.
- Cancellable operations with byte-accurate progress.

Fully offline; no telemetry.

## Capability matrix

| Format | Extension | Create | Extract | Notes |
|---|---|---|---|---|
| ZIP | `.zip` | ✅ | ✅ | |
| 7-Zip | `.7z` | ✅* | ✅ | *requires a libarchive build with 7z write support (Ubuntu/Fedora/Arch have it); Squash fails with a clear error otherwise |
| tar | `.tar` | ✅ | ✅ | uncompressed (ustar) |
| tar + gzip | `.tar.gz` / `.tgz` | ✅ | ✅ | |
| tar + bzip2 | `.tar.bz2` / `.tbz2` | ✅ | ✅ | |
| tar + xz | `.tar.xz` / `.txz` | ✅ | ✅ | |
| tar + zstd | `.tar.zst` / `.tzst` | ✅ | ✅ | |
| tar + lzma | `.tar.lzma` | ✅ | ✅ | via xz filter |
| tar + lzop | `.tar.lzo` | ✅* | ✅ | *requires libarchive built with lzop |
| tar + lzip | `.tar.lz` | ❌ | ✅ | extract only |
| RAR | `.rar` | ❌ | ✅ | RAR compression is proprietary; Squash never creates RAR |
| tar + brotli | `.tar.br` | ❌ | ✅ | extract only; needs libarchive brotli support |
| tar + snappy | `.tar.sz` | ❌ | ✅ | extract only; needs libarchive snappy support |
| tar + compress | `.tar.Z` | ❌ | ✅ | legacy Unix compress |

Extract-only means exactly that: Squash will not pretend to write formats
whose writers libarchive does not ship (RAR) or whose libraries are optional.

## Dependencies

Runtime: `qt6-base`, `libarchive`
Build: `cmake`, a C++20 compiler, Qt 6 development headers, `libarchive` development files, `pkg-config`

Arch Linux: `sudo pacman -S base-devel cmake libarchive qt6-base`
Ubuntu/Debian: `sudo apt install build-essential cmake qt6-base-dev libarchive-dev`
Fedora: `sudo dnf install gcc-c++ cmake qt6-qtbase-devel libarchive-devel`

## Build

```bash
cmake -S Squash -B Squash/build -DCMAKE_BUILD_TYPE=Release
cmake --build Squash/build -j"$(nproc)"
ctest --test-dir Squash/build --output-on-failure   # unit tests
```

The binary is `Squash/build/src/OpenWareSquash`.

## Installation

### Arch Linux (PKGBUILD)

```bash
cd Squash/packaging
makepkg -si
```

### Any distribution (from source)

```bash
cmake --install Squash/build --prefix /usr/local
```

### Flatpak

```bash
flatpak-builder --user --install --force-clean build packaging/flatpak/com.openware.Squash.json
```

### Debian (untested — metadata provided, not built on a Debian host)

Use `Squash/packaging/debian/` as the `debian/` directory of a source tree.

## Usage

**Create:** add files and/or folders, pick a format and level, choose the
output name, press **Create Archive**. Folders are stored recursively with
their directory name as the archive root.

**Extract:** choose an archive, optionally *List Contents* first, choose a
destination (defaults to a folder named after the archive), press **Extract**.

## Known limitations

- No multi-volume archives; no password-protected archives (libarchive's zip
  writer does not support encryption; 7z encryption is not wired up yet).
- RAR5 archives extract only if your libarchive was built with RAR5 support.
- No archive commenting, no split archives.
- Creating `.tar.lz`, `.tar.br`, `.tar.sz`, `.tar.Z` and `.rar` is not
  supported (documented above rather than hidden).

## Wayland and X11 compatibility

Fully compatible with both — only Qt and file APIs are used. Drag-and-drop
works on Wayland (KDE Plasma, GNOME) and X11.

## Troubleshooting

- **"Format setup failed" on 7z/lzo** — your libarchive lacks that writer;
  use another format or install a full-featured libarchive build.
- **Extraction skips some entries** — those entries had unsafe paths
  (absolute or `..`); this is a safety feature.
- **Archive won't open** — Squash relies on libarchive's auto-detection;
  check with `file <archive>` what libarchive sees.

## Contributing

See the top-level [CONTRIBUTING.md](../CONTRIBUTING.md). Unit tests cover
tar.gz and zip roundtrips, 7z creation (skipped when unsupported),
cancellation and the capability table (`tests/`, run with `ctest`).

## Licence

MIT — see [LICENSE](LICENSE). Third-party: Qt 6 (LGPL-3.0-only / GPL),
libarchive (BSD-2-Clause).
