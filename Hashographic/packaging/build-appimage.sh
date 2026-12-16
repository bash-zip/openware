#!/usr/bin/env bash
# Build an AppImage for OpenWare Hashographic.
#
# Requirements: cmake, ninja, qt6-base-dev, qt6-base-dev-tools, libx11-dev,
# libxtst-dev, linuxdeployqt (https://github.com/probonopd/linuxdeployqt),
# and patchelf, on a reasonably old base distribution (for glibc compat).
#
# Usage: ./build-appimage.sh [path-to-linuxdeployqt]
set -euo pipefail

export VERSION=1.0.0

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
APPDIR="${HERE}/AppDir"
LINUXDEPLOYQT="${1:-linuxdeployqt}"

cmake -S "${HERE}/.." -B "${HERE}/build-appimage" -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_INSTALL_PREFIX=/usr
cmake --build "${HERE}/build-appimage"

rm -rf "${APPDIR}"
mkdir -p "${APPDIR}/usr/bin" "${APPDIR}/usr/share/applications" \
         "${APPDIR}/usr/share/icons/hicolor/scalable/apps"
BINSRC="$(find "${HERE}/build-appimage" -type f -name "OpenWareHashographic" -perm -u+x | head -1)"
cp "${BINSRC}" "${APPDIR}/usr/bin/"
cp "${HERE}/../resources/com.openware.Hashographic.desktop" "${APPDIR}/usr/share/applications/"
# appimagetool expects the .desktop file at the AppDir root as well.
cp "${HERE}/../resources/com.openware.Hashographic.desktop" "${APPDIR}/"
cp "${HERE}/../icons/com.openware.Hashographic.svg" "${APPDIR}/usr/share/icons/hicolor/scalable/apps/"
cp "${HERE}/../icons/com.openware.Hashographic.svg" "${APPDIR}/"

# appimagetool writes the AppImage into the CWD.
cd "${HERE}"
"${LINUXDEPLOYQT}" "${APPDIR}/usr/bin/OpenWareHashographic" \
    -appimage -qmake="$(command -v qmake6)" -unsupported-allow-new-glibc

# Normalise the output name (appimagetool inserts the version and mangles
# the display name); CI and install.sh expect "<bin>-x86_64.AppImage".
rm -f "${HERE}/OpenWareHashographic-x86_64.AppImage"
mv ${HERE}/OpenWare*.AppImage "${HERE}/OpenWareHashographic-x86_64.AppImage"
echo "Done: ${HERE}/OpenWareHashographic-x86_64.AppImage"
