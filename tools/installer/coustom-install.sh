#!/usr/bin/env bash
# Coustom OS — Live-to-disk installer backend.
#
# Erases a target block device, creates a hybrid-ready GPT layout
# (1 MiB bios_grub + 512 MiB FAT32 ESP + ext4 root), unpacks the live
# squashfs, installs kernel/initrd + fstab + user account, and installs GRUB.
#
# Pass --dry-run to validate inputs and safety guards and print the plan
# without modifying any disk.

set -euo pipefail

LOG_FILE="/var/log/coustom-install.log"
TARGET_DIR="/target"
DEFAULT_SQUASHFS="/run/live/medium/live/filesystem.squashfs"
DEFAULT_LIVE_DIR="/run/live/medium/live"
MIN_DISK_BYTES=$((8 * 1024 * 1024 * 1024))  # 8 GiB
CONFIRM_TOKEN="YES_ERASE_DISK"

DISK=""
HOSTNAME_VAL="coustom-os"
USERNAME_VAL=""
FULLNAME_VAL=""
TIMEZONE_VAL="UTC"
BOOT_MODE="auto"
PASSWORD_FILE=""
ENCRYPT=0
LUKS_PASSWORD_FILE=""
CLEANUP_LUKS_PW_FILE=0
CRYPT_NAME="coustom-crypt"
SQUASHFS_PATH="${DEFAULT_SQUASHFS}"
LIVE_DIR="${DEFAULT_LIVE_DIR}"
AUTOLOGIN=0
DRY_RUN=0
CONFIRM_VAL=""
CLEANUP_PW_FILE=0

progress() {
    local pct="$1"; shift
    printf '@@PROGRESS %s %s\n' "${pct}" "$*"
    if [[ -w "$(dirname "${LOG_FILE}")" ]] || [[ -w "${LOG_FILE}" ]]; then
        printf '[%s] [%3s%%] %s\n' "$(date '+%H:%M:%S')" "${pct}" "$*" >>"${LOG_FILE}" || true
    fi
}

die() {
    local msg="$*"
    printf 'ERROR: %s\n' "${msg}" >&2
    if [[ -f "${LOG_FILE}" ]]; then
        tail -n 15 "${LOG_FILE}" >&2 || true
    fi
    if [[ -w "$(dirname "${LOG_FILE}")" ]] || [[ -w "${LOG_FILE}" ]]; then
        printf '[%s] [ERROR] %s\n' "$(date '+%H:%M:%S')" "${msg}" >>"${LOG_FILE}" || true
    fi
    exit 1
}

cleanup() {
    local ec=$?
    if [[ $CLEANUP_PW_FILE -eq 1 && -n $PASSWORD_FILE ]]; then
        rm -f -- "${PASSWORD_FILE}" || true
    fi
    if [[ $CLEANUP_LUKS_PW_FILE -eq 1 && -n $LUKS_PASSWORD_FILE ]]; then
        rm -f -- "${LUKS_PASSWORD_FILE}" || true
    fi
    if [[ $DRY_RUN -eq 0 && -d $TARGET_DIR ]]; then
        for mnt in dev/pts dev proc sys boot/efi boot; do
            if mountpoint -q "${TARGET_DIR}/${mnt}" 2>/dev/null; then
                umount -lf "${TARGET_DIR}/${mnt}" || true
            fi
        done
        if mountpoint -q "${TARGET_DIR}" 2>/dev/null; then
            umount -lf "${TARGET_DIR}" || true
        fi
    fi
    if [[ $DRY_RUN -eq 0 && $ENCRYPT -eq 1 ]] && [[ -e "/dev/mapper/${CRYPT_NAME}" ]]; then
        cryptsetup close "${CRYPT_NAME}" >/dev/null 2>&1 || true
    fi
    exit "${ec}"
}
trap cleanup EXIT

