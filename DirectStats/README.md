# OpenWare DirectStats

**OpenWare DirectStats** is a visual disk usage analyser for Linux, inspired by
WinDirStat. Scan a folder or a whole drive and see — at a glance — what is
consuming your space: an interactive treemap, a directory tree and per-extension
statistics.

Part of [OpenWare](https://github.com/bash-zip/openware). MIT licensed.

![OpenWare DirectStats — directory tree, interactive treemap and extension panel](screenshots/mainwindow.png)

## Features

- Scan any directory or storage device.
- Interactive **squarified treemap**: larger files get proportionally larger
  blocks; click a block to identify the file/directory; double-click to open or
  descend.
- Colour-coded file types (videos, audio, images, archives, documents, code…).
- **Extension statistics** panel: every extension with file count and total
  storage; click an extension to highlight it in the treemap.
- Directory tree with cumulative sizes, file counts and percentage of the root.
- **Search** within scan results; results are sorted by size.
- Sort by size; properties dialog with size, counts and modification time.
- Open a file in its default application, or a folder in your file manager.
- Copy full paths.
- Scan progress indicator and **cancellable** scans.
- Inaccessible directories are counted and skipped gracefully — never fatal.
- Virtual/pseudo filesystems (`/proc`, `/sys`, `/dev`, `/run`, …) and mount
  points of other filesystems are **excluded by default**; configurable.

**Safety:** DirectStats is read-only. It never deletes, moves or modifies
anything. No destructive operation exists.

**Offline:** fully offline; no network code at all.

## Dependencies

Runtime: `qt6-base` (Qt 6 Widgets)
Build: `cmake`, a C++20 compiler, Qt 6 development headers

Arch Linux: `sudo pacman -S base-devel cmake qt6-base`
Ubuntu/Debian: `sudo apt install build-essential cmake qt6-base-dev`
Fedora: `sudo dnf install gcc-c++ cmake qt6-qtbase-devel`

## Build

```bash
cmake -S DirectStats -B DirectStats/build -DCMAKE_BUILD_TYPE=Release
cmake --build DirectStats/build -j"$(nproc)"
ctest --test-dir DirectStats/build --output-on-failure   # unit tests
```

The binary is `DirectStats/build/src/OpenWareDirectStats`.

## Installation

### Arch Linux (PKGBUILD)

```bash
cd DirectStats/packaging
makepkg -si
```

### Any distribution (from source)

```bash
cmake --install DirectStats/build --prefix /usr/local
```

### Flatpak

```bash
flatpak-builder --user --install --force-clean build packaging/flatpak/com.openware.DirectStats.json
```

### AppImage

```bash
./packaging/build-appimage.sh   # requires linuxdeployqt
```

### Debian (untested — metadata provided, not built on a Debian host)

Use `DirectStats/packaging/debian/` as the `debian/` directory of a source tree.

## Usage

1. Type a path (e.g. `/home/you`) or click **Scan** to pick one.
2. Wait for the scan to finish; progress is shown in the status bar and you can
   **Cancel** at any time (partial results are discarded).
3. Explore:
   - **Treemap** (right): click blocks to select, hover for a tooltip with the
     full path, double-click to open files or descend into directories.
   - **Tree** (top left): the full hierarchy with sizes; double-click a folder
     to zoom the treemap into it.
   - **Extensions** (bottom left): click an extension to highlight its blocks.
4. Use the search box to find names within the scanned results.
5. Right-click for Open / Open Containing Folder / Copy Path / Properties.

Tip: press the treemap's Escape-path — use the tree view to go back up; the
treemap zooms into the folder you double-click.

## Known limitations

- Sizes are **disk usage** (`st_blocks × 512`), like `du`; sparse files report
  their on-disk size. Apparent size is not shown.
- The tree view caps visible children per folder (4000) for responsiveness;
  the treemap and search always see everything.
- Scans do not cross filesystem boundaries by default (e.g. mounted external
  drives are shown as `[mount point]` placeholders). This is configurable via
  `QSettings` (`scanAcrossFilesystems`).
- Network filesystems (NFS/SMB) are scanned like local folders; very large
  remote trees can be slow.

## Wayland and X11 compatibility

Fully compatible with both. The application uses only Qt 6 and POSIX file APIs
(no global input capture, no X11-specific calls), so it behaves identically on
Wayland (KDE Plasma, GNOME, …) and X11.

## Troubleshooting

- **Scan of `/` shows less than expected** — virtual filesystems and other
  mounts are excluded by design.
- **Missing permissions** — some system directories are unreadable; they are
  counted as "unreadable entries" in the status bar rather than failing.
- **Treemap empty for a folder** — the folder contains no files with non-zero
  size.

## Contributing

See the top-level [CONTRIBUTING.md](../CONTRIBUTING.md). Unit tests cover the
scanner, size formatting, extension colouring and the treemap layout
(`tests/`, run with `ctest`).

## Licence

MIT — see [LICENSE](LICENSE). Third-party runtime dependency: Qt 6
(LGPL-3.0-only / GPL).
