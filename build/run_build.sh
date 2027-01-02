#!/usr/bin/env bash
# Orchestrates the full Coustom OS Phase 1 build: rootfs -> chroot config -> ISO.
# Usage: sudo ./run_build.sh [--probe]   (--probe = boot-test image, never ship it)

set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "${SCRIPT_DIR}/00_config.sh"

probe=0
case "${1:-}" in
    "") ;;
    --probe) probe=1 ;;
    *) echo "usage: $0 [--probe]" >&2; exit 2 ;;
esac
require_root
mkdir -p "${LOG_DIR}"
log INFO "=== Coustom OS build starting: ${OS_NAME} ${OS_VERSION} ==="

"${SCRIPT_DIR}/01_bootstrap_rootfs.sh"
"${SCRIPT_DIR}/02_chroot_setup.sh"
"${SCRIPT_DIR}/05_install_blood.sh"
"${SCRIPT_DIR}/06_build_ui.sh"
"${SCRIPT_DIR}/04_optimize.sh"
PROBE_TOOL="${SCRIPT_DIR}/../tools/boot-test/install_probe.sh"
# Always strip first so a release build cannot inherit an earlier probe.
bash "${PROBE_TOOL}" --remove "${ROOTFS_DIR}"
if ((probe)); then bash "${PROBE_TOOL}" "${ROOTFS_DIR}"; fi
"${SCRIPT_DIR}/03_build_iso.sh"

log INFO "=== Build finished. ISO at ${OUTPUT_DIR} ==="
