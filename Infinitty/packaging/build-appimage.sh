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
TARGET_DIR="${CARGO_TARGET_DIR:-${HERE}/target-appimage}"
TARGET_DIR="$(cd "${TARGET_DIR}" 2>/dev/null && pwd || echo "${TARGET_DIR}")"

# AppImage-packaged tools need --appimage-extract-and-run when FUSE is
# unavailable, while a native appimagetool does not understand that flag.
run_tool() {
    local tool="$1"; shift
    local out
    if out="$("$tool" "$@" 2>&1)"; then
        printf '%s\n' "$out"
        return 0
    fi
    if out="$("$tool" --appimage-extract-and-run "$@" 2>&1)"; then
        printf '%s\n' "$out"
        return 0
    fi
    printf '%s\n' "$out"
    echo "FATAL: ${tool} failed" >&2
    exit 1
}

cd "${HERE}/.."
cargo build --release --locked --target-dir "${TARGET_DIR}"

rm -rf "${APPDIR}"
mkdir -p "${APPDIR}/usr/bin" \
         "${APPDIR}/usr/share/applications" \
         "${APPDIR}/usr/share/metainfo" \
         "${APPDIR}/usr/share/icons/hicolor/scalable/apps"
BINSRC="${TARGET_DIR}/release/${BIN}"
if [ ! -x "${BINSRC}" ]; then
    echo "FATAL: could not locate the ${BIN} binary at ${BINSRC}" >&2
    exit 1
fi
cp "${BINSRC}" "${APPDIR}/usr/bin/${BIN}"

# Desktop entry, appstream metadata and icon.
cp resources/com.openware.Infinitty.desktop \
   "${APPDIR}/usr/share/applications/com.openware.Infinitty.desktop"
cp resources/com.openware.Infinitty.desktop \
   "${APPDIR}/com.openware.Infinitty.desktop"
cp resources/com.openware.Infinitty.metainfo.xml \
   "${APPDIR}/usr/share/metainfo/com.openware.Infinitty.appdata.xml"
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
