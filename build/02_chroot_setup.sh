#!/usr/bin/env bash
# Stage 2 — Install kernel, init system, display stack, and Python DE deps
# inside the rootfs via chroot.
# Ref: coustom-os-knowledge.txt §2 "OS Architecture Stack"

set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "${SCRIPT_DIR}/00_config.sh"

require_root
require_cmd chroot

INNER_SCRIPT="/tmp/.chroot_inner.sh"

cleanup() {
    local ec=$?
    log INFO "Tearing down chroot mounts..."
    for mnt in dev/pts dev proc sys; do
        mountpoint -q "${ROOTFS_DIR}/${mnt}" 2>/dev/null && umount -lf "${ROOTFS_DIR}/${mnt}" || true
    done
    exit "${ec}"
}
trap cleanup EXIT

log INFO "Mounting virtual filesystems into chroot..."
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
cp /etc/resolv.conf "${ROOTFS_DIR}/etc/resolv.conf"

# firmware-* lives outside "main"; set sources here so old rootfs trees get it too.
echo "deb ${DEBIAN_MIRROR} ${DEBIAN_RELEASE} main non-free-firmware" \
    > "${ROOTFS_DIR}/etc/apt/sources.list"
mkdir -p "${ROOTFS_DIR}/etc/apt/sources.list.d"
echo "deb ${DEBIAN_MIRROR} ${DEBIAN_RELEASE}-backports main non-free-firmware" \
    > "${ROOTFS_DIR}/etc/apt/sources.list.d/${DEBIAN_RELEASE}-backports.list"

# Written as its own file inside the rootfs (not piped) so quoting stays
# sane and the inner script is independently testable via chroot by hand.
cat > "${ROOTFS_DIR}${INNER_SCRIPT}" <<'CHROOT_EOF'
#!/usr/bin/env bash
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive
# Don't inherit the host PATH: Arch-based hosts omit Debian's sbin dirs.
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin

apt-get update
# Word splitting of $* is intended: each argument is a package name.
apt-get install -y --no-install-recommends "$@"
if [[ "${WITH_APK:-0}" == "1" ]]; then
    apt-get install -y --no-install-recommends -t "${DEBIAN_RELEASE}-backports" waydroid || \
        echo "WARN: waydroid unavailable in ${DEBIAN_RELEASE}-backports; skipping." >&2
fi

# Silence pam_env missing-file notice without pulling the full locales package.
if [[ ! -f /etc/default/locale ]]; then
    echo "LANG=C.UTF-8" > /etc/default/locale
fi

# Crypto hardening (Trixie OpenSSL 3.5+ / OpenSSH 10+: hybrid post-quantum TLS & SSH).
mkdir -p /etc/ssh/ssh_config.d
cat > /etc/ssh/ssh_config.d/10-coustom-pqc.conf <<'SSH_EOF'
Host *
    KexAlgorithms mlkem768x25519-sha256,sntrup761x25519-sha512@openssh.com,curve25519-sha256,curve25519-sha256@libssh.org
    HostKeyAlgorithms ssh-ed25519,rsa-sha2-512,rsa-sha2-256
    Ciphers chacha20-poly1305@openssh.com,aes256-gcm@openssh.com
    MACs hmac-sha2-512-etm@openssh.com,hmac-sha2-256-etm@openssh.com
SSH_EOF

if [[ -f /etc/ssl/openssl.cnf ]] && ! grep -q '# Coustom OS TLS baseline' /etc/ssl/openssl.cnf; then
    python3 - <<'SSLPY'
from pathlib import Path
p = Path("/etc/ssl/openssl.cnf")
txt = p.read_text(encoding="utf-8")
if "[openssl_init]" in txt and "ssl_conf = ssl_sect" not in txt:
    txt = txt.replace("[openssl_init]\n", "[openssl_init]\nssl_conf = ssl_sect\n", 1)
    txt += (
        "\n# Coustom OS TLS baseline (Trixie OpenSSL 3.5 hybrid PQC)\n"
        "[ssl_sect]\n"
        "system_default = system_default_sect\n\n"
        "[system_default_sect]\n"
        "MinProtocol = TLSv1.2\n"
        "CipherString = DEFAULT:@SECLEVEL=2\n"
        "Groups = X25519MLKEM768:X25519:secp384r1:prime256v1\n"
    )
    p.write_text(txt, encoding="utf-8")
