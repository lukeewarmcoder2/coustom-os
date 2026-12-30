#!/usr/bin/env bash
# Usage: sudo ./install_probe.sh [--remove] <rootfs-dir>
set -euo pipefail

die() { printf 'error: %s\n' "$*" >&2; exit 1; }

remove=0
if [[ ${1:-} == --remove ]]; then remove=1; shift; fi
[[ $# -eq 1 ]] || die "usage: $0 [--remove] <rootfs-dir>"

root=$(realpath -e -- "$1") || die "no such directory: $1"
[[ $root != / ]] || die "refusing to modify the host root"
[[ -d $root/etc/systemd ]] || die "$root does not look like a systemd rootfs"
here=$(dirname -- "$(realpath -- "${BASH_SOURCE[0]}")")

bin=$root/usr/local/sbin/coustom-probe
unit=$root/etc/systemd/system/coustom-probe.service
link=$root/etc/systemd/system/multi-user.target.wants/coustom-probe.service

if ((remove)); then
    rm -f -- "$link" "$unit" "$bin"
    echo "probe removed from $root"
    exit 0
fi

install -D -m 0755 -- "$here/probe.sh" "$bin"
install -D -m 0644 -- "$here/coustom-probe.service" "$unit"
mkdir -p -- "$(dirname -- "$link")"
ln -sfn ../coustom-probe.service "$link"
echo "probe installed into $root"