usage() {
    cat <<'USAGE'
Usage: coustom-install --disk /dev/XXX --username USER --password-file FILE [options]

Options:
  --disk PATH             Target whole disk device (e.g. /dev/vda, /dev/sda)
  --username NAME         New local user account (lowercase POSIX name)
  --fullname TEXT         Optional display name (GECOS)
  --hostname NAME         System hostname (default: coustom-os)
  --timezone TZ           IANA timezone (default: UTC)
  --boot-mode MODE        auto | bios | uefi (default: auto)
  --password-file FILE    File holding the new user's password (never logged)
  --remove-password-file  Delete --password-file on exit
  --encrypt               Encrypt root partition with LUKS2 (AES-256-XTS + Argon2id)
  --luks-password-file F  File holding the LUKS2 passphrase (required with --encrypt)
  --remove-luks-password-file  Delete --luks-password-file on exit
  --autologin             Enable tty1 autologin for the new user
  --source PATH           Live squashfs image path
  --live-dir PATH         Directory holding live vmlinuz/initrd
  --confirm TOKEN         Must equal YES_ERASE_DISK unless --dry-run is set
  --dry-run               Validate everything and print plan without erasing
USAGE
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --disk) DISK="${2:-}"; shift 2 ;;
        --username) USERNAME_VAL="${2:-}"; shift 2 ;;
        --fullname) FULLNAME_VAL="${2:-}"; shift 2 ;;
        --hostname) HOSTNAME_VAL="${2:-}"; shift 2 ;;
        --timezone) TIMEZONE_VAL="${2:-}"; shift 2 ;;
        --boot-mode) BOOT_MODE="${2:-}"; shift 2 ;;
        --password-file) PASSWORD_FILE="${2:-}"; shift 2 ;;
        --remove-password-file) CLEANUP_PW_FILE=1; shift ;;
        --encrypt) ENCRYPT=1; shift ;;
        --luks-password-file) LUKS_PASSWORD_FILE="${2:-}"; shift 2 ;;
        --remove-luks-password-file) CLEANUP_LUKS_PW_FILE=1; shift ;;
        --autologin) AUTOLOGIN=1; shift ;;
        --source) SQUASHFS_PATH="${2:-}"; shift 2 ;;
        --live-dir) LIVE_DIR="${2:-}"; shift 2 ;;
        --confirm) CONFIRM_VAL="${2:-}"; shift 2 ;;
        --dry-run) DRY_RUN=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) die "Unknown argument: $1" ;;
    esac
done

# --- Input validation ---------------------------------------------------------
[[ -n $DISK ]] || die "--disk is required."
[[ $DISK =~ ^/dev/[A-Za-z0-9._-]+$ ]] || die "Invalid disk path: ${DISK}"
[[ -n $USERNAME_VAL ]] || die "--username is required."
[[ $USERNAME_VAL =~ ^[a-z_][a-z0-9_-]{0,31}$ ]] || die "Invalid username: ${USERNAME_VAL}"

case "${USERNAME_VAL}" in
    root|daemon|bin|sys|sync|games|man|lp|mail|news|uucp|proxy|www-data|backup|list|irc|gnats|nobody|systemd-*)
        die "Username '${USERNAME_VAL}' is reserved."
        ;;
esac

[[ $HOSTNAME_VAL =~ ^[A-Za-z0-9]([A-Za-z0-9-]{0,61}[A-Za-z0-9])?$ ]] || die "Invalid hostname: ${HOSTNAME_VAL}"
[[ $BOOT_MODE == auto || $BOOT_MODE == bios || $BOOT_MODE == uefi ]] || die "Invalid --boot-mode: ${BOOT_MODE}"
[[ $FULLNAME_VAL != *:* && $FULLNAME_VAL != *$'\n'* ]] || die "Full name cannot contain ':' or newlines."
[[ $TIMEZONE_VAL =~ ^[A-Za-z0-9_./+-]+$ && $TIMEZONE_VAL != *..* ]] || die "Invalid timezone: ${TIMEZONE_VAL}"

