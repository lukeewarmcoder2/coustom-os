#!/usr/bin/env bash
# Stage 5 - Install the pinned Blood toolchain into the rootfs and build the
# Blood tools shipped with Coustom OS. Runs after stage 2, before stage 3.

set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "${SCRIPT_DIR}/00_config.sh"

require_root

[[ -x ${ROOTFS_DIR}/usr/bin/env ]] || { log ERROR "No rootfs at ${ROOTFS_DIR}"; exit 1; }

PREFIX="${ROOTFS_DIR}/opt/blood"
TOOL="${ROOTFS_DIR}/usr/local/bin/coustom-info"
LINKS=("${ROOTFS_DIR}/usr/local/bin/blood" "${ROOTFS_DIR}/usr/local/bin/clang")

# Always strip first so a cached rootfs cannot keep a stale toolchain.
rm -rf -- "${PREFIX}"
rm -f -- "${TOOL}" "${LINKS[@]}"
if [[ $WITH_BLOOD != 1 ]]; then
    log INFO "WITH_BLOOD=${WITH_BLOOD}: Blood left out of the image."
    exit 0
fi

require_cmd chroot curl sha256sum tar
[[ -x ${ROOTFS_DIR}/usr/bin/clang-16 ]] || { log ERROR "clang-16 missing: re-run stage 2 with WITH_BLOOD=1"; exit 1; }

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

# --- Fetch (once) and verify (every time) --------------------------------------
ARCHIVE="blood-${BLOOD_VERSION}-linux-x86_64.tar.gz"
CACHED="${CACHE_DIR}/${ARCHIVE}"
verified() { echo "${BLOOD_SHA256}  $1" | sha256sum -c --status; }

install -d -m 0755 "${CACHE_DIR}"
if [[ -f ${CACHED} ]] && verified "${CACHED}"; then
    log INFO "Using cached ${ARCHIVE}."
else
    log INFO "Downloading ${ARCHIVE}..."
    curl --proto '=https' --tlsv1.2 -fsSL --retry 3 -o "${CACHED}.part" \
        "https://github.com/anomalyco/blood/releases/download/v${BLOOD_VERSION}/${ARCHIVE}"
    verified "${CACHED}.part" || { log ERROR "Checksum mismatch for ${ARCHIVE}"; exit 1; }
    mv -f -- "${CACHED}.part" "${CACHED}"
fi

install -d -m 0755 "${PREFIX}" "${ROOTFS_DIR}/usr/local/bin"
tar -xzf "${CACHED}" -C "${PREFIX}" --no-same-owner
chmod 0755 "${PREFIX}"
ln -s /opt/blood/blood "${ROOTFS_DIR}/usr/local/bin/blood"
ln -s /usr/bin/clang-16 "${ROOTFS_DIR}/usr/local/bin/clang"

# --- Build coustom-info inside the target (its glibc, its clang) ---------------
# Private /dev, as in stage 2: never expose the host's device nodes.
mount -t tmpfs -o mode=0755,nosuid tmpfs "${ROOTFS_DIR}/dev"
for node in "null 1 3" "zero 1 5" "urandom 1 9"; do
    read -r dev major minor <<<"${node}"
    mknod -m 666 "${ROOTFS_DIR}/dev/${dev}" c "${major}" "${minor}"
done
mount -t proc proc "${ROOTFS_DIR}/proc"

BUILD_DIR="$(mktemp -d "${ROOTFS_DIR}/tmp/blood-build.XXXXXX")"
cp -a "${SCRIPT_DIR}/../blood/sysinfo" "${BUILD_DIR}/src"
inner="/tmp/${BUILD_DIR##*/}"

log INFO "Testing and building coustom-info..."
# BLOOD_CPU=generic keeps the shipped binary usable on pre-Haswell hardware.
chroot "${ROOTFS_DIR}" /usr/bin/env -i \
    PATH=/usr/local/bin:/usr/bin:/bin HOME="${inner}" BLOOD_CPU=generic \
    /bin/sh -c 'cd -- "$1/src" && blood test . && blood build sysinfo.main -o "$1/coustom-info"' \
    sh "${inner}" 2>&1 | tee -a "${LOG_DIR}/blood.log"

install -m 0755 "${BUILD_DIR}/coustom-info" "${TOOL}"
log INFO "Blood ${BLOOD_VERSION} installed; coustom-info built."
