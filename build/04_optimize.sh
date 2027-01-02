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
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin

echo "[optimize] Removing orphaned packages..."
apt-get autoremove --purge -y 2>/dev/null || true

echo "[optimize] Cleaning apt caches..."
apt-get clean
rm -rf /var/cache/apt/archives/* /var/lib/apt/lists/*

echo "[optimize] Removing Python __pycache__ directories..."
find /opt/coustom-os -name "__pycache__" -type d -exec rm -rf {} + 2>/dev/null || true
find /usr/lib/python3* -name "__pycache__" -type d -exec rm -rf {} + 2>/dev/null || true

echo "[optimize] Preventing future doc/man/locale bloat in dpkg..."
mkdir -p /etc/dpkg/dpkg.cfg.d
cat > /etc/dpkg/dpkg.cfg.d/no-docs <<'DPKG_EOF'
path-exclude=/usr/share/doc/*
path-exclude=/usr/share/man/*
path-exclude=/usr/share/info/*
path-exclude=/usr/share/lintian/*
path-exclude=/usr/share/locale/*
path-include=/usr/share/locale/en*
path-include=/usr/share/locale/locale.alias
DPKG_EOF

echo "[optimize] Removing docs, man pages, info files, and extra locales..."
rm -rf /usr/share/doc/* /usr/share/man/* /usr/share/info/* /usr/share/lintian/*
if [[ -d /usr/share/locale ]]; then
    find /usr/share/locale -mindepth 1 -maxdepth 1 \
        ! -name 'C' ! -name 'en' ! -name 'en_*' ! -name 'locale.alias' \
        -exec rm -rf {} + 2>/dev/null || true
fi

echo "[optimize] Disabling heavy APK/LXC daemons at boot (started on demand by coustom-run-apk)..."
for unit in waydroid-container.service lxc.service lxc-net.service lxc-monitord.service; do
    rm -f "/etc/systemd/system/multi-user.target.wants/${unit}"
    systemctl disable "${unit}" 2>/dev/null || true
done

echo "[optimize] Prebuilding ld.so.cache..."
ldconfig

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

# Keep updated coustom-run-apk synced without requiring a full Stage 2 rebuild.
RUN_APK_SRC="${SCRIPT_DIR}/../tools/compat/coustom-run-apk.sh"
if [[ -f "${RUN_APK_SRC}" ]]; then
    install -d -m 0755 "${ROOTFS_DIR}/usr/local/bin"
    install -m 0755 "${RUN_APK_SRC}" "${ROOTFS_DIR}/usr/local/bin/coustom-run-apk"
fi

# Strip only our built ELF binaries from the host (never touch /usr/bin or /usr/lib
# inside the running chroot: Debian already strips them, and overwriting ld-linux
# or libc in-place triggers SIGBUS).
if command -v strip >/dev/null 2>&1; then
    log INFO "Stripping Coustom OS ELF binaries from host..."
    for f in "${ROOTFS_DIR}"/usr/local/bin/coustom-* "${ROOTFS_DIR}"/usr/local/sbin/coustom-*; do
        [[ -f "$f" && ! -L "$f" ]] || continue
        magic="$(head -c 4 "$f" | od -An -tx1 | tr -d ' \n')"
        [[ "$magic" == "7f454c46" ]] && strip --strip-unneeded "$f" || true
    done
fi

# Mark /etc and /var newer than /usr so ldconfig.service skips on boot (re-runs after apt upgrades).
touch "${ROOTFS_DIR}/etc/.updated" "${ROOTFS_DIR}/var/.updated"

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