if [[ $DRY_RUN -eq 0 ]]; then
    [[ $EUID -eq 0 ]] || die "coustom-install must run as root."
    [[ $CONFIRM_VAL == "${CONFIRM_TOKEN}" ]] || die "Refusing to erase disk without --confirm ${CONFIRM_TOKEN}."
    [[ -n $PASSWORD_FILE && -f $PASSWORD_FILE ]] || die "--password-file must point to an existing file."
    [[ -s $PASSWORD_FILE ]] || die "--password-file is empty."
    if [[ $ENCRYPT -eq 1 ]]; then
        [[ -n $LUKS_PASSWORD_FILE && -f $LUKS_PASSWORD_FILE ]] || die "--luks-password-file is required with --encrypt."
        [[ -s $LUKS_PASSWORD_FILE ]] || die "--luks-password-file is empty."
    fi
    [[ -f $SQUASHFS_PATH ]] || die "Live squashfs image not found at ${SQUASHFS_PATH}."
fi

# --- Resolve boot mode --------------------------------------------------------
if [[ $BOOT_MODE == auto ]]; then
    if [[ -d /sys/firmware/efi/efivars ]]; then
        RESOLVED_BOOT="uefi"
    else
        RESOLVED_BOOT="bios"
    fi
else
    RESOLVED_BOOT="${BOOT_MODE}"
fi

# --- Disk safety validation (also executed in --dry-run) ----------------------
validate_disk() {
    [[ -b $DISK ]] || die "Target is not a block device: ${DISK}"

    # Verify whole disk, writable, large enough, and not backing live/root mounts.
    python3 - "${DISK}" "${MIN_DISK_BYTES}" "${DRY_RUN}" <<'PY'
import json, os, subprocess, sys

target = os.path.realpath(sys.argv[1])
min_bytes = int(sys.argv[2])
dry_run = sys.argv[3] == "1"

raw = subprocess.check_output(
    ["lsblk", "-J", "-b", "-o", "NAME,PATH,TYPE,SIZE,RO,MOUNTPOINTS"],
    text=True,
)
data = json.loads(raw)

def walk(nodes):
    for node in nodes:
        yield node
        for child in node.get("children") or []:
            yield from walk([child])

matched = None
for node in walk(data.get("blockdevices", [])):
    path = node.get("path") or ""
    if path and os.path.realpath(path) == target:
        matched = node
        break

if matched is None:
    sys.exit(f"ERROR: lsblk did not find target device {target}")
if matched.get("type") != "disk":
    sys.exit(f"ERROR: Target {target} is type '{matched.get('type')}', expected whole 'disk'")
if matched.get("ro"):
    sys.exit(f"ERROR: Target {target} is read-only")

size = int(matched.get("size") or 0)
if size < min_bytes:
    gib = size / (1024 ** 3)
    min_gib = min_bytes / (1024 ** 3)
    sys.exit(f"ERROR: Target {target} is {gib:.1f} GiB; at least {min_gib:.0f} GiB is required")

def collect_mounts(node):
    mounts = [m for m in (node.get("mountpoints") or []) if m]
    for child in node.get("children") or []:
        mounts.extend(collect_mounts(child))
    return mounts

for mp in collect_mounts(matched):
    if mp == "/" or mp.startswith("/run/live"):
        sys.exit(f"ERROR: Refusing to erase {target}: hosts live/root mount '{mp}'")
    if not dry_run:
        sys.exit(f"ERROR: Refusing to erase {target}: partition is mounted at '{mp}'. Unmount it first.")
PY
}

# --- Determine partition device path (handles /dev/sda1 and /dev/nvme0n1p1) ---
part_path() {
    local dev="$1" num="$2"
    if [[ $dev =~ [0-9]$ ]]; then
        printf '%sp%s' "${dev}" "${num}"
    else
        printf '%s%s' "${dev}" "${num}"
    fi
}

progress 5 "Validating target disk ${DISK}..."
validate_disk

EFI_PART="$(part_path "${DISK}" 2)"
if [[ $ENCRYPT -eq 1 ]]; then
    BOOT_PART="$(part_path "${DISK}" 3)"
    ROOT_PART="$(part_path "${DISK}" 4)"
    ROOT_FS_DEV="/dev/mapper/${CRYPT_NAME}"
    PART_DESC="GPT — 1: bios_grub (1-2 MiB), 2: ESP FAT32 ${EFI_PART} (2-514 MiB), 3: /boot ext4 ${BOOT_PART} (514-1538 MiB), 4: LUKS2 ${ROOT_PART} -> ${ROOT_FS_DEV} (1538 MiB-100%)"
