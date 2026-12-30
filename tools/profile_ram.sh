#!/usr/bin/env bash
# -----------------------------------------------------------------------
# Coustom OS — Runtime RAM Profiler
#
# Run inside a booted Coustom OS session (or via SSH into a QEMU guest).
# Waits for idle, then collects per-process PSS, system-wide totals,
# and prints a PASS/FAIL verdict against the <500 MB target.
#
# Usage:  sudo ./profile_ram.sh [--wait SECONDS] [--json FILE]
# -----------------------------------------------------------------------

set -euo pipefail

# --- Config ---
TARGET_MB=500
WAIT_SECONDS=30
JSON_OUT=""

# --- Parse args ---
while [[ $# -gt 0 ]]; do
    case "$1" in
        --wait)   WAIT_SECONDS="$2"; shift 2 ;;
        --json)   JSON_OUT="$2"; shift 2 ;;
        --help|-h)
            echo "Usage: sudo $0 [--wait SECS] [--json OUTFILE]"
            echo "  --wait  Seconds to wait for idle before profiling (default: 30)"
            echo "  --json  Write results as JSON to this file"
            exit 0
            ;;
        *) echo "Unknown arg: $1" >&2; exit 1 ;;
    esac
done

# --- Require root (reading /proc/*/smaps_rollup needs it) ---
if [[ "${EUID}" -ne 0 ]]; then
    echo "ERROR: $0 must be run as root." >&2
    exit 1
fi

# --- Colour helpers ---
RED='\033[0;31m'
YELLOW='\033[0;33m'
GREEN='\033[0;32m'
CYAN='\033[0;36m'
BOLD='\033[1m'
RESET='\033[0m'

colour_for_mb() {
    local mb=$1
    if (( mb < 400 )); then echo -e "${GREEN}"
    elif (( mb < TARGET_MB )); then echo -e "${YELLOW}"
    else echo -e "${RED}"
    fi
}

# --- Wait for idle ---
echo -e "${CYAN}Waiting ${WAIT_SECONDS}s for system to reach idle...${RESET}"
sleep "${WAIT_SECONDS}"

# -----------------------------------------------------------------------
# 1. System-wide memory from /proc/meminfo
# -----------------------------------------------------------------------
echo -e "\n${BOLD}=== System Memory ===${RESET}"

declare -A meminfo
while IFS=': ' read -r key val _unit; do
    meminfo["$key"]="$val"
done < /proc/meminfo

mem_total_kb=${meminfo[MemTotal]:-0}
mem_free_kb=${meminfo[MemFree]:-0}
mem_avail_kb=${meminfo[MemAvailable]:-0}
buffers_kb=${meminfo[Buffers]:-0}
cached_kb=${meminfo[Cached]:-0}
swap_total_kb=${meminfo[SwapTotal]:-0}
swap_free_kb=${meminfo[SwapFree]:-0}

mem_total_mb=$(( mem_total_kb / 1024 ))
mem_used_mb=$(( (mem_total_kb - mem_avail_kb) / 1024 ))
mem_avail_mb=$(( mem_avail_kb / 1024 ))

printf "  %-20s %6d MB\n" "Total RAM:" "$mem_total_mb"
printf "  %-20s %6d MB\n" "Used (excl. cache):" "$mem_used_mb"
printf "  %-20s %6d MB\n" "Available:" "$mem_avail_mb"
printf "  %-20s %6d MB\n" "Buffers:" "$(( buffers_kb / 1024 ))"
printf "  %-20s %6d MB\n" "Cached:" "$(( cached_kb / 1024 ))"
if (( swap_total_kb > 0 )); then
    printf "  %-20s %6d MB (free: %d MB)\n" "Swap:" "$(( swap_total_kb / 1024 ))" "$(( swap_free_kb / 1024 ))"
fi

# -----------------------------------------------------------------------
# 2. Per-process PSS (from smaps_rollup — no smem dependency)
# -----------------------------------------------------------------------
echo -e "\n${BOLD}=== Per-Process PSS (Top 20) ===${RESET}"
printf "  ${BOLD}%-8s  %-40s  %10s${RESET}\n" "PID" "COMMAND" "PSS (KB)"

declare -A proc_pss
total_pss_kb=0

