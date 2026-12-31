#!/usr/bin/env bash
# OpenWare installer — installs the latest released AppImages for one or
# more OpenWare applications into your user account (no root required).
#
# Install everything:
#   curl -fsSL https://raw.githubusercontent.com/bash-zip/openware/main/install.sh | bash
#
# Install specific apps only:
#   bash install.sh Squash Imager
#
# Uninstall:
#   bash install.sh --uninstall [App ...]
#
# Apps are updated by simply running the installer again.
# SPDX-License-Identifier: MIT
set -euo pipefail

REPO="bash-zip/openware"
BIN_DIR="${HOME}/.local/bin"
DESKTOP_DIR="${HOME}/.local/share/applications"
ICON_DIR="${HOME}/.local/share/icons/hicolor/scalable/apps"

# App name (repo directory) -> AppImage binary name
declare -A APPS=(
  [Macro]=OpenWareMacro
  [DirectStats]=OpenWareDirectStats
  [Unsearchable]=OpenWareUnsearchable
  [AutoClicker]=OpenWareAutoClicker
  [Hashographic]=OpenWareHashographic
  [Squash]=OpenWareSquash
  [Imager]=OpenWareImager
  [Infinitty]=Infinitty
)

need() {
  command -v "$1" >/dev/null 2>&1 || {
    echo "Error: '$1' is required but not installed." >&2
    exit 1
  }
}
need curl
need grep

# --- resolve latest release tag ------------------------------------------
resolve_tag() {
  curl -fsSL "https://api.github.com/repos/${REPO}/releases/latest" \
    | grep -o '"tag_name": *"[^"]*"' | head -1 | cut -d'"' -f4
}

# --- uninstall ------------------------------------------------------------
uninstall() {
  local removed=0
  for app in "${@:-${!APPS[@]}}"; do
    local bin="${APPS[${app}]:-}"
    [ -z "${bin}" ] && { echo "Unknown app: ${app}" >&2; continue; }
    rm -f "${BIN_DIR}/${bin}"
    rm -f "${DESKTOP_DIR}/com.openware.${app}.desktop"
    rm -f "${ICON_DIR}/com.openware.${app}.svg"
    echo "Removed: ${app}"
    removed=$((removed + 1))
  done
  [ "${removed}" -gt 0 ] && \
    echo "Done. (No root was needed; everything lived in your home directory.)"
}

# --- install ---------------------------------------------------------------
install_app() {
  local app="$1" tag="$2"
  local bin="${APPS[${app}]:-}"
  [ -z "${bin}" ] && { echo "Unknown app: ${app}" >&2; return 1; }

  local base="https://github.com/${REPO}/releases/download/${tag}"
  local raw="https://raw.githubusercontent.com/${REPO}/${tag}"

  echo "Installing ${app} (${tag})…"
  mkdir -p "${BIN_DIR}" "${DESKTOP_DIR}" "${ICON_DIR}"

  # Application bundle.
  curl -fL --retry 3 -o "${BIN_DIR}/${bin}" \
    "${base}/${bin}-x86_64.AppImage"
  chmod +x "${BIN_DIR}/${bin}"

  # Icon + menu entry.
  curl -fsSL --retry 3 -o "${ICON_DIR}/com.openware.${app}.svg" \
    "${raw}/${app}/icons/com.openware.${app}.svg" || true
  local display_name="OpenWare ${app}"
  local comment_line=""
  local categories="Utility;"
  if [ "${app}" = "Infinitty" ]; then
    display_name="Infinitty"
    comment_line="Comment=GPU-accelerated tabbed terminal emulator"
    categories="System;TerminalEmulator;"
  fi
  {
    echo "[Desktop Entry]"
    echo "Type=Application"
    echo "Name=${display_name}"
    if [ -n "${comment_line}" ]; then echo "${comment_line}"; fi
    echo "Exec=${BIN_DIR}/${bin}"
    echo "Icon=com.openware.${app}"
    echo "Categories=${categories}"
    echo "Terminal=false"
    echo "StartupNotify=true"
  } > "${DESKTOP_DIR}/com.openware.${app}.desktop"
  echo "  -> installed: ${BIN_DIR}/${bin}"
}

main() {
  if [ "${1:-}" = "--uninstall" ]; then
    shift
    uninstall "$@"
    return
  fi

  local tag
  tag="$(resolve_tag)"
  if [ -z "${tag}" ]; then
    echo "Error: could not determine the latest release (no releases published yet?)" >&2
    exit 1
  fi

  local requested=("$@")
  [ "${#requested[@]}" -eq 0 ] && requested=("${!APPS[@]}")

  echo "OpenWare installer — ${tag}"
  for app in "${requested[@]}"; do
    install_app "${app}" "${tag}"
  done
  echo
  echo "All done. Applications appear in your menu; launchers are in ${BIN_DIR}."
  echo "Tip: re-run this installer any time to update."
}

main "$@"