else
    BOOT_PART=""
    ROOT_PART="$(part_path "${DISK}" 3)"
    ROOT_FS_DEV="${ROOT_PART}"
    PART_DESC="GPT — 1: bios_grub (1-2 MiB), 2: ESP FAT32 ${EFI_PART} (2-514 MiB), 3: ext4 ${ROOT_PART} (514 MiB-100%)"
fi

if [[ $DRY_RUN -eq 1 ]]; then
    progress 15 "Dry run — no disk changes will be made."
    cat <<PLAN_EOF
DRY-RUN PLAN:
  Target disk : ${DISK}
  Boot mode   : ${RESOLVED_BOOT}
  Encryption  : $([[ $ENCRYPT -eq 1 ]] && echo "LUKS2 (AES-256-XTS + Argon2id)" || echo "none")
  Partitions  : ${PART_DESC}
  Source      : ${SQUASHFS_PATH}
  Live dir    : ${LIVE_DIR}
  Hostname    : ${HOSTNAME_VAL}
  User        : ${USERNAME_VAL} (${FULLNAME_VAL:-no display name})
  Autologin   : ${AUTOLOGIN}
  Timezone    : ${TIMEZONE_VAL}
PLAN_EOF
    progress 100 "Dry run validation passed."
    exit 0
fi

for cmd in wipefs parted partprobe mkfs.vfat mkfs.ext4 unsquashfs blkid chroot grub-install grub-mkconfig; do
    command -v "${cmd}" >/dev/null 2>&1 || die "Required command missing: ${cmd}"
done
if [[ $ENCRYPT -eq 1 ]]; then
    command -v cryptsetup >/dev/null 2>&1 || die "Required command missing: cryptsetup"
fi

# --- Partition & format -------------------------------------------------------
progress 10 "Creating GPT partition table on ${DISK}..."
wipefs -af "${DISK}" >/dev/null 2>&1 || true
if [[ $ENCRYPT -eq 1 ]]; then
    # Separate unencrypted /boot so GRUB 2.06 boots cleanly with Argon2id LUKS2 root.
    parted --script --align optimal "${DISK}" \
        mklabel gpt \
        mkpart bios_grub 1MiB 2MiB \
        set 1 bios_grub on \
        mkpart ESP fat32 2MiB 514MiB \
        set 2 esp on \
        mkpart boot ext4 514MiB 1538MiB \
        mkpart cryptroot 1538MiB 100%
else
    parted --script --align optimal "${DISK}" \
        mklabel gpt \
        mkpart bios_grub 1MiB 2MiB \
        set 1 bios_grub on \
        mkpart ESP fat32 2MiB 514MiB \
        set 2 esp on \
        mkpart root ext4 514MiB 100%
fi

partprobe "${DISK}" || true
command -v udevadm >/dev/null 2>&1 && udevadm settle --timeout=10 || sleep 2
[[ -b $EFI_PART && -b $ROOT_PART ]] || die "Expected partitions ${EFI_PART} and ${ROOT_PART} did not appear."
if [[ $ENCRYPT -eq 1 ]]; then
    [[ -b $BOOT_PART ]] || die "Expected /boot partition ${BOOT_PART} did not appear."
    progress 16 "Encrypting root partition with LUKS2 (AES-256-XTS + Argon2id)..."
    cryptsetup luksFormat --batch-mode --type luks2 \
        --cipher aes-xts-plain64 --key-size 512 \
        --hash sha256 --pbkdf argon2id \
        --key-file "${LUKS_PASSWORD_FILE}" "${ROOT_PART}" >>"${LOG_FILE}" 2>&1 || die "LUKS2 formatting failed."
    cryptsetup open --type luks2 --key-file "${LUKS_PASSWORD_FILE}" \
        "${ROOT_PART}" "${CRYPT_NAME}" >>"${LOG_FILE}" 2>&1 || die "Failed to open LUKS2 container."
fi