for smaps in /proc/[0-9]*/smaps_rollup; do
    pid_dir="$(dirname "$smaps")"
    pid="$(basename "$pid_dir")"

    # Read PSS from smaps_rollup
    pss_kb=0
    while IFS=': ' read -r key val _; do
        if [[ "$key" == "Pss" ]]; then
            pss_kb="$val"
            break
        fi
    done < "$smaps" 2>/dev/null || continue

    # Get command name
    cmdline="$(tr '\0' ' ' < "${pid_dir}/cmdline" 2>/dev/null | cut -c1-40)" || continue
    if [[ -z "$cmdline" ]]; then
        cmdline="$(cat "${pid_dir}/comm" 2>/dev/null)" || cmdline="[unknown]"
    fi

    proc_pss["${pid}:${cmdline}"]="$pss_kb"
    total_pss_kb=$(( total_pss_kb + pss_kb ))
done

# Sort by PSS descending, print top 20
for entry in "${!proc_pss[@]}"; do
    echo "${proc_pss[$entry]} ${entry}"
done | sort -rn | head -20 | while read -r pss_kb rest; do
    pid="${rest%%:*}"
    cmd="${rest#*:}"
    printf "  %-8s  %-40s  %10d\n" "$pid" "$cmd" "$pss_kb"
done

total_pss_mb=$(( total_pss_kb / 1024 ))
echo -e "  ${BOLD}Total PSS: ${total_pss_mb} MB${RESET}"

# -----------------------------------------------------------------------
# 3. DE-specific breakdown
# -----------------------------------------------------------------------
echo -e "\n${BOLD}=== DE Component Breakdown ===${RESET}"

declare -A de_components=(
    ["session.py"]="DE Session"
    ["taskbar"]="Taskbar"
    ["startmenu"]="Start Menu"
    ["openbox"]="Openbox WM"
    ["Xorg"]="X Server"
    ["python3"]="Python (all)"
)

for pattern in "${!de_components[@]}"; do
    label="${de_components[$pattern]}"
    comp_pss=0
    for entry in "${!proc_pss[@]}"; do
        if [[ "$entry" == *"$pattern"* ]]; then
            comp_pss=$(( comp_pss + proc_pss[$entry] ))
        fi
    done
    if (( comp_pss > 0 )); then
        printf "  %-20s  %6d KB  (%d MB)\n" "$label" "$comp_pss" "$(( comp_pss / 1024 ))"
    fi
done

# -----------------------------------------------------------------------
# 4. Systemd service summary (if systemd-cgtop is available)
# -----------------------------------------------------------------------
if command -v systemd-cgtop &>/dev/null; then
    echo -e "\n${BOLD}=== Systemd Services (Top 10 by Memory) ===${RESET}"
    systemd-cgtop --batch -n1 --order=memory 2>/dev/null | head -12 || true
fi

# -----------------------------------------------------------------------
# 5. Verdict
# -----------------------------------------------------------------------
echo -e "\n${BOLD}=== VERDICT ===${RESET}"
colour=$(colour_for_mb "$mem_used_mb")
echo -e "  Idle RAM usage: ${colour}${BOLD}${mem_used_mb} MB${RESET}  /  ${TARGET_MB} MB target"

if (( mem_used_mb < TARGET_MB )); then
    echo -e "  ${GREEN}${BOLD}✓ PASS${RESET} — under the ${TARGET_MB} MB idle target"
    verdict="PASS"
else
    echo -e "  ${RED}${BOLD}✗ FAIL${RESET} — exceeds the ${TARGET_MB} MB idle target by $(( mem_used_mb - TARGET_MB )) MB"
    verdict="FAIL"
fi

# -----------------------------------------------------------------------
# 6. Optional JSON output
# -----------------------------------------------------------------------
if [[ -n "$JSON_OUT" ]]; then
    cat > "$JSON_OUT" <<JSONEOF
{
  "timestamp": "$(date -Iseconds)",
  "verdict": "${verdict}",
  "target_mb": ${TARGET_MB},
  "system": {
    "mem_total_mb": ${mem_total_mb},
    "mem_used_mb": ${mem_used_mb},
    "mem_available_mb": ${mem_avail_mb},
    "buffers_mb": $(( buffers_kb / 1024 )),
    "cached_mb": $(( cached_kb / 1024 )),
    "swap_total_mb": $(( swap_total_kb / 1024 )),
    "swap_free_mb": $(( swap_free_kb / 1024 ))
  },
  "total_pss_mb": ${total_pss_mb}
}
JSONEOF
    echo -e "\n  JSON report written to: ${JSON_OUT}"
fi

echo ""
