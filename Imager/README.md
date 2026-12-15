# OpenWare Imager

**OpenWare Imager** is a focused utility for writing disk images to USB
drives and SD cards — an Etcher-style three-step flow built on raw POSIX
device access, with no helpers or daemons.

Part of [OpenWare](https://github.com/bash-zip/openware). MIT licensed.

![OpenWare Imager — three-step flow: choose image, choose device, write with verification](screenshots/mainwindow.png)

## Features

- **Images:** `.img`, `.iso`, `.bin`, `.raw` — plus compressed images:
  `.gz` (via zlib), `.xz` (via liblzma) and `.zst` (via libzstd) are
  decompressed on the fly while writing.
- **Verify after write:** the image's SHA-256 is computed during the write;
  the device is then read back and hashed — a mismatch is reported loudly.
- **Safety first:**
  - only whole disks from `/sys/block` are listed (loop, zram, ram, md, dm,
    sr and floppy devices are hidden);
  - removable drives are listed first; system (non-removable) disks carry a
    red dropdown entry and a prominent warning;
  - writing requires both an "I understand all data will be destroyed"
    checkbox and a final confirmation dialog;
  - no device is ever auto-selected.
- **Progress & cancel:** byte-accurate progress (percentage for gzip and
  plain images; indeterminate spinner for xz/zstd, whose compressed streams
  do not expose their uncompressed size) and cancellation between chunks.
- **Elevation:** if the device cannot be opened (`EACCES`), Imager offers to
  relaunch itself through `pkexec` (or shows the exact `sudo` command).

Fully offline; no telemetry. The device is opened `O_WRONLY` only for the
write itself and for verification `O_RDONLY`.

## Dependencies

Runtime: `qt6-base`, `zlib` (gzip), `liblzma` (xz), `libzstd` (zstd)
Build: `cmake`, a C++20 compiler, Qt 6 development headers, zlib/liblzma/libzstd development files, `pkg-config`

Arch Linux: `sudo pacman -S base-devel cmake qt6-base zstd xz zlib`
Ubuntu/Debian: `sudo apt install build-essential cmake qt6-base-dev zlib1g-dev liblzma-dev libzstd-dev`
Fedora: `sudo dnf install gcc-c++ cmake qt6-qtbase-devel zlib-devel xz-devel libzstd-devel`

zstd is optional: without it, `.zst` images are refused with a clear message
(the build reports whether zstd was found).

## Build

```bash
cmake -S Imager -B Imager/build -DCMAKE_BUILD_TYPE=Release
cmake --build Imager/build -j"$(nproc)"
ctest --test-dir Imager/build --output-on-failure   # unit tests
```

The binary is `Imager/build/src/OpenWareImager`.

## Installation

### Arch Linux (PKGBUILD)

```bash
cd Imager/packaging
makepkg -si
```

### Any distribution (from source)

```bash
cmake --install Imager/build --prefix /usr/local
```

### Flatpak

```bash
flatpak-builder --user --install --force-clean build packaging/flatpak/com.openware.Imager.json
```

Note: writing to raw devices from inside the Flatpak sandbox requires the
`--device=all` permission; the sandbox may block raw device access — if so,
use a distribution package or the pkexec relaunch path.

### Debian (untested — metadata provided, not built on a Debian host)

Use `Imager/packaging/debian/` as the `debian/` directory of a source tree.

## Usage

1. **Choose the image file.**
2. **Choose the target device** — check the model and size, and the
   removable badge, carefully.
3. Tick **I understand ALL existing data will be destroyed**, optionally keep
   **Verify after write** enabled, then press **Write Image** and confirm.

Command line (used by the pkexec relaunch, also usable directly):

```bash
OpenWareImager --source ~/Downloads/os.img.xz --device /dev/sdb --verify
```

## Known limitations

- **Writing requires write permission on the device.** Under a normal user
  session this fails with a clear message and the pkexec relaunch offer.
- Progress for `.xz`/`.zst` sources is indeterminate (their formats do not
  store the uncompressed size); gzip sources show exact percentages up to
  4 GiB uncompressed (gzip's size field is 32-bit).
- No backup, no "img from drive" (read) mode, no multi-target writing.
- RAID (`md`), device-mapper (`dm-`) and optical (`sr`) devices are hidden.
- The verification read-back cannot detect everything (e.g. it cannot prove
  the device retained data after being unplugged) — but it catches truncated
  or corrupted writes and wrong devices.

## Wayland and X11 compatibility

Fully compatible with both — only Qt and POSIX file APIs are used. The
pkexec relaunch works under both display servers.

## Troubleshooting

- **"Permission denied"** — use the Relaunch as Administrator button
  (needs PolicyKit; polkit agent on Wayland) or run the printed `sudo`
  command manually.
- **Device not listed** — press Refresh; if still missing it is hidden as a
  partition/loop/zram device (by design).
- **Verification failed** — the written media does not match the image;
  re-seat or replace the drive. Do not use the media.

## Contributing

See the top-level [CONTRIBUTING.md](../CONTRIBUTING.md). Unit tests cover
device-enumeration filtering and gzip/xz/zstd/plain streaming roundtrips
(`tests/`, run with `ctest`). Device *writing* is deliberately not covered
by automated tests — no test ever touches a real device.

## Licence

MIT — see [LICENSE](LICENSE). Third-party: Qt 6 (LGPL-3.0-only / GPL),
zlib (zlib), liblzma (0BSD), libzstd (BSD-3-Clause / GPL-2.0).
