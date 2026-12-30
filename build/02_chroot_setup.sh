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

# Silence pam_env missing-file notice without pulling the full locales package.
if [[ ! -f /etc/default/locale ]]; then
    echo "LANG=C.UTF-8" > /etc/default/locale
fi

# Crypto hardening (Bookworm baseline: TLS 1.2+ w/ X25519 & hybrid PQC SSH client).
# Rebasing to OpenSSL 3.5+ / OpenSSH 10+ in 0.2.0 unlocks X25519MLKEM768 + mlkem768x25519-sha256.
mkdir -p /etc/ssh/ssh_config.d
cat > /etc/ssh/ssh_config.d/10-coustom-pqc.conf <<'SSH_EOF'
Host *
    KexAlgorithms sntrup761x25519-sha512@openssh.com,curve25519-sha256,curve25519-sha256@libssh.org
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
        "\n# Coustom OS TLS baseline (Bookworm OpenSSL 3.0)\n"
        "[ssl_sect]\n"
        "system_default = system_default_sect\n\n"
        "[system_default_sect]\n"
        "MinProtocol = TLSv1.2\n"
        "CipherString = DEFAULT:@SECLEVEL=2\n"
        "Groups = X25519:secp384r1:prime256v1\n"
    )
    p.write_text(txt, encoding="utf-8")
SSLPY
fi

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
read -ra PACKAGES <<<"${BASE_PACKAGES} ${FIRMWARE_PACKAGES} ${DISPLAY_PACKAGES} ${PYTHON_PACKAGES} ${APP_PACKAGES} ${INSTALLER_PACKAGES}"
if [[ $WITH_BLOOD == 1 ]]; then
    read -ra EXTRA <<<"${BLOOD_PACKAGES}"
    PACKAGES+=("${EXTRA[@]}")
fi
if [[ $UI_SHELL == cpp ]]; then
    read -ra UI_EXTRA <<<"${UI_BUILD_PACKAGES}"
    PACKAGES+=("${UI_EXTRA[@]}")
fi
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
if command -v xcompmgr >/dev/null 2>&1; then
    xcompmgr -n >/dev/null 2>&1 &
    sleep 0.2
fi
if [ -x /usr/local/bin/coustom-shell ]; then
    /usr/local/bin/coustom-shell &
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
                 "${SKEL}/.local/share/gtksourceview-4/styles"
        [[ -f "${THEME_SRC}/gtk-3.0/settings.ini" ]] && cp "${THEME_SRC}/gtk-3.0/settings.ini" "${SKEL}/.config/gtk-3.0/"
        [[ -f "${THEME_SRC}/gtk-3.0/gtk.css" ]] && cp "${THEME_SRC}/gtk-3.0/gtk.css" "${SKEL}/.config/gtk-3.0/"
        [[ -f "${THEME_SRC}/lxterminal/lxterminal.conf" ]] && cp "${THEME_SRC}/lxterminal/lxterminal.conf" "${SKEL}/.config/lxterminal/"
        [[ -f "${THEME_SRC}/falkon/settings.ini" ]] && cp "${THEME_SRC}/falkon/settings.ini" "${SKEL}/.config/falkon/profiles/default/"
        [[ -f "${THEME_SRC}/gtksourceview-4/coustom-midnight.xml" ]] && cp "${THEME_SRC}/gtksourceview-4/coustom-midnight.xml" "${SKEL}/.local/share/gtksourceview-4/styles/"
        # Patch default Openbox rc.xml with CoustomMidnight theme + macOS left buttons.
        if [[ -f "${ROOTFS_DIR}/etc/xdg/openbox/rc.xml" ]]; then
            python3 - "${ROOTFS_DIR}/etc/xdg/openbox/rc.xml" "${SKEL}/.config/openbox/rc.xml" <<'OBPY'
import re, sys
src, dst = sys.argv[1], sys.argv[2]
txt = open(src, "r", encoding="utf-8").read()
txt = re.sub(r"(<theme>\s*<name>)[^<]*(</name>)", r"\1CoustomMidnight\2", txt, count=1)
txt = re.sub(r"<titleLayout>[^<]*</titleLayout>", "<titleLayout>CIML</titleLayout>", txt, count=1)
open(dst, "w", encoding="utf-8").write(txt)
OBPY
        fi
        cp -a "${SKEL}/.config/." "${ROOTFS_DIR}/home/coustom/.config/"
        cp -a "${SKEL}/.local/." "${ROOTFS_DIR}/home/coustom/.local/"
        # Restore our generated autostart after copying /etc/skel.
        cp "${AUTOSTART_DIR}/autostart" "${SKEL}/.config/openbox/autostart"
    fi

    # Hide redundant Mousepad settings desktop entry so the launcher stays crisp.
    if [[ -f "${ROOTFS_DIR}/usr/share/applications/org.xfce.mousepad-settings.desktop" ]]; then
        if ! grep -q '^NoDisplay=true' "${ROOTFS_DIR}/usr/share/applications/org.xfce.mousepad-settings.desktop"; then
            printf '\nNoDisplay=true\n' >> "${ROOTFS_DIR}/usr/share/applications/org.xfce.mousepad-settings.desktop"
        fi
    fi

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

    log INFO "DE installation complete."
else
    log WARN "de/ directory not found at ${DE_SRC} — skipping Phase 2 DE install."
fi

log INFO "Chroot setup complete."
