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
CONFIG_DIR="${XDG_CONFIG_HOME:-${HOME}/.config}"
INFINITTY_ENTRY="com.openware.Infinitty.desktop"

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

refresh_desktop_database() {
  command -v update-desktop-database >/dev/null 2>&1 || return 0
  update-desktop-database "${DESKTOP_DIR}" >/dev/null 2>&1 || true
}

# Remove Infinitty from xdg-terminal-exec preference lists so an uninstalled
# entry cannot stay selected as the default terminal.
remove_terminal_list_entry() {
  local file tmp
  for file in "${CONFIG_DIR}/xdg-terminals.list" "${CONFIG_DIR}"/*-xdg-terminals.list; do
    [ -f "${file}" ] || continue
    grep -qxF "${INFINITTY_ENTRY}" "${file}" 2>/dev/null || continue
    tmp="${file}.tmp.$$"
    grep -vxF "${INFINITTY_ENTRY}" "${file}" > "${tmp}" || true
    mv "${tmp}" "${file}"
  done
}

# Put Infinitty first in the xdg-terminal-exec preference list while keeping
# any existing (lower priority) entries intact.
set_default_terminal() {
  if [ ! -f "${DESKTOP_DIR}/${INFINITTY_ENTRY}" ] && \
     [ ! -f "/usr/share/applications/${INFINITTY_ENTRY}" ]; then
    echo "Error: Infinitty is not installed yet. Run 'bash install.sh Infinitty' first." >&2
    exit 1
  fi
  local list="${CONFIG_DIR}/xdg-terminals.list"
  local tmp="${list}.tmp.$$"
  mkdir -p "${CONFIG_DIR}"
  {
    echo "${INFINITTY_ENTRY}"
    if [ -f "${list}" ]; then
      grep -vxF "${INFINITTY_ENTRY}" "${list}" || true
    fi
  } > "${tmp}"
  mv "${tmp}" "${list}"
  echo "Infinitty is now the preferred terminal for xdg-terminal-exec (${list})."
  echo "Tip: most desktop environments also let you choose it under Settings -> Default Applications."
}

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
    if [ "${app}" = "Infinitty" ]; then
      remove_terminal_list_entry
    fi
    echo "Removed: ${app}"
    removed=$((removed + 1))
  done
  refresh_desktop_database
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
  local generic_name=""
  local comment_line=""
  local categories="Utility;"
  local keywords=""
  if [ "${app}" = "Infinitty" ]; then
    display_name="Infinitty"
    generic_name="Terminal Emulator"
    comment_line="Comment=GPU-accelerated tabbed terminal emulator"
    categories="System;TerminalEmulator;"
    keywords="Keywords=terminal;console;shell;prompt;command;tabs;gpu;vulkan;rust;"
  fi
  {
    echo "[Desktop Entry]"
    echo "Type=Application"
    echo "Name=${display_name}"
    if [ -n "${generic_name}" ]; then echo "GenericName=${generic_name}"; fi
    if [ -n "${comment_line}" ]; then echo "${comment_line}"; fi
    echo "Exec=${BIN_DIR}/${bin}"
    if [ "${app}" = "Infinitty" ]; then echo "TryExec=${BIN_DIR}/${bin}"; fi
    echo "Icon=com.openware.${app}"
    echo "Categories=${categories}"
    if [ -n "${keywords}" ]; then echo "${keywords}"; fi
    echo "Terminal=false"
    echo "StartupNotify=true"
    if [ "${app}" = "Infinitty" ]; then
      echo "StartupWMClass=com.openware.Infinitty"
      echo "X-TerminalArgExec=-e"
      echo "X-TerminalArgDir=--working-directory="
      echo "X-TerminalArgTitle=--title="
      echo "X-TerminalArgHold=--hold"
      echo "X-TerminalArgAppId=--app-id="
    fi
  } > "${DESKTOP_DIR}/com.openware.${app}.desktop"
  refresh_desktop_database
  echo "  -> installed: ${BIN_DIR}/${bin}"
}

main() {
  if [ "${1:-}" = "--uninstall" ]; then
    shift
    uninstall "$@"
    return
  fi
  if [ "${1:-}" = "--set-default-terminal" ]; then
    set_default_terminal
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
  case ":${PATH}:" in
    *":${BIN_DIR}:"*) ;;
    *) echo "Note: ${BIN_DIR} is not on your PATH; add it to run apps such as 'Infinitty' from a shell." ;;
  esac
  case " ${requested[*]} " in
    *" Infinitty "*) echo "Tip: run 'bash install.sh --set-default-terminal' to make Infinitty your preferred terminal." ;;
  esac
  if command -v ldconfig >/dev/null 2>&1 && ! ldconfig -p 2>/dev/null | grep -F 'libfuse.so.2' >/dev/null; then
    echo "Note: AppImages need FUSE 2 to run directly (package 'fuse2' on Arch,"
    echo "      'libfuse2'/'libfuse2t64' on Debian/Ubuntu). Without FUSE, run"
    echo "      with APPIMAGE_EXTRACT_AND_RUN=1 or use a native package."
  fi
  echo "Tip: re-run this installer any time to update."
}

main "$@"
