# OpenWare Hashographic

**OpenWare Hashographic** is a dedicated file hashing and verification utility.
Drop files in, get MD5, SHA-1, SHA-256, SHA-512, BLAKE2b and BLAKE3 hashes
with live progress — then verify downloads against pasted checksums.

Part of [OpenWare](https://github.com/bash-zip/openware). MIT licensed.

![OpenWare Hashographic — file list, algorithm checkboxes and results table with a verified match highlighted](screenshots/mainwindow.png)

## Features

- **Algorithms:** MD5, SHA-1, SHA-256, SHA-512, BLAKE2b-256 and **BLAKE3**
  (BLAKE3 via the reference `libblake3`; the build reports when it is
  unavailable).
- **Drag-and-drop** files or whole folders (directories are hashed
  recursively); add-files / add-folder buttons too.
- Streaming 1 MiB chunked hashing with progress and **cancellation** — safe
  for files of any size.
- **Compare two files:** hashes both and reports identity across algorithms.
- **Verify checksums:** paste one or more expected checksums (accepts bare
  hashes, `sha256sum` output lines, `SHA256 (file) = hash` and `sha256:hash`
  formats); matching results are highlighted in green.
- **Batch hash entire directories.**
- One-click copy of any hash (double-click a cell).
- Results table keeps every algorithm side by side for easy comparison.

Fully offline; no telemetry. Nothing ever leaves your machine.

## Dependencies

Runtime: `qt6-base`; optional `libblake3` for BLAKE3
Build: `cmake`, a C++20 compiler, Qt 6 development headers, optionally `libblake3`

Arch Linux: `sudo pacman -S base-devel cmake qt6-base` (BLAKE3: build from source or AUR)
Ubuntu/Debian: `sudo apt install build-essential cmake qt6-base-dev libblake3-dev`
Fedora: `sudo dnf install gcc-c++ cmake qt6-qtbase-devel blake3-devel`

Without `libblake3` the app builds fine and simply disables the BLAKE3
checkbox (stated at configure time).

## Build

```bash
cmake -S Hashographic -B Hashographic/build -DCMAKE_BUILD_TYPE=Release
cmake --build Hashographic/build -j"$(nproc)"
ctest --test-dir Hashographic/build --output-on-failure   # unit tests
```

The binary is `Hashographic/build/src/OpenWareHashographic`.

## Installation

### Arch Linux (PKGBUILD)

```bash
cd Hashographic/packaging
makepkg -si
```

### Any distribution (from source)

```bash
cmake --install Hashographic/build --prefix /usr/local
```

### Flatpak

```bash
flatpak-builder --user --install --force-clean build packaging/flatpak/com.openware.Hashographic.json
```

### Debian (untested — metadata provided, not built on a Debian host)

Use `Hashographic/packaging/debian/` as the `debian/` directory of a source tree.

## Usage

1. Drop files or folders into the left list (or use the buttons).
2. Tick the algorithms you want.
3. Press **Hash Files** — results stream into the table as each file finishes.
4. **Verify Checksums…** to paste expected values from a download page; matches
   highlight automatically. **Compare Two Files…** checks two files for identity.
5. Double-click any hash to copy it.

## Known limitations

- BLAKE3 requires `libblake3` at build time (optional, clearly reported).
- Very many files in one batch are hashed sequentially; large batches are
  limited by single-disk throughput.
- MD5 and SHA-1 are offered for compatibility with existing checksum files
  only — they are not collision-resistant and must not be used for security.

## Wayland and X11 compatibility

Fully compatible with both — only Qt and file APIs are used. Drag-and-drop
works on Wayland (KDE Plasma, GNOME) and X11.

## Troubleshooting

- **BLAKE3 checkbox missing** — the build found no `libblake3`; install it and rebuild.
- **Hashing fails on a file** — check read permissions; the error names the file.
- **Verification didn't highlight** — check that the pasted text really
  contains a checksum (the parser accepts the formats listed above).

## Contributing

See the top-level [CONTRIBUTING.md](../CONTRIBUTING.md). Unit tests cover
known hash vectors (including the BLAKE3 reference vector), chunked progress,
cancellation and checksum normalisation (`tests/`, run with `ctest`).

## Licence

MIT — see [LICENSE](LICENSE). Third-party: Qt 6 (LGPL-3.0-only / GPL),
libblake3 (CC0-1.0 / Apache-2.0, optional).