SSLPY
fi

# Allow video-group users to adjust backlight directly via sysfs (no root/extra daemon).
mkdir -p /etc/udev/rules.d
cat > /etc/udev/rules.d/90-coustom-backlight.rules <<'BL_EOF'
ACTION=="add", SUBSYSTEM=="backlight", RUN+="/bin/chgrp video /sys/class/backlight/%k/brightness", RUN+="/bin/chmod g+w /sys/class/backlight/%k/brightness"
BL_EOF

# Cap journald RAM usage (volatile, compressed, 16 MiB ceiling).
mkdir -p /etc/systemd/journald.conf.d
cat > /etc/systemd/journald.conf.d/low-ram.conf <<'JD_EOF'
[Journal]
Storage=volatile
RuntimeMaxUse=16M
RuntimeMaxFileSize=4M
MaxRetentionSec=1d
Compress=yes
JD_EOF

# Low-RAM VM tuning tuned for zram compressed swap.
mkdir -p /etc/sysctl.d
cat > /etc/sysctl.d/90-coustom-lowram.conf <<'SC_EOF'
vm.swappiness = 100
vm.page-cluster = 0
vm.vfs_cache_pressure = 150
vm.watermark_scale_factor = 50
vm.dirty_background_ratio = 5
vm.dirty_ratio = 10
SC_EOF

# Fast initramfs decompression for Live ISO (keep MODULES=most for hardware portability).
if command -v zstd >/dev/null 2>&1 && [[ -d /etc/initramfs-tools/conf.d ]]; then
    FASTBOOT_CONF=/etc/initramfs-tools/conf.d/coustom-fastboot.conf
    FASTBOOT_CONTENT=$'COMPRESS=zstd\nCOMPRESSLEVEL=1\n'
    if [[ ! -f "${FASTBOOT_CONF}" ]] || [[ "$(cat "${FASTBOOT_CONF}")"$'\n' != "${FASTBOOT_CONTENT}" ]]; then
        printf '%s' "${FASTBOOT_CONTENT}" > "${FASTBOOT_CONF}"
        update-initramfs -u -k all 2>/dev/null || true
    fi
fi

# Configure earlyoom (~2 MiB C resident OOM guard) to protect desktop core processes.
if [[ -f /etc/default/earlyoom ]]; then
    cat > /etc/default/earlyoom <<'EO_EOF'
EARLYOOM_ARGS="-m 10 -s 10 -r 3600 --avoid '^(Xorg|openbox|picom|coustom-shell|sshd|dbus-daemon|NetworkManager|systemd|systemd-journal|agetty)$' --prefer '^(Web Content|Isolated Web Co|falkon|chrome|chromium|firefox)$'"
EO_EOF
fi
systemctl enable earlyoom 2>/dev/null || true

# Zero-dependency zram compressed swap (no extra apt packages).
mkdir -p /etc/default /usr/local/sbin /etc/systemd/system/multi-user.target.wants
cat > /etc/default/zramswap <<'ZR_CFG'
ZRAM_ALGO=zstd
ZRAM_MAX_MIB=2048
ZRAM_PRIORITY=100
ZR_CFG

cat > /usr/local/sbin/coustom-zram <<'ZR_SH'
#!/bin/sh
set -eu
[ -f /etc/default/zramswap ] && . /etc/default/zramswap
ALGO="${ZRAM_ALGO:-zstd}"
MAX_MIB="${ZRAM_MAX_MIB:-2048}"
PRIO="${ZRAM_PRIORITY:-100}"

# Enable MGLRU (prevents premature OOM kills / thrashing on Linux 6.1+).
if [ -w /sys/kernel/mm/lru_gen/enabled ]; then
    echo 0x0007 > /sys/kernel/mm/lru_gen/enabled 2>/dev/null || true
fi

if ! modprobe zram 2>/dev/null; then
    exit 0
fi
[ -e /dev/zram0 ] || exit 0
if grep -q '^/dev/zram0 ' /proc/swaps 2>/dev/null; then
    exit 0
