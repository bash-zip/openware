#!/usr/bin/env bash
# Build an AppImage for OpenWare Unsearchable.
# Requirements: cmake, ninja, qt6-base-dev, linuxdeployqt, patchelf.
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
cp "${HERE}/build-appimage/src/OpenWareUnsearchable" "${APPDIR}/usr/bin/"
cp "${HERE}/resources/com.openware.Unsearchable.desktop" "${APPDIR}/usr/share/applications/"
cp "${HERE}/icons/com.openware.Unsearchable.svg" "${APPDIR}/usr/share/icons/hicolor/scalable/apps/"

"${LINUXDEPLOYQT}" "${APPDIR}/usr/bin/OpenWareUnsearchable" \
    -appimage -qmake="$(command -v qmake6)" -unsupported-allow-new-glibc

echo "Done: ${HERE}/OpenWareUnsearchable-x86_64.AppImage"