progress 20 "Formatting target filesystems..."
mkfs.vfat -F 32 -n EFI "${EFI_PART}" >/dev/null
if [[ $ENCRYPT -eq 1 ]]; then
    mkfs.ext4 -F -L coustom-boot "${BOOT_PART}" >/dev/null
fi
mkfs.ext4 -F -L coustom-root "${ROOT_FS_DEV}" >/dev/null

# --- Mount target & extract squashfs ------------------------------------------
progress 25 "Mounting target filesystem..."
mkdir -p "${TARGET_DIR}"
mount "${ROOT_FS_DEV}" "${TARGET_DIR}"
if [[ $ENCRYPT -eq 1 ]]; then
    mkdir -p "${TARGET_DIR}/boot"
    mount "${BOOT_PART}" "${TARGET_DIR}/boot"
fi
mkdir -p "${TARGET_DIR}/boot/efi"
mount "${EFI_PART}" "${TARGET_DIR}/boot/efi"

progress 30 "Extracting system image (this may take a few minutes)..."
unsquashfs -f -d "${TARGET_DIR}" "${SQUASHFS_PATH}" >>"${LOG_FILE}" 2>&1 || die "Failed to extract ${SQUASHFS_PATH}."

# --- Install kernel & initrd (excluded from squashfs by build/03_build_iso.sh) -
progress 65 "Installing kernel and initrd..."
mkdir -p "${TARGET_DIR}/boot"
kver=""
if [[ -d "${TARGET_DIR}/lib/modules" ]]; then
    kver="$(ls -1 "${TARGET_DIR}/lib/modules" | sort -V | tail -n 1 || true)"
fi
[[ -n $kver ]] || die "Could not determine kernel version from ${TARGET_DIR}/lib/modules."
[[ -f "${LIVE_DIR}/vmlinuz" && -f "${LIVE_DIR}/initrd" ]] || die "Missing vmlinuz/initrd under ${LIVE_DIR}."
cp "${LIVE_DIR}/vmlinuz" "${TARGET_DIR}/boot/vmlinuz-${kver}"
cp "${LIVE_DIR}/initrd" "${TARGET_DIR}/boot/initrd.img-${kver}"

# Remove live-only probe artifacts and installer desktop entry from the installed OS.
rm -f "${TARGET_DIR}/etc/systemd/system/coustom-probe.service" \
      "${TARGET_DIR}/etc/systemd/system/multi-user.target.wants/coustom-probe.service" \
      "${TARGET_DIR}/usr/local/lib/coustom-probe.sh" \
      "${TARGET_DIR}/usr/share/applications/coustom-os-installer.desktop"

# --- fstab, crypttab, hostname, locale, timezone ------------------------------
progress 70 "Writing fstab, hostname, and locale configuration..."
ROOT_UUID="$(blkid -s UUID -o value "${ROOT_FS_DEV}")"
EFI_UUID="$(blkid -s UUID -o value "${EFI_PART}")"
[[ -n $ROOT_UUID && -n $EFI_UUID ]] || die "Failed to read filesystem UUIDs."

if [[ $ENCRYPT -eq 1 ]]; then
    BOOT_UUID="$(blkid -s UUID -o value "${BOOT_PART}")"
    LUKS_UUID="$(blkid -s UUID -o value "${ROOT_PART}")"
    [[ -n $BOOT_UUID && -n $LUKS_UUID ]] || die "Failed to read boot/LUKS UUIDs."
    cat > "${TARGET_DIR}/etc/crypttab" <<CRYPTTAB_EOF
# /etc/crypttab — generated by coustom-install (LUKS2 AES-256-XTS + Argon2id)
${CRYPT_NAME}  UUID=${LUKS_UUID}  none  luks,discard
CRYPTTAB_EOF
    cat > "${TARGET_DIR}/etc/fstab" <<FSTAB_EOF
# /etc/fstab — generated by coustom-install
/dev/mapper/${CRYPT_NAME}  /          ext4  errors=remount-ro  0  1
UUID=${BOOT_UUID}          /boot      ext4  defaults           0  2
UUID=${EFI_UUID}           /boot/efi  vfat  umask=0077         0  1
FSTAB_EOF
else
    cat > "${TARGET_DIR}/etc/fstab" <<FSTAB_EOF
