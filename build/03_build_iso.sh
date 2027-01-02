#!/usr/bin/env bash
# Stage 3 — Compress rootfs with mksquashfs and produce a bootable
# BIOS+UEFI hybrid ISO via GRUB.
# Ref: coustom-os-knowledge.txt §4 "Packaging"

set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "${SCRIPT_DIR}/00_config.sh"

require_root
require_cmd mksquashfs grub-mkrescue xorriso mformat
# grub-mkrescue silently skips a boot mode whose modules are missing.
for platform in i386-pc x86_64-efi; do
    [[ -d /usr/lib/grub/$platform ]] || { log ERROR "Missing GRUB modules: $platform"; exit 1; }
done

mkdir -p "${ISO_STAGING_DIR}/live" "${OUTPUT_DIR}"

log INFO "Squashing rootfs (this can take a few minutes)..."
COMP=(-comp xz -b 1M -Xdict-size 1M -Xbcj x86)
[[ $FAST_BUILD != 1 ]] || COMP=(-comp zstd -Xcompression-level 3)
mksquashfs "${ROOTFS_DIR}" "${ISO_STAGING_DIR}/live/filesystem.squashfs" \
    "${COMP[@]}" -noappend -e boot

log INFO "Copying kernel and initrd for the bootloader..."
KERNEL_IMG=("${ROOTFS_DIR}"/boot/vmlinuz-*)
INITRD_IMG=("${ROOTFS_DIR}"/boot/initrd.img-*)
[[ -e "${KERNEL_IMG[0]}" ]] || { log ERROR "No kernel image found in rootfs/boot. Did stage 2 run?"; exit 1; }
cp "${KERNEL_IMG[0]}" "${ISO_STAGING_DIR}/live/vmlinuz"
cp "${INITRD_IMG[0]}" "${ISO_STAGING_DIR}/live/initrd"

GRUB_CFG="${ISO_STAGING_DIR}/boot/grub/grub.cfg"
mkdir -p "$(dirname "${GRUB_CFG}")"
cat > "${GRUB_CFG}" <<EOF
set timeout=2
set default=0
menuentry "${OS_NAME} ${OS_VERSION} (Live)" {
    linux /live/vmlinuz boot=live quiet loglevel=3 nowatchdog
    initrd /live/initrd
}
EOF

ISO_PATH="${OUTPUT_DIR}/${OS_NAME}-${OS_VERSION}-${ARCH}.iso"
log INFO "Building hybrid BIOS/UEFI ISO at ${ISO_PATH}..."
grub-mkrescue -o "${ISO_PATH}" "${ISO_STAGING_DIR}" \
    2>&1 | tee -a "${LOG_DIR}/iso_build.log"

log INFO "Build complete: ${ISO_PATH}"
