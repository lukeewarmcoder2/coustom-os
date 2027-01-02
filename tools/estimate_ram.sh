#!/usr/bin/env bash
# -----------------------------------------------------------------------
# Coustom OS — Build-Time RAM Estimator
#
# Runs on the build host against the rootfs to produce a rough idle RAM
# estimate.  This is NOT a substitute for profile_ram.sh (which runs on
# real/virtual hardware), but catches obvious regressions before the
# slow ISO build.
#
# Usage:  sudo ./estimate_ram.sh [ROOTFS_DIR]
# -----------------------------------------------------------------------

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

# Try to source build config for ROOTFS_DIR default
if [[ -f "${SCRIPT_DIR}/../build/00_config.sh" ]]; then
    source "${SCRIPT_DIR}/../build/00_config.sh"
fi

ROOTFS="${1:-${ROOTFS_DIR:-}}"
if [[ -z "$ROOTFS" || ! -d "$ROOTFS" ]]; then
    echo "Usage: $0 [ROOTFS_DIR]"
    echo "  ROOTFS_DIR defaults to \$BUILD_ROOT/rootfs if 00_config.sh is available."
    exit 1
fi

TARGET_MB=500

# --- Colour helpers ---
RED='\033[0;31m'
YELLOW='\033[0;33m'
GREEN='\033[0;32m'
BOLD='\033[1m'
RESET='\033[0m'

echo -e "${BOLD}=== Coustom OS Build-Time RAM Estimator ===${RESET}"
echo -e "  Rootfs: ${ROOTFS}"
echo ""

# -----------------------------------------------------------------------
# 1. Kernel baseline estimate
# -----------------------------------------------------------------------
# A typical Debian trixie kernel + initrd + basic kernel structures uses
# ~40-80 MB.  We use 60 MB as a midpoint estimate.
KERNEL_MB=60
echo -e "  Kernel baseline (estimate):         ${KERNEL_MB} MB"

# -----------------------------------------------------------------------
# 2. Systemd + core services
# -----------------------------------------------------------------------
# Count enabled units as a proxy for service load.
enabled_units=$(find "${ROOTFS}/etc/systemd/system" -name "*.service" -o -name "*.wants" 2>/dev/null | wc -l)
# Each service averages ~1-3 MB PSS.  Systemd itself is ~10 MB.
SYSTEMD_MB=$(( 10 + enabled_units * 2 ))
echo -e "  Systemd + ${enabled_units} enabled units:        ${SYSTEMD_MB} MB"

# -----------------------------------------------------------------------
# 3. X11 + Openbox
# -----------------------------------------------------------------------
# Xorg typically uses 20-40 MB, Openbox ~5 MB.
XORG_MB=30
OPENBOX_MB=5
echo -e "  Xorg (estimated):                   ${XORG_MB} MB"
echo -e "  Openbox (estimated):                ${OPENBOX_MB} MB"

# -----------------------------------------------------------------------
# 4. Desktop Shell components (native C++20/Qt6 vs legacy Python/PyQt6)
# -----------------------------------------------------------------------
if [[ -x "${ROOTFS}/usr/local/bin/coustom-shell" ]]; then
    SHELL_BASE_MB=22
    DE_EXTRA_MB=0
    echo -e "  Native C++20/Qt6 coustom-shell:     ${SHELL_BASE_MB} MB"
else
    SHELL_BASE_MB=40
    DE_EXTRA_MB=15
    echo -e "  Python3 + PyQt6 base:               ${SHELL_BASE_MB} MB"
    echo -e "  DE components (session/taskbar/etc): ${DE_EXTRA_MB} MB"
fi

# -----------------------------------------------------------------------
# 5. NetworkManager
# -----------------------------------------------------------------------
NM_MB=8
echo -e "  NetworkManager:                     ${NM_MB} MB"

# -----------------------------------------------------------------------
# 6. Journald
# -----------------------------------------------------------------------
# Check if we've configured low-ram journald
if [[ -f "${ROOTFS}/etc/systemd/journald.conf.d/low-ram.conf" ]]; then
    JOURNAL_MB=8
    echo -e "  Journald (low-RAM config):          ${JOURNAL_MB} MB"