# /etc/fstab — generated by coustom-install
UUID=${ROOT_UUID}  /          ext4  errors=remount-ro  0  1
UUID=${EFI_UUID}   /boot/efi  vfat  umask=0077         0  1
FSTAB_EOF
fi

echo "${HOSTNAME_VAL}" > "${TARGET_DIR}/etc/hostname"
cat > "${TARGET_DIR}/etc/hosts" <<HOSTS_EOF
127.0.0.1	localhost
127.0.1.1	${HOSTNAME_VAL}

::1		localhost ip6-localhost ip6-loopback
ff02::1		ip6-allnodes
ff02::2		ip6-allrouters
HOSTS_EOF

if [[ ! -f "${TARGET_DIR}/etc/default/locale" ]]; then
    echo "LANG=C.UTF-8" > "${TARGET_DIR}/etc/default/locale"
fi

if [[ -f "${TARGET_DIR}/usr/share/zoneinfo/${TIMEZONE_VAL}" ]]; then
    ln -sf "/usr/share/zoneinfo/${TIMEZONE_VAL}" "${TARGET_DIR}/etc/localtime"
    echo "${TIMEZONE_VAL}" > "${TARGET_DIR}/etc/timezone"
fi

# --- Bind mounts for target chroot --------------------------------------------
mount --bind /dev "${TARGET_DIR}/dev"
mount --bind /dev/pts "${TARGET_DIR}/dev/pts"
mount -t proc proc "${TARGET_DIR}/proc"
mount -t sysfs sysfs "${TARGET_DIR}/sys"

# --- User account setup (never leaks password to logs or argv) ----------------
progress 75 "Creating user account '${USERNAME_VAL}'..."
PW_CHROOT="/tmp/.coustom_pw"
install -m 0600 "${PASSWORD_FILE}" "${TARGET_DIR}${PW_CHROOT}"
trap 'rm -f "${TARGET_DIR}${PW_CHROOT}" || true; cleanup' EXIT

chroot "${TARGET_DIR}" /usr/bin/env \
    PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
    TARGET_USER="${USERNAME_VAL}" TARGET_FULLNAME="${FULLNAME_VAL}" TARGET_AUTOLOGIN="${AUTOLOGIN}" \
    /bin/bash -euo pipefail <<'CHROOT_USER_EOF'
PW="$(cat /tmp/.coustom_pw)"
rm -f /tmp/.coustom_pw

groupadd -f netdev
if ! id "${TARGET_USER}" >/dev/null 2>&1; then
    if [[ -n ${TARGET_FULLNAME} ]]; then
        useradd -m -s /bin/bash -c "${TARGET_FULLNAME}" "${TARGET_USER}"
    else
        useradd -m -s /bin/bash "${TARGET_USER}"
    fi
fi
usermod -aG sudo,audio,video,netdev "${TARGET_USER}"
printf '%s:%s\n' "${TARGET_USER}" "${PW}" | chpasswd
unset PW
pw_status="$(passwd -S "${TARGET_USER}" | awk '{print $2}')"
[[ "${pw_status}" == "P" ]] || { echo "Password verification failed for ${TARGET_USER} (status=${pw_status})" >&2; exit 1; }

USER_HOME="$(getent passwd "${TARGET_USER}" | cut -d: -f6)"
if [[ -d /etc/skel/.config ]]; then
    mkdir -p "${USER_HOME}/.config"
    cp -a /etc/skel/.config/. "${USER_HOME}/.config/"
fi
if [[ -d /etc/skel/.local ]]; then
    mkdir -p "${USER_HOME}/.local"
    cp -a /etc/skel/.local/. "${USER_HOME}/.local/"
