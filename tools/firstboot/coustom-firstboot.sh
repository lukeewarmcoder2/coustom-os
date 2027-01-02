#!/usr/bin/env bash
# Coustom OS — First-boot setup wizard (replaces placeholder coustom:coustom).
# Runs once on non-live boots while /etc/coustom-os/.firstboot-pending exists.

set -euo pipefail

SENTINEL="/etc/coustom-os/.firstboot-pending"
DRY_RUN=0
if [[ "${1:-}" == "--dry-run" ]]; then
    DRY_RUN=1
fi

if [[ "${DRY_RUN}" -eq 0 ]]; then
    [[ -f "${SENTINEL}" ]] || exit 0
    if [[ -e /run/live/medium ]]; then
        exit 0
    fi
    if [[ "${EUID}" -ne 0 ]]; then
        echo "ERROR: coustom-firstboot must run as root." >&2
        exit 1
    fi
fi

# If coustom-install already created a real sudo-capable user besides 'coustom',
# just retire the placeholder account if present and clear the sentinel.
existing_users="$(awk -F: '$3 >= 1000 && $3 < 65000 && $1 != "coustom" && $1 != "nobody" { print $1 }' /etc/passwd || true)"
if [[ -n "${existing_users}" ]]; then
    if [[ "${DRY_RUN}" -eq 1 ]]; then
        echo "[dry-run] Non-placeholder user(s) found: ${existing_users//$'\n'/, }"
        echo "[dry-run] Would lock placeholder 'coustom' (if present) and remove ${SENTINEL}."
        exit 0
    fi
    if id coustom >/dev/null 2>&1; then
        passwd -l coustom >/dev/null 2>&1 || true
    fi
    rm -f -- "${SENTINEL}"
    exit 0
fi

if [[ "${DRY_RUN}" -eq 1 ]]; then
    echo "[dry-run] Would prompt for hostname, username, password (via stdin to chpasswd), and autologin."
    echo "[dry-run] Would copy /etc/skel, lock/replace 'coustom', and remove ${SENTINEL}."
    exit 0
fi

clear || true
cat <<'BANNER'
========================================
        Coustom OS — First Boot
========================================
Replace the placeholder login before use.

BANNER

HOSTNAME_VAL=""
while true; do
    read -r -p "Hostname [coustom-os]: " HOSTNAME_VAL || true
    HOSTNAME_VAL="${HOSTNAME_VAL:-coustom-os}"
    if [[ "${HOSTNAME_VAL}" =~ ^[a-zA-Z0-9]([a-zA-Z0-9-]{0,61}[a-zA-Z0-9])?$ ]]; then
        break
    fi
    echo "Invalid hostname (use letters, digits, hyphens)."
done

USERNAME_VAL=""
while true; do
    read -r -p "Username: " USERNAME_VAL || true
    if [[ "${USERNAME_VAL}" =~ ^[a-z_][a-z0-9_-]{0,31}$ && "${USERNAME_VAL}" != "root" ]]; then
        break
    fi
    echo "Invalid username (lowercase letters, digits, '_' or '-'; not root)."
done

PW1=""
PW2=""
while true; do
    read -r -s -p "Password for ${USERNAME_VAL}: " PW1 || true
    echo
    if [[ ${#PW1} -lt 6 ]]; then
        echo "Password must be at least 6 characters."
        continue
    fi
    read -r -s -p "Confirm password: " PW2 || true
    echo
    if [[ "${PW1}" != "${PW2}" ]]; then
        echo "Passwords do not match."
        continue
    fi
    break
done
unset PW2

read -r -p "Enable autologin on tty1? [y/N]: " AUTO_ANS || true
ENABLE_AUTOLOGIN=0
if [[ "${AUTO_ANS,,}" == "y" || "${AUTO_ANS,,}" == "yes" ]]; then
    ENABLE_AUTOLOGIN=1
fi

echo "${HOSTNAME_VAL}" > /etc/hostname
if [[ -f /etc/hosts ]]; then
    sed -i -E "s/^127\.0\.1\.1.*/127.0.1.1\t${HOSTNAME_VAL}/" /etc/hosts || true
fi

groupadd -f netdev
if ! id "${USERNAME_VAL}" >/dev/null 2>&1; then
    useradd -m -s /bin/bash "${USERNAME_VAL}"
fi
usermod -aG sudo,audio,video,netdev "${USERNAME_VAL}"

# Feed password via stdin so it never appears in argv or process listings.
printf '%s:%s\n' "${USERNAME_VAL}" "${PW1}" | chpasswd
unset PW1

USER_HOME="$(getent passwd "${USERNAME_VAL}" | cut -d: -f6)"
if [[ -d /etc/skel/.config ]]; then
    mkdir -p "${USER_HOME}/.config"
    cp -an /etc/skel/.config/. "${USER_HOME}/.config/"
fi
if [[ -d /etc/skel/.local ]]; then
    mkdir -p "${USER_HOME}/.local"
    cp -an /etc/skel/.local/. "${USER_HOME}/.local/"
fi
if [[ ! -f "${USER_HOME}/.xinitrc" ]]; then
    echo "exec openbox-session" > "${USER_HOME}/.xinitrc"
fi
if [[ ! -f "${USER_HOME}/.bash_profile" ]]; then
    cat > "${USER_HOME}/.bash_profile" <<'BP_EOF'
[[ -z ${DISPLAY:-} && $(tty) == /dev/tty1 ]] && exec startx
BP_EOF
fi
chown -R "${USERNAME_VAL}:${USERNAME_VAL}" "${USER_HOME}"

mkdir -p /etc/systemd/system/getty@tty1.service.d
if [[ "${ENABLE_AUTOLOGIN}" -eq 1 ]]; then
    cat > /etc/systemd/system/getty@tty1.service.d/override.conf <<EOC
[Service]
ExecStart=
ExecStart=-/sbin/agetty --autologin ${USERNAME_VAL} --noclear %I \$TERM
EOC
else
    rm -f -- /etc/systemd/system/getty@tty1.service.d/override.conf
fi

if [[ "${USERNAME_VAL}" != "coustom" ]] && id coustom >/dev/null 2>&1; then
    passwd -l coustom >/dev/null 2>&1 || true
    usermod -s /usr/sbin/nologin coustom >/dev/null 2>&1 || true
fi

rm -f -- "${SENTINEL}"
echo "Setup complete. Starting login..."
