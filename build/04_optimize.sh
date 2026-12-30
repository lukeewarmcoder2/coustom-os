#!/usr/bin/env bash
# -----------------------------------------------------------------------
# Stage 4 — Optimization Pass
#
# Runs after chroot setup (stage 2) and before ISO build (stage 3).
# Cleans caches, strips debug symbols, removes __pycache__, and
# optionally compiles the DE with Nuitka.
#
# Usage:
#   sudo ./04_optimize.sh              # standard cleanup
#   sudo ./04_optimize.sh --nuitka     # cleanup + Nuitka compilation
# -----------------------------------------------------------------------

set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "${SCRIPT_DIR}/00_config.sh"

require_root

COMPILE_NUITKA=false
for arg in "$@"; do
    [[ "$arg" == "--nuitka" ]] && COMPILE_NUITKA=true
done

INNER_SCRIPT="/tmp/.optimize_inner.sh"

# --- Mount chroot filesystems (needed for apt operations) ---
cleanup() {
    local ec=$?
    log INFO "Tearing down optimization chroot mounts..."
    for mnt in dev/pts dev proc sys; do
        mountpoint -q "${ROOTFS_DIR}/${mnt}" 2>/dev/null && umount -lf "${ROOTFS_DIR}/${mnt}" || true
    done
    exit "${ec}"
}
trap cleanup EXIT

log INFO "Mounting virtual filesystems for optimization pass..."
# Private /dev: package scripts chown/chgrp device nodes, so binding the
# host's /dev would let them change permissions on the build machine.
mount -t tmpfs -o mode=0755,nosuid tmpfs "${ROOTFS_DIR}/dev"
for node in "null 1 3" "zero 1 5" "full 1 7" "random 1 8" "urandom 1 9" "tty 5 0"; do
    read -r dev major minor <<<"${node}"
    mknod -m 666 "${ROOTFS_DIR}/dev/${dev}" c "${major}" "${minor}"
done
mkdir "${ROOTFS_DIR}/dev/pts" "${ROOTFS_DIR}/dev/shm"
mount -t devpts -o newinstance,ptmxmode=0666,mode=0620,gid=5 devpts "${ROOTFS_DIR}/dev/pts"
ln -s pts/ptmx "${ROOTFS_DIR}/dev/ptmx"
ln -s /proc/self/fd "${ROOTFS_DIR}/dev/fd"
ln -s /proc/self/fd/0 "${ROOTFS_DIR}/dev/stdin"
ln -s /proc/self/fd/1 "${ROOTFS_DIR}/dev/stdout"
ln -s /proc/self/fd/2 "${ROOTFS_DIR}/dev/stderr"
mount -t proc proc "${ROOTFS_DIR}/proc"
mount -t sysfs sysfs "${ROOTFS_DIR}/sys"

# -----------------------------------------------------------------------
# Inner chroot script — runs inside the rootfs
# -----------------------------------------------------------------------
cat > "${ROOTFS_DIR}${INNER_SCRIPT}" <<'OPTIMIZE_EOF'
#!/usr/bin/env bash
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive

echo "[optimize] Removing orphaned packages..."
apt-get autoremove --purge -y 2>/dev/null || true

echo "[optimize] Cleaning apt caches..."
apt-get clean
rm -rf /var/cache/apt/archives/* /var/lib/apt/lists/*

echo "[optimize] Removing Python __pycache__ directories..."
find /opt/coustom-os -name "__pycache__" -type d -exec rm -rf {} + 2>/dev/null || true
find /usr/lib/python3* -name "__pycache__" -type d -exec rm -rf {} + 2>/dev/null || true

echo "[optimize] Stripping debug symbols from binaries..."
find /usr/bin /usr/lib -type f -executable -exec strip --strip-unneeded {} 2>/dev/null \; || true

echo "[optimize] Removing leftover temp files..."
rm -rf /tmp/* /var/tmp/*

echo "[optimize] Removing log files from build..."
rm -rf /var/log/*.log /var/log/apt/*

echo "[optimize] Done."
OPTIMIZE_EOF

chmod +x "${ROOTFS_DIR}${INNER_SCRIPT}"

log INFO "Running optimization pass inside chroot..."
chroot "${ROOTFS_DIR}" "${INNER_SCRIPT}" 2>&1 | tee -a "${LOG_DIR}/optimize.log"

rm -f "${ROOTFS_DIR}${INNER_SCRIPT}"

# -----------------------------------------------------------------------
# Optional: Nuitka compilation of the DE
# -----------------------------------------------------------------------
if $COMPILE_NUITKA; then
    COMPILE_SCRIPT="${SCRIPT_DIR}/../tools/compile_de.sh"
    if [[ -f "$COMPILE_SCRIPT" ]]; then
        log INFO "Compiling DE with Nuitka (this will take several minutes)..."
        # Copy the compile script into rootfs and run it
        cp "$COMPILE_SCRIPT" "${ROOTFS_DIR}/tmp/compile_de.sh"
        chmod +x "${ROOTFS_DIR}/tmp/compile_de.sh"
        chroot "${ROOTFS_DIR}" /tmp/compile_de.sh /opt/coustom-os/de \
            2>&1 | tee -a "${LOG_DIR}/nuitka.log"
        rm -f "${ROOTFS_DIR}/tmp/compile_de.sh"
    else
        log WARN "Nuitka compile script not found at ${COMPILE_SCRIPT}, skipping."
    fi
else
    log INFO "Nuitka compilation skipped (pass --nuitka to enable)."
fi

# -----------------------------------------------------------------------
# Build-time RAM estimate (if the tool exists)
# -----------------------------------------------------------------------
ESTIMATOR="${SCRIPT_DIR}/../tools/estimate_ram.sh"
if [[ -f "$ESTIMATOR" ]]; then
    log INFO "Running build-time RAM estimate..."
    bash "$ESTIMATOR" "${ROOTFS_DIR}" 2>&1 | tee -a "${LOG_DIR}/ram_estimate.log"
fi

log INFO "Optimization pass complete."