fi
mkdir -p "${USER_HOME}/.config/openbox"
cat > "${USER_HOME}/.config/openbox/autostart" <<'AUTOSTART_EOF'
# Coustom OS Desktop Shell — executed by /bin/sh (dash)
if command -v picom >/dev/null 2>&1; then
    if ls /dev/dri/renderD* >/dev/null 2>&1 && [ -f "$HOME/.config/picom/picom-glx.conf" ]; then
        picom --config "$HOME/.config/picom/picom-glx.conf" -b >/dev/null 2>&1 || \
            picom --config "$HOME/.config/picom/picom-sw.conf" -b >/dev/null 2>&1 || true
    elif [ -f "$HOME/.config/picom/picom-sw.conf" ]; then
        picom --config "$HOME/.config/picom/picom-sw.conf" -b >/dev/null 2>&1 || true
    else
        picom -b >/dev/null 2>&1 || true
    fi
    export COUSTOM_COMPOSITED=1
    sleep 0.2
elif command -v xcompmgr >/dev/null 2>&1; then
    xcompmgr -n >/dev/null 2>&1 &
    export COUSTOM_COMPOSITED=1
    sleep 0.2
fi
if [ -x /usr/local/bin/coustom-shell ]; then
    /usr/local/bin/coustom-shell &
else
    python3 /opt/coustom-os/de/session.py &
fi
AUTOSTART_EOF
cat > "${USER_HOME}/.xinitrc" <<'XINITRC_EOF'
exec openbox-session
XINITRC_EOF
cat > "${USER_HOME}/.bash_profile" <<'BASH_PROFILE_EOF'
# Auto-start the graphical session on tty1
[[ -z ${DISPLAY:-} && $(tty) == /dev/tty1 ]] && exec startx
BASH_PROFILE_EOF
chown -R "${TARGET_USER}:${TARGET_USER}" "${USER_HOME}"

# Replace live placeholder autologin override.
rm -f /etc/systemd/system/getty@tty1.service.d/override.conf
if [[ ${TARGET_AUTOLOGIN} -eq 1 ]]; then
    mkdir -p /etc/systemd/system/getty@tty1.service.d
    cat > /etc/systemd/system/getty@tty1.service.d/override.conf <<EOC
[Service]
ExecStart=
ExecStart=-/sbin/agetty --autologin ${TARGET_USER} --noclear %I \$TERM
EOC
fi

# Remove placeholder live user if different from the newly created user.
if [[ ${TARGET_USER} != "coustom" ]] && id coustom >/dev/null 2>&1; then
    userdel -r coustom >/dev/null 2>&1 || true
fi
CHROOT_USER_EOF

# --- Initramfs & GRUB ---------------------------------------------------------
progress 85 "Updating initramfs..."
chroot "${TARGET_DIR}" /usr/bin/env \
    PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
    update-initramfs -u -k "${kver}" >>"${LOG_FILE}" 2>&1 || true

progress 90 "Installing GRUB bootloader (${RESOLVED_BOOT})..."
mkdir -p "${TARGET_DIR}/etc/default"
if [[ ! -f "${TARGET_DIR}/etc/default/grub" ]]; then
    cat > "${TARGET_DIR}/etc/default/grub" <<'GRUB_DEF_EOF'
GRUB_DEFAULT=0
GRUB_TIMEOUT=5
GRUB_DISTRIBUTOR="Coustom OS"
GRUB_CMDLINE_LINUX_DEFAULT="quiet"
GRUB_CMDLINE_LINUX=""
GRUB_DEF_EOF
fi

if [[ $RESOLVED_BOOT == "uefi" ]]; then
    chroot "${TARGET_DIR}" /usr/bin/env \
        PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        grub-install --target=x86_64-efi --efi-directory=/boot/efi \
        --bootloader-id="Coustom OS" --removable --recheck >>"${LOG_FILE}" 2>&1
    chroot "${TARGET_DIR}" /usr/bin/env \
        PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        grub-install --target=x86_64-efi --efi-directory=/boot/efi \
        --bootloader-id="Coustom OS" --recheck >>"${LOG_FILE}" 2>&1 || true
else
    chroot "${TARGET_DIR}" /usr/bin/env \
        PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
        grub-install --target=i386-pc --recheck "${DISK}" >>"${LOG_FILE}" 2>&1
fi

chroot "${TARGET_DIR}" /usr/bin/env \
    PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
    grub-mkconfig -o /boot/grub/grub.cfg >>"${LOG_FILE}" 2>&1 || die "grub-mkconfig failed."

sync
progress 100 "Installation complete. You can reboot now."
