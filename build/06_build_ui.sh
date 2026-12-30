#!/usr/bin/env bash
# Stage 6 — Compile the native C++20 / Qt6 shell (`ui/`) inside the target
# rootfs (matching Bookworm's glibc, Qt 6.4, and libX11) and install it to
# /usr/local/bin/coustom-shell. Runs after stage 5, before stage 3.

set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "${SCRIPT_DIR}/00_config.sh"

require_root

[[ -x ${ROOTFS_DIR}/usr/bin/env ]] || { log ERROR "No rootfs at ${ROOTFS_DIR}"; exit 1; }

BIN="${ROOTFS_DIR}/usr/local/bin/coustom-shell"
rm -f -- "${BIN}"

if [[ $UI_SHELL != cpp ]]; then
    log INFO "UI_SHELL=${UI_SHELL}: skipping C++20/Qt6 shell build (using de/session.py)."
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

log INFO "Building C++20/Qt6 coustom-shell inside rootfs..."
chroot "${ROOTFS_DIR}" /usr/bin/env -i \
    PATH=/usr/local/bin:/usr/bin:/bin HOME="${inner}" \
    /bin/sh -c 'cd -- "$1" && make clean && make -j"$(nproc)"' \
    sh "${inner}" 2>&1 | tee -a "${LOG_DIR}/ui_build.log"

[[ -x ${BUILD_DIR}/build/coustom-shell ]] || { log ERROR "coustom-shell binary was not produced."; exit 1; }
if command -v strip >/dev/null 2>&1; then
    strip --strip-unneeded "${BUILD_DIR}/build/coustom-shell" || true
fi

install -d -m 0755 "${ROOTFS_DIR}/usr/local/bin"
install -m 0755 "${BUILD_DIR}/build/coustom-shell" "${BIN}"
log INFO "coustom-shell installed to /usr/local/bin/coustom-shell."
