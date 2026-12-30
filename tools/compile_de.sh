#!/usr/bin/env bash
# -----------------------------------------------------------------------
# Coustom OS — Nuitka DE Compilation Script
#
# Compiles the startup-critical DE Python modules into native .so files
# using Nuitka's --module mode.  This replaces .py files in-place so
# Python still imports them normally but skips the parse/compile step.
#
# Usage (inside chroot or on the target):
#   ./compile_de.sh [DE_DIR]
#
# Default DE_DIR: /opt/coustom-os/de
# -----------------------------------------------------------------------

set -euo pipefail

DE_DIR="${1:-/opt/coustom-os/de}"

if [[ ! -d "$DE_DIR" ]]; then
    echo "ERROR: DE directory not found at ${DE_DIR}" >&2
    exit 1
fi

# Check dependencies
for cmd in python3 gcc; do
    command -v "$cmd" >/dev/null 2>&1 || {
        echo "ERROR: '$cmd' not found. Install it before compiling." >&2
        exit 1
    }
done

# Check if Nuitka is installed
if ! python3 -m nuitka --version &>/dev/null; then
    echo "Installing Nuitka..."
    python3 -m pip install --break-system-packages nuitka 2>/dev/null \
        || python3 -m pip install nuitka
fi

# Startup-critical modules to compile.
# filemanager.py and settings.py are launched on-demand, not worth the
# compilation time and binary size for startup optimisation.
MODULES=(
    config
    desktop_entry
    tray
    taskbar
    startmenu
    notifications
    session
)

echo "=== Nuitka DE Compilation ==="
echo "  DE directory: ${DE_DIR}"
echo "  Modules: ${MODULES[*]}"
echo ""

FAILED=0

for mod in "${MODULES[@]}"; do
    src="${DE_DIR}/${mod}.py"
    if [[ ! -f "$src" ]]; then
        echo "  SKIP: ${mod}.py not found"
        continue
    fi

    echo -n "  Compiling ${mod}.py → ${mod}.so ... "

    # Compile as a module (.py → .so)
    if python3 -m nuitka \
        --module \
        --enable-plugin=pyqt6 \
        --remove-output \
        --output-dir="${DE_DIR}" \
        --no-pyi-file \
        "$src" &>/tmp/nuitka_${mod}.log; then

        # Nuitka produces module_name.cpython-3XX-x86_64-linux-gnu.so
        # Find the .so and create a simple symlink or rename so Python
        # can import it as "import config" etc.
        so_file=$(find "${DE_DIR}" -maxdepth 1 -name "${mod}.cpython-*.so" -print -quit)
        if [[ -n "$so_file" ]]; then
            # Back up the original .py (keep for debugging)
            mv "$src" "${src}.bak"
            echo "OK ($(du -h "$so_file" | cut -f1))"
        else
            echo "WARN: .so not found after compilation"
        fi
    else
        echo "FAIL (see /tmp/nuitka_${mod}.log)"
        FAILED=$(( FAILED + 1 ))
    fi
done

echo ""
if (( FAILED > 0 )); then
    echo "  ${FAILED} module(s) failed to compile."
    echo "  The original .py files are still in place — the DE will work fine."
    exit 1
else
    echo "  All startup modules compiled successfully."
    echo "  Original .py files backed up as .py.bak"
fi
