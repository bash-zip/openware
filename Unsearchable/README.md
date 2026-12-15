# OpenWare Unsearchable

**OpenWare Unsearchable** is an extremely fast file search application for
Linux, inspired by Everything Search. It indexes your filesystem once, keeps
the index live with inotify, and finds files almost instantly as you type —
even with hundreds of thousands of files.

Part of [OpenWare](https://github.com/bash-zip/openware). MIT licensed.

![OpenWare Unsearchable — search box with instant results list and status bar](screenshots/mainwindow.png)

## Features

- **Instant results while typing** (debounced ~120 ms; the index is matched
  in memory, so searches complete in milliseconds).
- Search by filename (partial matching, case-insensitive) and by directory.
- **Advanced operators** (combinable, space-separated):
  - `ext:pdf` — file extension
  - `path:Downloads` — full path contains…
  - `size>100MB`, `size<10KB` — size thresholds (B/KB/MB/GB/TB)
  - `date>2026-01-01`, `date<2026-12-31` — modification date
- Sort by name, path, size or modification date (click column headers).
- Open files, open containing folders, copy paths, inspect metadata
  (including staleness: properties show whether the file still exists).
- Configure **indexed directories** and **excluded directories** in Settings.
- **Live index updates** via inotify (create/delete/move are reflected
  immediately).
- **Persistent index** in SQLite — restarts are instant.
- **Manual reindex** (full) and startup verification of the persisted index.

**Privacy:** the index stores file names, paths, sizes and modification times
only — never file contents. Everything is stored locally in
`~/.local/share/OpenWare/Unsearchable/` and never transmitted. No network
access exists in the code.

## Dependencies

Runtime: `qt6-base` (Qt 6 Widgets + Sql; SQLite is included via Qt's QSQLITE
driver)
Build: `cmake`, a C++20 compiler, Qt 6 development headers

Arch Linux: `sudo pacman -S base-devel cmake qt6-base`
Ubuntu/Debian: `sudo apt install build-essential cmake qt6-base-dev`
Fedora: `sudo dnf install gcc-c++ cmake qt6-qtbase-devel`

## Build

```bash
cmake -S Unsearchable -B Unsearchable/build -DCMAKE_BUILD_TYPE=Release
cmake --build Unsearchable/build -j"$(nproc)"
ctest --test-dir Unsearchable/build --output-on-failure   # unit tests
```

The binary is `Unsearchable/build/src/OpenWareUnsearchable`.

## Installation

### Arch Linux (PKGBUILD)

```bash
cd Unsearchable/packaging
makepkg -si
```

### Any distribution (from source)

```bash
cmake --install Unsearchable/build --prefix /usr/local
```

### Flatpak

```bash
flatpak-builder --user --install --force-clean build packaging/flatpak/com.openware.Unsearchable.json
```

### AppImage

```bash
./packaging/build-appimage.sh   # requires linuxdeployqt
```

### Debian (untested — metadata provided, not built on a Debian host)

Use `Unsearchable/packaging/debian/` as the `debian/` directory of a source tree.

## Usage

1. On first launch the default index root is your home directory; the initial
   index builds in the background (progress in the status bar).
2. Type to search. Combine operators freely:
   `invoice ext:pdf size>1MB date>2026-06-01`
3. Double-click a result to open it, or right-click for Open Containing
   Folder / Copy Path / Properties.
4. **Settings** lets you change indexed roots and exclusions; a full reindex
   starts automatically when you accept.
5. **Reindex** rebuilds the whole index from scratch (use after big changes
   or if the status bar warns about missed filesystem events).

## How it works

- **First run / manual reindex:** a full walk of the indexed roots (POSIX
  `readdir` + `lstat`, no link following) writes a SQLite database.
- **Startup:** the index is loaded from SQLite immediately (search works
  right away) and verified in the background; changed, new and deleted
  entries are updated incrementally.
- **While running:** an inotify watcher on every indexed directory feeds
  create/delete/move events straight into the index and database.
- **Safety nets:** inotify queue overflow or watch-limit exhaustion is
  reported honestly in the status bar and triggers a verification reindex —
  the index never silently drifts out of date.
- Memory use is proportional to the number of indexed paths (roughly
  50–100 MB per million files); the SQLite index on disk is ~60 bytes per
  entry.

## Known limitations

- Everything Search reads the NTFS MFT directly; Linux offers no equivalent
  generic API, so the first index build is a real filesystem walk (seconds to
  a few minutes for very large trees, once).
- inotify watch limits (`fs.inotify.max_user_watches`) apply on huge trees;
  the app detects exhaustion and tells you instead of silently losing updates.
- Index covers names/metadata only — this is not a content search tool.
- Network filesystems (NFS/SMB) are indexed like local folders; inotify does
  not propagate remote changes, so those need a manual reindex to refresh.

## Wayland and X11 compatibility

Fully compatible with both — the application only uses Qt 6, POSIX and
inotify APIs. Verified behaviour is identical on Wayland (KDE Plasma, GNOME)
and X11.

## Troubleshooting

- **"inotify watch limit reached"** — raise the limit:
  `sysctl fs.inotify.max_user_watches=524288` (or add to `/etc/sysctl.d/`).
- **Results seem stale** — press the toolbar **Reindex** button.
- **Indexing failed** — check that the data directory
  `~/.local/share/OpenWare/Unsearchable/` is writable.

## Contributing

See the top-level [CONTRIBUTING.md](../CONTRIBUTING.md). Unit tests cover
query parsing/matching, SQLite persistence and the indexer's full +
incremental + exclusion + cancellation behaviour (`tests/`, run with `ctest`).

## Licence

MIT — see [LICENSE](LICENSE). Third-party runtime dependencies: Qt 6
(LGPL-3.0-only / GPL), SQLite (public domain, via Qt's QSQLITE driver).
