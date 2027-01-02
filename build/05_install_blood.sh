#!/usr/bin/env bash
# Stage 5 - Install the pinned Blood toolchain into the rootfs and build the
# Blood tools shipped with Coustom OS. Runs after stage 2, before stage 3.

set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "${SCRIPT_DIR}/00_config.sh"

require_root

[[ -x ${ROOTFS_DIR}/usr/bin/env ]] || { log ERROR "No rootfs at ${ROOTFS_DIR}"; exit 1; }

PREFIX="${ROOTFS_DIR}/opt/blood"
LINKS=("${ROOTFS_DIR}/usr/local/bin/blood" "${ROOTFS_DIR}/usr/local/bin/clang")
# Format: "<blood subdir>:<entry>:<installed binary name>"
BLOOD_TOOLS=(
    "sysinfo:sysinfo.main:coustom-info"
    "apps:apps.main:coustom-apps"
    "status:status.main:coustom-status"
    "config:config.main:coustom-config"
    "display:display.main:coustom-display"
    "calc:calc.main:coustom-calc-eval"
    "monitor:monitor.main:coustom-monitor-data"
    "notes:notes.main:coustom-notes-index"
    "files:files.main:coustom-files-list"
    "music:music.main:coustom-music-index"
    "oom:oom.main:coustom-oom"
)

# Always strip first so a cached rootfs cannot keep a stale toolchain or tool.
rm -rf -- "${PREFIX}"
rm -f -- "${LINKS[@]}"
for spec in "${BLOOD_TOOLS[@]}"; do
    IFS=: read -r _subdir _entry bin_name <<<"${spec}"
    rm -f -- "${ROOTFS_DIR}/usr/local/bin/${bin_name}"
done
if [[ $WITH_BLOOD != 1 ]]; then
    log INFO "WITH_BLOOD=${WITH_BLOOD}: Blood left out of the image."
    exit 0
fi

require_cmd chroot curl sha256sum tar
CLANG_BIN=""
for cand in clang-19 clang-18 clang-17 clang-16 clang; do
    if [[ -x "${ROOTFS_DIR}/usr/bin/${cand}" ]]; then
        CLANG_BIN="/usr/bin/${cand}"
        break
    fi
done
[[ -n "${CLANG_BIN}" ]] || { log ERROR "clang (16+) missing: re-run stage 2 with WITH_BLOOD=1"; exit 1; }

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
ln -s "${CLANG_BIN}" "${ROOTFS_DIR}/usr/local/bin/clang"

# --- Build Blood tools inside the target (its glibc, its clang) ----------------
# Private /dev, as in stage 2: never expose the host's device nodes.
mount -t tmpfs -o mode=0755,nosuid tmpfs "${ROOTFS_DIR}/dev"
for node in "null 1 3" "zero 1 5" "urandom 1 9"; do
    read -r dev major minor <<<"${node}"
    mknod -m 666 "${ROOTFS_DIR}/dev/${dev}" c "${major}" "${minor}"
done
mount -t proc proc "${ROOTFS_DIR}/proc"

BUILD_DIR="$(mktemp -d "${ROOTFS_DIR}/tmp/blood-build.XXXXXX")"
inner="/tmp/${BUILD_DIR##*/}"

for spec in "${BLOOD_TOOLS[@]}"; do
    IFS=: read -r subdir entry bin_name <<<"${spec}"
    cp -a "${SCRIPT_DIR}/../blood/${subdir}" "${BUILD_DIR}/${subdir}"

    log INFO "Testing and building ${bin_name} (blood/${subdir})..."
    # BLOOD_CPU=generic keeps shipped binaries usable on pre-Haswell hardware.
    chroot "${ROOTFS_DIR}" /usr/bin/env -i \
        PATH=/usr/local/bin:/usr/bin:/bin HOME="${inner}" BLOOD_CPU=generic \
        /bin/sh -c 'cd -- "$1/$2" && blood test . && blood build "$3" -o "$1/$4"' \
        sh "${inner}" "${subdir}" "${entry}" "${bin_name}" 2>&1 | tee -a "${LOG_DIR}/blood.log"

    install -m 0755 "${BUILD_DIR}/${bin_name}" "${ROOTFS_DIR}/usr/local/bin/${bin_name}"
done

log INFO "Blood ${BLOOD_VERSION} installed; built ${#BLOOD_TOOLS[@]} tool(s)."
