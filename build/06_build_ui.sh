#!/usr/bin/env bash
# Stage 6 — Compile the native C++20 / Qt6 shell and app suite (`ui/`) inside
# the target rootfs (matching Trixie's glibc, Qt 6.8, and libX11) and install
# binaries + .desktop entries. Runs after stage 5, before stage 3.

set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "${SCRIPT_DIR}/00_config.sh"

require_root

[[ -x ${ROOTFS_DIR}/usr/bin/env ]] || { log ERROR "No rootfs at ${ROOTFS_DIR}"; exit 1; }

UI_BINS=(coustom-shell coustom-files coustom-settings coustom-monitor coustom-notes coustom-music coustom-viewer coustom-installer coustom-calc coustom-about coustom-lock)
for b in "${UI_BINS[@]}"; do
    rm -f -- "${ROOTFS_DIR}/usr/local/bin/${b}"
done

if [[ $UI_SHELL != cpp ]]; then
    log INFO "UI_SHELL=${UI_SHELL}: skipping C++20/Qt6 shell & apps build (using de/session.py)."
    exit 0
fi

require_cmd chroot
[[ -x ${ROOTFS_DIR}/usr/bin/g++ ]] || { log ERROR "g++ missing in rootfs: re-run stage 2 with UI_SHELL=cpp"; exit 1; }
[[ -x ${ROOTFS_DIR}/usr/bin/pkg-config ]] || { log ERROR "pkg-config missing in rootfs: re-run stage 2 with UI_SHELL=cpp"; exit 1; }

UI_SRC="${SCRIPT_DIR}/../ui"
[[ -f ${UI_SRC}/Makefile ]] || { log ERROR "ui/Makefile not found at ${UI_SRC}"; exit 1; }

BUILD_DIR=""
cleanup() {
    local ec=$?
    for mnt in dev proc; do
        if mountpoint -q "${ROOTFS_DIR}/${mnt}"; then umount -lf "${ROOTFS_DIR}/${mnt}" || true; fi
    done
    [[ -z $BUILD_DIR ]] || rm -rf -- "${BUILD_DIR}"
    exit "${ec}"
}
trap cleanup EXIT

mount -t tmpfs -o mode=0755,nosuid tmpfs "${ROOTFS_DIR}/dev"
for node in "null 1 3" "zero 1 5" "urandom 1 9"; do
    read -r dev major minor <<<"${node}"
    mknod -m 666 "${ROOTFS_DIR}/dev/${dev}" c "${major}" "${minor}"
done
mount -t proc proc "${ROOTFS_DIR}/proc"

BUILD_DIR="$(mktemp -d "${ROOTFS_DIR}/tmp/ui-build.XXXXXX")"
cp -a "${UI_SRC}/Makefile" "${UI_SRC}/src" "${BUILD_DIR}/"
inner="/tmp/${BUILD_DIR##*/}"

log INFO "Building C++20/Qt6 coustom-shell + native app suite inside rootfs..."
chroot "${ROOTFS_DIR}" /usr/bin/env -i \
    PATH=/usr/local/bin:/usr/bin:/bin HOME="${inner}" \
    /bin/sh -c 'cd -- "$1" && make clean && make -j"$(nproc)"' \
    sh "${inner}" 2>&1 | tee -a "${LOG_DIR}/ui_build.log"

install -d -m 0755 "${ROOTFS_DIR}/usr/local/bin"
for b in "${UI_BINS[@]}"; do
    out="${BUILD_DIR}/build/${b}"
    [[ -x ${out} ]] || { log ERROR "${b} binary was not produced."; exit 1; }
    if command -v strip >/dev/null 2>&1; then
        strip --strip-unneeded "${out}" || true
    fi
    install -m 0755 "${out}" "${ROOTFS_DIR}/usr/local/bin/${b}"
done

# Install native app .desktop entries and drop old duplicate Python filemanager entry.
if [[ -d "${UI_SRC}/desktop" ]]; then
    mkdir -p "${ROOTFS_DIR}/usr/share/applications"
    rm -f "${ROOTFS_DIR}/usr/share/applications/coustom-os-filemanager.desktop"
    for df in "${UI_SRC}/desktop"/*.desktop; do
        [[ -f "$df" ]] && install -m 0644 "$df" "${ROOTFS_DIR}/usr/share/applications/"
    done
    if [[ -x "${ROOTFS_DIR}/usr/bin/update-desktop-database" ]]; then
        chroot "${ROOTFS_DIR}" /usr/bin/update-desktop-database /usr/share/applications || true
    fi
fi

log INFO "Installed ${#UI_BINS[@]} native C++20/Qt6 binaries + desktop entries."
