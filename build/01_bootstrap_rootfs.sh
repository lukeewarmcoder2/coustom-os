#!/usr/bin/env bash
# Stage 1 — Build the minimal Debian-based root filesystem via debootstrap.
# Ref: coustom-os-knowledge.txt §4 "Rootfs Construction"

set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "${SCRIPT_DIR}/00_config.sh"

require_root
require_cmd debootstrap

# Without the keyring, debootstrap cannot verify what it downloads.
KEYRING=/usr/share/keyrings/debian-archive-keyring.gpg
[[ -f $KEYRING ]] || { echo "ERROR: missing $KEYRING (install debian-archive-keyring)" >&2; exit 1; }

mkdir -p "${ROOTFS_DIR}" "${LOG_DIR}"

if [[ -f "${ROOTFS_DIR}/etc/debian_version" ]]; then
    log INFO "Rootfs already bootstrapped at ${ROOTFS_DIR}, skipping (rm -rf it to force a rebuild)."
    exit 0
fi

log INFO "Bootstrapping ${DEBIAN_RELEASE}/${ARCH} into ${ROOTFS_DIR}..."
debootstrap --arch="${ARCH}" --variant=minbase --keyring="${KEYRING}" \
    "${DEBIAN_RELEASE}" "${ROOTFS_DIR}" "${DEBIAN_MIRROR}" \
    2>&1 | tee -a "${LOG_DIR}/bootstrap.log"

# debootstrap can exit 0 but leave a half-built tree if the mirror drops
# mid-transfer — verify the base actually landed before trusting it.
if [[ ! -x "${ROOTFS_DIR}/bin/bash" ]]; then
    log ERROR "Bootstrap incomplete — /bin/bash missing in rootfs. Check ${LOG_DIR}/bootstrap.log"
    exit 1
fi

log INFO "Rootfs bootstrap complete."
