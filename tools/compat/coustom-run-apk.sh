#!/usr/bin/env bash
# Transparent Android (.apk) runner via Waydroid + nested Weston on X11.

set -euo pipefail

if [[ $# -lt 1 || -z "${1:-}" ]]; then
    echo "usage: coustom-run-apk <file.apk>" >&2
    exit 2
fi

TARGET="$1"
if [[ ! -f "${TARGET}" ]]; then
    command -v notify-send >/dev/null 2>&1 && notify-send "Android Runner" "File not found: ${TARGET}" || true
    echo "ERROR: file not found: ${TARGET}" >&2
    exit 1
fi

ABS_TARGET="$(realpath -- "${TARGET}")"

if ! command -v waydroid >/dev/null 2>&1; then
    command -v notify-send >/dev/null 2>&1 && notify-send "Android Runner" "Waydroid is not installed on this image." || true
    echo "ERROR: waydroid not installed." >&2
    exit 1
fi

if [[ ! -f /var/lib/waydroid/images/system.img ]]; then
    command -v notify-send >/dev/null 2>&1 && \
        notify-send "Android Runtime Setup" "Opening one-time FOSS Android image setup (no Google apps)..." || true
    if [[ -n "${DISPLAY:-}" ]] && command -v lxterminal >/dev/null 2>&1; then
        exec lxterminal -e /bin/sh -c '/usr/local/bin/coustom-setup-apk; printf "\nPress Enter to close..."; read -r _'
    fi
    echo "Waydroid not initialized yet. Run: coustom-setup-apk" >&2
    exit 1
fi

# Ensure LXC networking and Waydroid container daemons are active on demand.
if command -v systemctl >/dev/null 2>&1; then
    for unit in lxc-net waydroid-container; do
        if ! systemctl is-active --quiet "${unit}" 2>/dev/null; then
            sudo -n systemctl start "${unit}" >/dev/null 2>&1 || true
        fi
    done
fi

# Start a nested Weston compositor when launched from X11/Openbox.
if [[ -z "${WAYLAND_DISPLAY:-}" ]]; then
    if ! command -v weston >/dev/null 2>&1; then
        command -v notify-send >/dev/null 2>&1 && notify-send "Android Runner" "weston is required on X11." || true
        echo "ERROR: weston not installed." >&2
        exit 1
    fi
    SOCK_NAME="wayland-coustom-android"
    RT_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"
    export WAYLAND_DISPLAY="${SOCK_NAME}"
    if [[ ! -S "${RT_DIR}/${SOCK_NAME}" ]]; then
        weston --socket="${SOCK_NAME}" --width=1024 --height=720 >/dev/null 2>&1 &
        for _i in 1 2 3 4 5 6 7 8 9 10; do
            [[ -S "${RT_DIR}/${SOCK_NAME}" ]] && break
            sleep 0.3
        done
    fi
fi

# Start Waydroid session if not already running.
if ! waydroid status 2>/dev/null | grep -q 'Session:.*RUNNING'; then
    waydroid session start >/dev/null 2>&1 &
    for _i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do
        waydroid status 2>/dev/null | grep -q 'Session:.*RUNNING' && break
        sleep 0.5
    done
fi

if waydroid app install "${ABS_TARGET}"; then
    command -v notify-send >/dev/null 2>&1 && \
        notify-send "Android App Installed" "$(basename -- "${ABS_TARGET}")" || true
    exec waydroid show-full-ui
else
    command -v notify-send >/dev/null 2>&1 && \
        notify-send "Android Install Failed" "$(basename -- "${ABS_TARGET}")" || true
    exit 1
fi
