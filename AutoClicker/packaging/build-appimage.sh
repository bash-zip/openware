#!/usr/bin/env bash
# Build an AppImage for OpenWare AutoClicker.
# Requirements: cmake, ninja, qt6-base-dev, libx11-dev, libxtst-dev,
# linuxdeployqt (https://github.com/probonopd/linuxdeployqt), patchelf.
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
cp "${HERE}/build-appimage/src/OpenWareAutoClicker" "${APPDIR}/usr/bin/"
cp "${HERE}/resources/com.openware.AutoClicker.desktop" "${APPDIR}/usr/share/applications/"
cp "${HERE}/icons/com.openware.AutoClicker.svg" "${APPDIR}/usr/share/icons/hicolor/scalable/apps/"

"${LINUXDEPLOYQT}" "${APPDIR}/usr/bin/OpenWareAutoClicker" \
    -appimage -qmake="$(command -v qmake6)" -unsupported-allow-new-glibc

echo "Done: ${HERE}/OpenWareAutoClicker-x86_64.AppImage"
