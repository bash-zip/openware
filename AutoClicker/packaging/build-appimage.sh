#!/usr/bin/env bash
# Build an AppImage for OpenWare AutoClicker.
#
# Requirements: cmake, qt6-base-dev, qt6-base-dev-tools, libx11-dev, libxtst-dev,
# patchelf, linuxdeployqt (https://github.com/probonopd/linuxdeployqt) and
# appimagetool (https://github.com/probonopd/AppImageKit), on a reasonably
# old base distribution (for glibc compat).
#
# Usage: ./build-appimage.sh [path-to-linuxdeployqt] [path-to-appimagetool]
set -euo pipefail

export VERSION=1.0.0

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
APPDIR="${HERE}/AppDir"
BIN="OpenWareAutoClicker"
LINUXDEPLOYQT="${1:-linuxdeployqt}"
APPIMAGETOOL="${2:-appimagetool}"
# AppImage-packaged tools need --appimage-extract-and-run when FUSE is unavailable.
run_tool()
{
    local tool="$1"; shift
    local out
    if ! out="$("$tool" --appimage-extract-and-run "$@" 2>&1)"; then
        printf '%s\n' "$out"
        echo "FATAL: ${tool} failed" >&2
        exit 1
    fi
    printf '%s\n' "$out"
}

cmake -S "${HERE}/.." -B "${HERE}/build-appimage" -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_INSTALL_PREFIX=/usr
cmake --build "${HERE}/build-appimage"

rm -rf "${APPDIR}"
mkdir -p "${APPDIR}/usr/bin"
BINSRC="$(find "${HERE}/build-appimage" -type f -name "${BIN}" -perm -u+x | head -1 || true)"
if [ -z "${BINSRC}" ] || [ ! -f "${BINSRC}" ]; then
    echo "FATAL: could not locate the ${BIN} binary in the build tree" >&2
    exit 1
fi
cp "${BINSRC}" "${APPDIR}/usr/bin/"

# Deploy libraries and Qt plugins (without -appimage: we provide our own
# AppRun below). -no-translations: our applications are English-only and the
# bundled linuxdeployqt may lack lconvert. Keep the desktop/icon files away
# from the AppDir root for this step; appimagetool gets them afterwards.
cd "${HERE}"
run_tool "${LINUXDEPLOYQT}" "${APPDIR}/usr/bin/${BIN}" \
    -qmake="$(command -v qmake6)" -unsupported-allow-new-glibc -no-translations

# Now the desktop entry, icon and custom AppRun. appimagetool expects the
# .desktop file at the AppDir root as well.
mkdir -p "${APPDIR}/usr/share/applications" \
         "${APPDIR}/usr/share/icons/hicolor/scalable/apps"
cp "${HERE}/../resources/com.openware.AutoClicker.desktop" "${APPDIR}/usr/share/applications/"
cp "${HERE}/../resources/com.openware.AutoClicker.desktop" "${APPDIR}/"
cp "${HERE}/../icons/com.openware.AutoClicker.svg" "${APPDIR}/usr/share/icons/hicolor/scalable/apps/"
cp "${HERE}/../icons/com.openware.AutoClicker.svg" "${APPDIR}/"

# Custom AppRun: the bundled Qt has no Wayland platform plugin. If the
# session exports QT_QPA_PLATFORM=wayland, Qt would fail to start entirely;
# drop the override so Qt falls back to xcb (XWayland), which is bundled.
# linuxdeployqt already created AppRun as a symlink to the main binary;
# remove it or the heredoc below would write through it and clobber the ELF.
rm -f "${APPDIR}/AppRun"
cat > "${APPDIR}/AppRun" << 'APPRUN'
#!/usr/bin/env bash
if [ "${QT_QPA_PLATFORM}" = "wayland" ]; then
    unset QT_QPA_PLATFORM
fi
SELF="$(readlink -f "$0")"
HERE="$(dirname "${SELF}")"
exec "${HERE}/usr/bin/BINNAME" "$@"
APPRUN
sed -i "s/BINNAME/${BIN}/" "${APPDIR}/AppRun"
chmod +x "${APPDIR}/AppRun"

# Pack it. appimagetool writes the AppImage into the CWD.
rm -f "${HERE}/${BIN}-x86_64.AppImage"
run_tool "${APPIMAGETOOL}" "${APPDIR}" "${HERE}/${BIN}-x86_64.AppImage"
echo "Done: ${HERE}/${BIN}-x86_64.AppImage"
