#!/usr/bin/env bash
# Shared configuration for Coustom OS build pipeline.
# Sourced by every stage script — do not execute directly.

set -euo pipefail

# --- Distro identity ---
export OS_NAME="CoustomOS"
export OS_CODENAME="phase1"
export OS_VERSION="0.1.0"

# --- Build environment ---
export ARCH="amd64"
export DEBIAN_RELEASE="trixie"
export DEBIAN_MIRROR="http://deb.debian.org/debian"

# Fixed path: $HOME under sudo varies by distro.
export BUILD_ROOT="${BUILD_ROOT:-/var/lib/coustom-os-build}"
export ROOTFS_DIR="${BUILD_ROOT}/rootfs"
export ISO_STAGING_DIR="${BUILD_ROOT}/iso"
export OUTPUT_DIR="${BUILD_ROOT}/output"
export LOG_DIR="${BUILD_ROOT}/logs"
export CACHE_DIR="${BUILD_ROOT}/cache"

# FAST_BUILD=1: much quicker zstd compression, bigger ISO. For test builds.
export FAST_BUILD="${FAST_BUILD:-0}"

# --- Package sets (single source of truth for stage 2) ---
# --no-install-recommends is used, so runtime needs must be listed explicitly.
export BASE_PACKAGES="linux-image-${ARCH} live-boot procps systemd-sysv libpam-systemd dbus-user-session udev sudo network-manager wpasupplicant ca-certificates openssh-client zstd earlyoom libmimalloc3"
# From Debian's non-free-firmware component; covers common Wi-Fi/GPU hardware.
export FIRMWARE_PACKAGES="firmware-linux-free firmware-linux-nonfree firmware-misc-nonfree firmware-iwlwifi firmware-realtek firmware-atheros firmware-brcm80211 firmware-amd-graphics"
export DISPLAY_PACKAGES="xserver-xorg xinit x11-xserver-utils libgl1-mesa-dri openbox picom alsa-utils fonts-dejavu-core xdg-utils"
export PYTHON_PACKAGES="python3 python3-pyqt6 python3-xlib"
export PYTHON_MINIMAL_PACKAGES="python3"
export APP_PACKAGES="lxterminal mousepad falkon mpv libnotify-bin"
export INSTALLER_PACKAGES="parted dosfstools squashfs-tools grub-pc-bin grub-efi-amd64-bin grub2-common efibootmgr cryptsetup cryptsetup-initramfs"

# --- Seamless .exe (64-bit Wine) & .apk (Waydroid + nested Weston) support ---
export WITH_WINE="${WITH_WINE:-1}"
export WINE_PACKAGES="wine wine64"
export WITH_APK="${WITH_APK:-1}"
export APK_PACKAGES="weston"

# --- Blood toolchain (WITH_BLOOD=0 to leave it out) ---
# Pre-alpha upstream: the version and archive hash are pinned on purpose.
# The toolchain needs x86-64-v3 (Haswell/Zen); all shipped Blood helpers are built generic.
export WITH_BLOOD="${WITH_BLOOD:-1}"

# --- Desktop shell (UI_SHELL=cpp for C++20/Qt6 shell, or python for de/session.py) ---
export UI_SHELL="${UI_SHELL:-cpp}"
export UI_BUILD_PACKAGES="g++ make pkg-config qt6-base-dev libx11-dev"
export BLOOD_VERSION="0.0.26"
export BLOOD_SHA256="48d8559540831112ae35d5699db990eec5176566eee8e3ac29505fd34e62c1e6"
# Pulls in libc6-dev and binutils as hard dependencies (Trixie ships clang-19; Blood needs 16+).
export BLOOD_PACKAGES="clang-19"

log() {
    local level="$1"; shift
    mkdir -p "${LOG_DIR}"
    printf '[%s] [%s] %s\n' "$(date '+%H:%M:%S')" "$level" "$*" | tee -a "${LOG_DIR}/build.log"
}

require_root() {
    if [[ "${EUID}" -ne 0 ]]; then
        echo "ERROR: $(basename "$0") must be run as root (debootstrap/chroot require it)." >&2
        exit 1
    fi
}

require_cmd() {
    for cmd in "$@"; do
        command -v "$cmd" >/dev/null 2>&1 || { echo "ERROR: required command '$cmd' not found. Install it before continuing." >&2; exit 1; }
    done
}