fi

MEM_KB="$(awk '/^MemTotal:/ {print $2; exit}' /proc/meminfo)"
[ -n "$MEM_KB" ] && [ "$MEM_KB" -gt 0 ] || exit 0
# Size zram to min(MemTotal / 2, ZRAM_MAX_MIB).
TARGET_KB=$(( MEM_KB / 2 ))
MAX_KB=$(( MAX_MIB * 1024 ))
[ "$TARGET_KB" -gt "$MAX_KB" ] && TARGET_KB="$MAX_KB"
[ "$TARGET_KB" -lt 65536 ] && TARGET_KB=65536

echo 1 > /sys/block/zram0/reset 2>/dev/null || true
if [ -e /sys/block/zram0/recomp_algorithm ]; then
    # Multi-stream zram: fast lz4 hot writes, high-ratio zstd recompression for cold pages.
    echo lz4 > /sys/block/zram0/comp_algorithm 2>/dev/null || echo "$ALGO" > /sys/block/zram0/comp_algorithm 2>/dev/null || true
    echo "algo=zstd priority=1" > /sys/block/zram0/recomp_algorithm 2>/dev/null || \
        echo zstd > /sys/block/zram0/recomp_algorithm 2>/dev/null || true
elif ! echo "$ALGO" > /sys/block/zram0/comp_algorithm 2>/dev/null; then
    echo lz4 > /sys/block/zram0/comp_algorithm 2>/dev/null || true
fi
echo "$(( TARGET_KB * 1024 ))" > /sys/block/zram0/disksize
mkswap /dev/zram0 >/dev/null
swapon -p "$PRIO" /dev/zram0
ZR_SH
chmod 0755 /usr/local/sbin/coustom-zram

cat > /etc/systemd/system/coustom-zram.service <<'ZR_UNIT'
[Unit]
Description=Coustom OS zram compressed swap
DefaultDependencies=no
After=systemd-modules-load.service
Before=swap.target

[Service]
Type=oneshot
ExecStart=/usr/local/sbin/coustom-zram
RemainAfterExit=yes

[Install]
WantedBy=multi-user.target
ZR_UNIT
ln -sf ../coustom-zram.service /etc/systemd/system/multi-user.target.wants/coustom-zram.service

# Mask slow/noisy background units to cut boot time and idle RAM spikes.
for unit in apt-daily.timer apt-daily-upgrade.timer NetworkManager-wait-online.service; do
    ln -sf /dev/null "/etc/systemd/system/${unit}"
done

# Start Waydroid/LXC daemons only on demand via coustom-run-apk (saves ~22s boot + idle RAM).
for unit in waydroid-container.service lxc.service lxc-net.service lxc-monitord.service; do
    rm -f "/etc/systemd/system/multi-user.target.wants/${unit}"
    systemctl disable "${unit}" 2>/dev/null || true
done

# Placeholder credentials: MUST be replaced before any real image ships.
groupadd -f netdev
id coustom >/dev/null 2>&1 || useradd -m -s /bin/bash coustom
usermod -aG sudo,audio,video,netdev coustom
echo "coustom:coustom" | chpasswd

mkdir -p /etc/systemd/system/getty@tty1.service.d
cat > /etc/systemd/system/getty@tty1.service.d/override.conf <<'EOC'
[Service]
ExecStart=
ExecStart=-/sbin/agetty --autologin coustom --noclear %I $TERM
EOC