else
    JOURNAL_MB=32
    echo -e "  Journald (default — consider tuning): ${YELLOW}${JOURNAL_MB} MB${RESET}"
fi

# -----------------------------------------------------------------------
# 7. ZRAM (if configured, it uses a small amount of RAM for metadata)
# -----------------------------------------------------------------------
ZRAM_MB=0
if [[ -f "${ROOTFS}/etc/default/zramswap" ]]; then
    ZRAM_MB=4
    echo -e "  ZRAM metadata:                      ${ZRAM_MB} MB"
fi

# -----------------------------------------------------------------------
# 8. Buffers / slab / misc kernel overhead
# -----------------------------------------------------------------------
MISC_MB=30
echo -e "  Kernel buffers/slab/misc:           ${MISC_MB} MB"

# -----------------------------------------------------------------------
# Total estimate
# -----------------------------------------------------------------------
TOTAL_MB=$(( KERNEL_MB + SYSTEMD_MB + XORG_MB + OPENBOX_MB + SHELL_BASE_MB + DE_EXTRA_MB + NM_MB + JOURNAL_MB + ZRAM_MB + MISC_MB ))

echo ""
echo -e "${BOLD}=== ESTIMATE ===${RESET}"

if (( TOTAL_MB < 400 )); then
    colour="${GREEN}"
elif (( TOTAL_MB < TARGET_MB )); then
    colour="${YELLOW}"
else
    colour="${RED}"
fi

echo -e "  Estimated idle RAM: ${colour}${BOLD}~${TOTAL_MB} MB${RESET}  /  ${TARGET_MB} MB target"

if (( TOTAL_MB < TARGET_MB )); then
    echo -e "  ${GREEN}${BOLD}✓ Looks good${RESET} — estimated under the ${TARGET_MB} MB target"
    echo -e "  Headroom: ~$(( TARGET_MB - TOTAL_MB )) MB"
else
    echo -e "  ${RED}${BOLD}⚠ Warning${RESET} — estimated to exceed the ${TARGET_MB} MB target by ~$(( TOTAL_MB - TARGET_MB )) MB"
    echo -e "  Consider further optimizations."
fi

# -----------------------------------------------------------------------
# Optimization checks
# -----------------------------------------------------------------------
echo ""
echo -e "${BOLD}=== Optimization Checklist ===${RESET}"

check_item() {
    local label="$1" condition="$2"
    if eval "$condition"; then
        echo -e "  ${GREEN}✓${RESET} ${label}"
    else
        echo -e "  ${YELLOW}○${RESET} ${label} — not yet applied"
    fi
}

check_item "Journald volatile + capped" "[[ -f '${ROOTFS}/etc/systemd/journald.conf.d/low-ram.conf' ]]"
check_item "Man pages stripped" "[[ ! -d '${ROOTFS}/usr/share/man/man1' || -z \"\$(ls -A '${ROOTFS}/usr/share/man/man1' 2>/dev/null)\" ]]"
check_item "Doc files stripped" "[[ ! -d '${ROOTFS}/usr/share/doc/bash' ]]"
check_item "dpkg no-docs config" "[[ -f '${ROOTFS}/etc/dpkg/dpkg.cfg.d/no-docs' ]]"
check_item "ZRAM swap configured" "[[ -f '${ROOTFS}/etc/default/zramswap' ]]"
check_item "Low-RAM sysctl configured" "[[ -f '${ROOTFS}/etc/sysctl.d/90-coustom-lowram.conf' ]]"
check_item "apt caches cleaned" "[[ -z \"\$(ls -A '${ROOTFS}/var/cache/apt/archives/' 2>/dev/null | grep -v partial)\" ]]"
check_item "Python __pycache__ cleaned" "[[ -z \"\$(find '${ROOTFS}/opt/coustom-os/de' -name '__pycache__' 2>/dev/null)\" ]]"

echo ""
