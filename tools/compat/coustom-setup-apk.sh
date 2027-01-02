#!/usr/bin/env bash
# One-time opt-in Android image setup for Waydroid (vanilla FOSS, no GAPPS/telemetry).

set -euo pipefail

if ! command -v waydroid >/dev/null 2>&1; then
    echo "ERROR: waydroid is not installed. Rebuild with WITH_APK=1 or install from trixie-backports." >&2
    exit 1
fi

if [[ -f /var/lib/waydroid/images/system.img ]]; then
    echo "Waydroid Android image is already initialized."
    exit 0
fi

echo "=== Coustom OS — Android Runtime Setup (Waydroid, VANILLA / no Google apps) ==="
echo "This downloads the ~800 MiB FOSS LineageOS system image once."
echo "Note: requires kernel binder support (binder_linux) and works best on real GPUs or VirGL."
echo

if [[ "${EUID}" -ne 0 ]]; then
    exec sudo /usr/local/bin/coustom-setup-apk
fi

modprobe binder_linux devices="binder,hwbinder,vndbinder" >/dev/null 2>&1 || true
waydroid init -s VANILLA
systemctl enable --now waydroid-container >/dev/null 2>&1 || true
echo
echo "Setup complete! You can now double-click or run any .apk directly."
