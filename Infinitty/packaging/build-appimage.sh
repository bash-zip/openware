#!/usr/bin/env bash
# Build an AppImage for Infinitty.
#
# Requirements: Rust toolchain (cargo), appimagetool
# (https://github.com/AppImage/AppImageKit), on a reasonably old base
# distribution (for glibc compatibility).
#
# Usage: ./build-appimage.sh [path-to-appimagetool]
set -euo pipefail

export VERSION="${VERSION:-1.0.0}"
export ARCH="x86_64"

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
APPDIR="${HERE}/AppDir"
BIN="Infinitty"
APPIMAGETOOL="${1:-appimagetool}"

# AppImage-packaged tools need --appimage-extract-and-run when FUSE is unavailable.
run_tool() {
    local tool="$1"; shift
    local out
    if ! out="$("$tool" --appimage-extract-and-run "$@" 2>&1)"; then
        printf '%s\n' "$out"
        echo "FATAL: ${tool} failed" >&2
        exit 1
    fi
    printf '%s\n' "$out"
}

cd "${HERE}/.."
cargo build --release --locked --target-dir "${HERE}/target-appimage"

rm -rf "${APPDIR}"
mkdir -p "${APPDIR}/usr/bin" \
         "${APPDIR}/usr/share/applications" \
         "${APPDIR}/usr/share/metainfo" \
         "${APPDIR}/usr/share/icons/hicolor/scalable/apps"
cp "${HERE}/target-appimage/release/${BIN}" "${APPDIR}/usr/bin/${BIN}"

# Desktop entry, appstream metadata and icon.
cp resources/com.openware.Infinitty.desktop \
   "${APPDIR}/usr/share/applications/com.openware.Infinitty.desktop"
cp resources/com.openware.Infinitty.desktop \
   "${APPDIR}/com.openware.Infinitty.desktop"
cp resources/com.openware.Infinitty.metainfo.xml \
   "${APPDIR}/usr/share/metainfo/com.openware.Infinitty.metainfo.xml"
cp icons/com.openware.Infinitty.svg \
   "${APPDIR}/usr/share/icons/hicolor/scalable/apps/com.openware.Infinitty.svg"
cp icons/com.openware.Infinitty.svg "${APPDIR}/com.openware.Infinitty.svg"

# Infinitty only dynamically links glibc/libgcc; X11, Wayland, Vulkan and
# OpenGL ES are loaded at runtime, so the AppDir needs only a small launcher.
cat > "${APPDIR}/AppRun" << 'APPRUN'
#!/usr/bin/env bash
SELF="$(readlink -f "$0")"
HERE="$(dirname "${SELF}")"
exec "${HERE}/usr/bin/Infinitty" "$@"
APPRUN
chmod +x "${APPDIR}/AppRun"

# Pack it. appimagetool writes the AppImage into the CWD.
rm -f "${HERE}/${BIN}-x86_64.AppImage"
run_tool "${APPIMAGETOOL}" "${APPDIR}" "${HERE}/${BIN}-x86_64.AppImage"
echo "Done: ${HERE}/${BIN}-x86_64.AppImage"
