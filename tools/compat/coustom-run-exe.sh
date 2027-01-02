#!/usr/bin/env bash
# Transparent Windows (.exe / .msi) runner via 64-bit Wine.
# Keeps an isolated prefix with Mono/Gecko auto-downloads and debug noise off.

set -euo pipefail

if [[ $# -lt 1 || -z "${1:-}" ]]; then
    echo "usage: coustom-run-exe <file.exe|file.msi> [args...]" >&2
    exit 2
fi

TARGET="$1"
shift

if [[ ! -f "${TARGET}" ]]; then
    command -v notify-send >/dev/null 2>&1 && notify-send "Windows Runner" "File not found: ${TARGET}" || true
    echo "ERROR: file not found: ${TARGET}" >&2
    exit 1
fi

WINE_BIN="$(command -v wine64 || command -v wine || true)"
if [[ -z "${WINE_BIN}" ]]; then
    command -v notify-send >/dev/null 2>&1 && notify-send "Windows Runner" "Wine is not installed on this image." || true
    echo "ERROR: wine64/wine not installed." >&2
    exit 1
fi

ABS_TARGET="$(realpath -- "${TARGET}")"
TARGET_DIR="$(dirname -- "${ABS_TARGET}")"
export WINEPREFIX="${XDG_DATA_HOME:-${HOME}/.local/share}/coustom-wine"
export WINEARCH="win64"
export WINEDLLOVERRIDES="mscoree,mshtml="
export WINEDEBUG="-all"

mkdir -p "${WINEPREFIX}"
cd -- "${TARGET_DIR}"

case "${ABS_TARGET,,}" in
    *.msi) exec "${WINE_BIN}" msiexec /i "${ABS_TARGET}" "$@" ;;
    *)     exec "${WINE_BIN}" "${ABS_TARGET}" "$@" ;;
esac
