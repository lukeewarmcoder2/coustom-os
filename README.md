# Coustom OS

Lightweight custom Linux distro with a Windows-style Python desktop environment.
Base decisions live in `coustom-os-knowledge.txt` (project file) — this repo implements them.

## Roadmap

- **Phase 1 (this drop) — Build pipeline.** `build/` scripts take a bare Debian
  mirror to a bootable hybrid BIOS/UEFI `.iso`: debootstrap → chroot (kernel,
  systemd, X11/Openbox, Python/PyQt6 deps) → squashfs + GRUB packaging.
- **Phase 2 — Desktop Environment.** Python (PyQt6) taskbar, start menu
  (reads `/usr/share/applications/*.desktop`), file manager, settings panel.
- **Phase 3 — Optimization.** RAM profiling against the <500MB idle target;
  Nuitka/PyInstaller compilation of the DE if Python startup bottlenecks boot.
- **Phase 4 — Desktop polish & installer.** `de/desktop.py`, `de/lockscreen.py`,
  vector icons (`de/icons.py`), and the live-to-disk installer (`de/installer.py`
  + `tools/installer/coustom-install.sh`).

## Usage (Phase 1)

Host packages:

- Arch/Garuda: `debootstrap debian-archive-keyring squashfs-tools libisoburn mtools dosfstools grub`
- Debian/Ubuntu: `debootstrap debian-archive-keyring squashfs-tools xorriso mtools dosfstools grub-pc-bin grub-efi-amd64-bin`

Boot test: `sudo ./run_build.sh --probe`, then
`../tools/boot-test/boot_test.py <iso>`.

```bash
cd build
sudo ./run_build.sh
```

Output ISO lands in `/var/lib/coustom-os-build/output/`. Logs are written per-stage
to `/var/lib/coustom-os-build/logs/`; the orchestrator stops on first failure.

Each stage is idempotent-ish and can be re-run individually:

```bash
sudo ./01_bootstrap_rootfs.sh   # skips if rootfs already exists
sudo ./02_chroot_setup.sh       # safe to re-run; apt-get is idempotent
sudo ./03_build_iso.sh          # re-squashes + rebuilds the ISO
```

## Blood toolchain

`build/05_install_blood.sh` installs the pinned Blood release into
`/opt/blood` (with `clang-16`) and builds the native Blood helpers:
- `coustom-info` (`blood/sysinfo`) — procfs/OS snapshot (`--json`), used by Settings → About.
- `coustom-apps` (`blood/apps`) — precedence-aware XDG `.desktop` scanner (`--json`), used by the Start menu via `de/desktop_entry.py` (with a Python fallback when absent).
- `coustom-status` (`blood/status`) — volume (`amixer`), network/connections (`nmcli`), and battery (`sysfs`) query & action CLI (`--json`), used by `de/tray.py`, `de/taskbar.py`, and `de/settings.py` (with Python fallbacks when absent).
- `coustom-config` (`blood/config`) — validated, atomic settings store (`~/.config/coustom-os/settings.json`, `--json`/`get`/`set`/`save-json`/`reset`), used by `de/config.py`.
- `coustom-display` (`blood/display`) — `xrandr` output/mode parser and resolution setter (`--json` / `set`), used by `de/settings.py`.

Skip it with `sudo WITH_BLOOD=0 ./run_build.sh`; `clang-16` stays in a rootfs
that already has it. Stage 2 must run with the same `WITH_BLOOD` value.

The toolchain needs an x86-64-v3 CPU. Shipped helper binaries are built for
generic x86-64. Blood is pre-alpha: do not build anything security-sensitive
with it.

## Known Phase-1 gaps (tracked, not blocking)

- `coustom:coustom` is a placeholder login — must be replaced with a real
  first-boot user setup before this touches real hardware.
- X11/Openbox only, no Wayland path — deliberate, see
  `docs/decisions/ADR-001-display-server-choice.md`.
- DE packages are installed but nothing is launched yet — Phase 2 wires
  Openbox's autostart to the taskbar/start-menu processes.

## New C++20 / Qt6 shell (`ui/`)

Side-by-side native shell prototype (Garuda-inspired cyan/violet accents over a
macOS-style midnight glass top bar, floating dock, Spotlight launcher, and
procedural aurora wallpaper) powered asynchronously by all 5 Blood JSON helpers,
with event-driven X11 window tracking (`QSocketNotifier`, zero polling).

```bash
cd ui
make -j$(nproc)
./build/coustom-shell
```

`build/06_build_ui.sh` builds `coustom-shell` inside the Bookworm chroot and
sets it as the default ISO session (`UI_SHELL=cpp`). Pass `UI_SHELL=python` to
both Stage 2 and Stage 6 (or `sudo UI_SHELL=python ./run_build.sh`) to fall back
to `de/session.py`.
