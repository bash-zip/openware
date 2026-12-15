#!/usr/bin/env bash
# Build an AppImage for OpenWare Macro.
#
# Requirements: cmake, ninja, qt6-base-dev, qt6-base-dev-tools, libx11-dev,
# libxtst-dev, linuxdeployqt (https://github.com/probonopd/linuxdeployqt),
# and patchelf, on a reasonably old base distribution (for glibc compat).
#
# Usage: ./build-appimage.sh [path-to-linuxdeployqt]
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
APPDIR="${HERE}/AppDir"
LINUXDEPLOYQT="${1:-linuxdeployqt}"

cmake -S "${HERE}/.." -B "${HERE}/build-appimage" -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_INSTALL_PREFIX=/usr
cmake --build "${HERE}/build-appimage"

rm -rf "${APPDIR}"
mkdir -p "${APPDIR}/usr/bin" "${APPDIR}/usr/share/applications" \
         "${APPDIR}/usr/share/icons/hicolor/scalable/apps"
cp "${HERE}/build-appimage/src/OpenWareMacro" "${APPDIR}/usr/bin/"
cp "${HERE}/resources/com.openware.Macro.desktop" "${APPDIR}/usr/share/applications/"
cp "${HERE}/icons/com.openware.Macro.svg" "${APPDIR}/usr/share/icons/hicolor/scalable/apps/"

"${LINUXDEPLOYQT}" "${APPDIR}/usr/bin/OpenWareMacro" \
    -appimage -qmake="$(command -v qmake6)" -unsupported-allow-new-glibc

echo "Done: ${HERE}/OpenWareMacro-x86_64.AppImage"
