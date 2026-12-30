#!/usr/bin/env bash
# Runs inside the guest (test builds only); reports health over ttyS0.
set -uo pipefail   # no -e: a failing check must still produce a report

readonly PORT=/dev/ttyS0
readonly DE_PATTERN="${DE_PATTERN:-coustom-shell|de/session\.py}"
readonly WAIT_SECS="${WAIT_SECS:-240}"
readonly SETTLE_SECS="${SETTLE_SECS:-60}"

[[ -c $PORT ]] || exit 0
# A serial getty or missing UART must not break the boot.
exec >"$PORT" 2>/dev/null || exit 0

echo "@@PROBE_START"

de_running=no
for ((i = 0; i < WAIT_SECS; i += 2)); do
    if pgrep -f -- "$DE_PATTERN" >/dev/null; then
        de_running=yes
        break
    fi
    sleep 2
done

# Let startup allocations settle before measuring idle RAM.
sleep "$SETTLE_SECS"
# The DE may have crashed while we were waiting.
pgrep -f -- "$DE_PATTERN" >/dev/null || de_running=no

echo "de_running=$de_running"
awk '/^MemTotal:/ {t=$2} /^MemAvailable:/ {a=$2}
     END {printf "mem_total_mib=%d\nmem_used_mib=%d\n", t/1024, (t-a)/1024}' /proc/meminfo
echo "failed_units=$(systemctl list-units --state=failed --no-legend --plain | grep -c .)"
echo "--- failed units"
systemctl list-units --state=failed --no-legend --plain
echo "--- boot time"
systemd-analyze time 2>&1
echo "--- top RSS (KiB)"
ps -eo rss=,args= --sort=-rss | head -n 12 | cut -c1-120
echo "--- errors"
journalctl -b -p err --no-pager -q | tail -n 30
echo "@@PROBE_END"