apt-get clean
rm -rf /var/lib/apt/lists/*
CHROOT_EOF

chmod +x "${ROOTFS_DIR}${INNER_SCRIPT}"

log INFO "Entering chroot to install kernel, init, display stack, and Python DE deps..."
read -ra PACKAGES <<<"${BASE_PACKAGES} ${FIRMWARE_PACKAGES} ${DISPLAY_PACKAGES} ${APP_PACKAGES} ${INSTALLER_PACKAGES}"
if [[ $UI_SHELL == cpp ]]; then
    read -ra PY_EXTRA <<<"${PYTHON_MINIMAL_PACKAGES}"
    PACKAGES+=("${PY_EXTRA[@]}")
    read -ra UI_EXTRA <<<"${UI_BUILD_PACKAGES}"
    PACKAGES+=("${UI_EXTRA[@]}")
else
    read -ra PY_EXTRA <<<"${PYTHON_PACKAGES}"
    PACKAGES+=("${PY_EXTRA[@]}")
fi
if [[ $WITH_BLOOD == 1 ]]; then
    read -ra EXTRA <<<"${BLOOD_PACKAGES}"
    PACKAGES+=("${EXTRA[@]}")
fi
if [[ $WITH_WINE == 1 ]]; then
    read -ra WINE_EXTRA <<<"${WINE_PACKAGES}"
    PACKAGES+=("${WINE_EXTRA[@]}")
fi
if [[ $WITH_APK == 1 ]]; then
    read -ra APK_EXTRA <<<"${APK_PACKAGES}"
    PACKAGES+=("${APK_EXTRA[@]}")
fi
DEBIAN_RELEASE="${DEBIAN_RELEASE}" WITH_APK="${WITH_APK}" \
    chroot "${ROOTFS_DIR}" "${INNER_SCRIPT}" "${PACKAGES[@]}" 2>&1 | tee -a "${LOG_DIR}/chroot_setup.log"

rm -f "${ROOTFS_DIR}${INNER_SCRIPT}"

# -----------------------------------------------------------------------
# Phase 2 — Install the Coustom OS Desktop Environment into the rootfs
# -----------------------------------------------------------------------
DE_SRC="${SCRIPT_DIR}/../de"
DE_DEST="${ROOTFS_DIR}/opt/coustom-os/de"

if [[ -d "${DE_SRC}" ]]; then
    log INFO "Installing Coustom OS DE into rootfs at /opt/coustom-os/de ..."

    # Copy DE source files
    mkdir -p "${DE_DEST}"
    cp -a "${DE_SRC}/"* "${DE_DEST}/"
    chown -R root:root "${DE_DEST}"

    # Install .desktop entries so the DE's apps appear in the start menu
    mkdir -p "${ROOTFS_DIR}/usr/share/applications"
    for df in "${DE_DEST}"/*.desktop; do
        [[ -f "$df" ]] && cp "$df" "${ROOTFS_DIR}/usr/share/applications/"
    done

    # Openbox autostart — launches compositor (if present) and DE session (executed by /bin/sh dash)
    AUTOSTART_DIR="${ROOTFS_DIR}/home/coustom/.config/openbox"
    mkdir -p "${AUTOSTART_DIR}"
    if [[ $UI_SHELL == cpp ]]; then
        cat > "${AUTOSTART_DIR}/autostart" <<'AUTOSTART_EOF'
# Coustom OS Desktop Shell (C++20 / Qt6) — executed by /bin/sh (dash)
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
    if [ -f /usr/lib/x86_64-linux-gnu/libmimalloc.so.3 ]; then
        MIMALLOC_PURGE_DELAY=0 LD_PRELOAD=/usr/lib/x86_64-linux-gnu/libmimalloc.so.3 /usr/local/bin/coustom-shell &
    else
        /usr/local/bin/coustom-shell &
    fi
else
    python3 /opt/coustom-os/de/session.py &
fi
AUTOSTART_EOF
    else
        cat > "${AUTOSTART_DIR}/autostart" <<'AUTOSTART_EOF'
# Coustom OS Desktop Environment (Python / PyQt6)
python3 /opt/coustom-os/de/session.py &
AUTOSTART_EOF
    fi

    # Install unified Midnight Glass themes for Openbox, GTK3, LXTerminal, Mousepad, and Falkon.
    THEME_SRC="${SCRIPT_DIR}/../ui/themes"
    if [[ -d "${THEME_SRC}" ]]; then
        if [[ -d "${THEME_SRC}/CoustomMidnight" ]]; then
            mkdir -p "${ROOTFS_DIR}/usr/share/themes"
            cp -a "${THEME_SRC}/CoustomMidnight" "${ROOTFS_DIR}/usr/share/themes/"
        fi
        if [[ -f "${THEME_SRC}/falkon/startpage.html" ]]; then
            mkdir -p "${ROOTFS_DIR}/usr/share/coustom-os"
            install -m 0644 "${THEME_SRC}/falkon/startpage.html" "${ROOTFS_DIR}/usr/share/coustom-os/startpage.html"
        fi
        # Populate /etc/skel so both live user and installer-created users inherit the theme.
        SKEL="${ROOTFS_DIR}/etc/skel"
        mkdir -p "${SKEL}/.config/openbox" "${SKEL}/.config/gtk-3.0" \
                 "${SKEL}/.config/lxterminal" "${SKEL}/.config/falkon/profiles/default" \
                 "${SKEL}/.config/picom" \
                 "${SKEL}/.local/share/gtksourceview-4/styles"
        [[ -f "${THEME_SRC}/gtk-3.0/settings.ini" ]] && cp "${THEME_SRC}/gtk-3.0/settings.ini" "${SKEL}/.config/gtk-3.0/"
        [[ -f "${THEME_SRC}/gtk-3.0/gtk.css" ]] && cp "${THEME_SRC}/gtk-3.0/gtk.css" "${SKEL}/.config/gtk-3.0/"
        [[ -f "${THEME_SRC}/lxterminal/lxterminal.conf" ]] && cp "${THEME_SRC}/lxterminal/lxterminal.conf" "${SKEL}/.config/lxterminal/"
        [[ -f "${THEME_SRC}/falkon/settings.ini" ]] && cp "${THEME_SRC}/falkon/settings.ini" "${SKEL}/.config/falkon/profiles/default/"
        [[ -f "${THEME_SRC}/picom/picom-glx.conf" ]] && cp "${THEME_SRC}/picom/picom-glx.conf" "${SKEL}/.config/picom/"
        [[ -f "${THEME_SRC}/picom/picom-sw.conf" ]] && cp "${THEME_SRC}/picom/picom-sw.conf" "${SKEL}/.config/picom/"
        [[ -f "${THEME_SRC}/gtksourceview-4/coustom-midnight.xml" ]] && cp "${THEME_SRC}/gtksourceview-4/coustom-midnight.xml" "${SKEL}/.local/share/gtksourceview-4/styles/"
        # Patch default Openbox rc.xml with CoustomMidnight theme + macOS left buttons.
        if [[ -f "${ROOTFS_DIR}/etc/xdg/openbox/rc.xml" ]]; then
            python3 - "${ROOTFS_DIR}/etc/xdg/openbox/rc.xml" "${SKEL}/.config/openbox/rc.xml" "${UI_SHELL}" <<'OBPY'
import re, sys
src, dst, ui_shell = sys.argv[1], sys.argv[2], sys.argv[3]
txt = open(src, "r", encoding="utf-8").read()
txt = re.sub(r"(<theme>\s*<name>)[^<]*(</name>)", r"\1CoustomMidnight\2", txt, count=1)
txt = re.sub(r"<titleLayout>[^<]*</titleLayout>", "<titleLayout>CIML</titleLayout>", txt, count=1)
if ui_shell == "cpp":
    # Hand Alt+Tab and Ctrl+Alt+Left/Right over to coustom-shell's XGrabKey bindings.
    for combo in ("A-Tab", "A-S-Tab", "C-A-Left", "C-A-Right"):
        txt = re.sub(
            rf'\s*<keybind key="{re.escape(combo)}">.*?</keybind>',
            "",
            txt,
            flags=re.DOTALL,
        )
open(dst, "w", encoding="utf-8").write(txt)
OBPY
        fi
        cp -a "${SKEL}/.config/." "${ROOTFS_DIR}/home/coustom/.config/"
        cp -a "${SKEL}/.local/." "${ROOTFS_DIR}/home/coustom/.local/"
        # Restore our generated autostart after copying /etc/skel.
        cp "${AUTOSTART_DIR}/autostart" "${SKEL}/.config/openbox/autostart"
    fi

    # Hide redundant/backend desktop entries so Applications stays clean and duplicate-free.
    for hidden_entry in \
        org.xfce.mousepad-settings.desktop \
        mpv.desktop \
        python3.11.desktop \
        python3.13.desktop \
        openbox.desktop \
        kcm_trash.desktop; do
        hf="${ROOTFS_DIR}/usr/share/applications/${hidden_entry}"
        if [[ -f "${hf}" ]] && ! grep -q '^NoDisplay=true' "${hf}"; then
            printf '\nNoDisplay=true\n' >> "${hf}"
        fi
    done

    # .xinitrc — start Openbox (which then runs autostart above)
    cat > "${ROOTFS_DIR}/home/coustom/.xinitrc" <<'XINITRC_EOF'
exec openbox-session
XINITRC_EOF

    # .bash_profile — auto-start X on tty1 login (no display manager needed)
    cat > "${ROOTFS_DIR}/home/coustom/.bash_profile" <<'BASH_PROFILE_EOF'
# Auto-start the graphical session on tty1
[[ -z ${DISPLAY:-} && $(tty) == /dev/tty1 ]] && exec startx
BASH_PROFILE_EOF

    # Fix ownership for everything we just created in the user's home
    chroot "${ROOTFS_DIR}" chown -R coustom:coustom /home/coustom

    # Install the Phase 4.4 live-to-disk installer backend.
    INSTALLER_BIN_SRC="${SCRIPT_DIR}/../tools/installer/coustom-install.sh"
    if [[ -f "${INSTALLER_BIN_SRC}" ]]; then
        install -d -m 0755 "${ROOTFS_DIR}/usr/local/sbin"
        install -m 0755 "${INSTALLER_BIN_SRC}" "${ROOTFS_DIR}/usr/local/sbin/coustom-install"
    fi

    # Install seamless .exe / .apk runners and kernel binfmt_misc config.
    COMPAT_SRC="${SCRIPT_DIR}/../tools/compat"
    if [[ -d "${COMPAT_SRC}" ]]; then
        install -d -m 0755 "${ROOTFS_DIR}/usr/local/bin" "${ROOTFS_DIR}/etc/binfmt.d"
        [[ -f "${COMPAT_SRC}/coustom-run-exe.sh" ]] && install -m 0755 "${COMPAT_SRC}/coustom-run-exe.sh" "${ROOTFS_DIR}/usr/local/bin/coustom-run-exe"
        [[ -f "${COMPAT_SRC}/coustom-run-apk.sh" ]] && install -m 0755 "${COMPAT_SRC}/coustom-run-apk.sh" "${ROOTFS_DIR}/usr/local/bin/coustom-run-apk"
        [[ -f "${COMPAT_SRC}/coustom-setup-apk.sh" ]] && install -m 0755 "${COMPAT_SRC}/coustom-setup-apk.sh" "${ROOTFS_DIR}/usr/local/bin/coustom-setup-apk"
        [[ -f "${COMPAT_SRC}/coustom-compat.conf" ]] && install -m 0644 "${COMPAT_SRC}/coustom-compat.conf" "${ROOTFS_DIR}/etc/binfmt.d/coustom-compat.conf"
    fi

    # Install first-boot wizard to replace placeholder coustom:coustom on non-live boots.
    FIRSTBOOT_SRC="${SCRIPT_DIR}/../tools/firstboot/coustom-firstboot.sh"
    FIRSTBOOT_UNIT="${SCRIPT_DIR}/../tools/firstboot/coustom-firstboot.service"
    if [[ -f "${FIRSTBOOT_SRC}" && -f "${FIRSTBOOT_UNIT}" ]]; then
        install -d -m 0755 "${ROOTFS_DIR}/usr/local/sbin" "${ROOTFS_DIR}/etc/coustom-os" \
            "${ROOTFS_DIR}/etc/systemd/system/multi-user.target.wants"
        install -m 0755 "${FIRSTBOOT_SRC}" "${ROOTFS_DIR}/usr/local/sbin/coustom-firstboot"
        install -m 0644 "${FIRSTBOOT_UNIT}" "${ROOTFS_DIR}/etc/systemd/system/coustom-firstboot.service"
        ln -sf ../coustom-firstboot.service \
            "${ROOTFS_DIR}/etc/systemd/system/multi-user.target.wants/coustom-firstboot.service"
        touch "${ROOTFS_DIR}/etc/coustom-os/.firstboot-pending"
    fi

    log INFO "DE installation complete."
else
    log WARN "de/ directory not found at ${DE_SRC} — skipping Phase 2 DE install."
fi

log INFO "Chroot setup complete."
