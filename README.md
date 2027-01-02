# Coustom OS

Lightweight, privacy-first custom Linux distro (Debian Trixie base) with a native
C++20 / Qt6 **Midnight Glass** desktop shell and Blood-powered system helpers.
Designed for X11/Openbox with zero Electron, zero telemetry, and a `<500 MB` idle RAM target.

## Highlights

- **Native C++20 / Qt6 Shell (`ui/build/coustom-shell`)**
  - **Floating Glass Islands Top Bar** with workspaces (`1..N`, active + occupied indicators), live `/proc` CPU/RAM micro-island (zero subprocesses), in-memory **Clipboard History** (auto-wiped on lock), Control Center (Wi-Fi scan/connect, Audio, Backlight Brightness, instant & 3s Screenshot), Calendar + Focus Timer (`5m` / `15m` / `25m`), and integrated D-Bus notification daemon (`org.freedesktop.Notifications`).
  - **Dynamic Central Pill** expanding smoothly for active `coustom-music` playback (local `0600` status file + 4-bar animated waveform), Focus Timer countdown, and notification flashes (zero idle CPU).
  - **MRU Alt-Tab Window Switcher**, floating dock (with pinned Music app), Spotlight launcher, and procedural aurora wallpaper.
  - **Global X11 Hotkeys** (`QSocketNotifier`, zero polling): `Alt+Space` / `Super+Space` (launcher), `Alt+Tab` / `Alt+Shift+Tab` (window switcher), `Ctrl+Alt+L` (lock), `Ctrl+Alt+Left`/`Right` (switch workspace), `Print` (built-in screenshot → `~/Pictures/Screenshots/`).
- **Native App Suite (`ui/src/apps/`)**
  - `coustom-files` — breadcrumbs, Blood listing, hidden files (`Ctrl+H`), XDG Trash (`Move to Trash` / `Restore` / `Empty Trash`), inline preview pane (`Space`).
  - `coustom-settings` — Display (`coustom-display`), Network & Sound (`coustom-status`), Theme/Wallpaper (`coustom-config`).
  - `coustom-monitor` — Donut gauges + Bezier sparklines, sortable columns, state filter pills (`All`/`Running`/`Sleeping`), pause/resume, interval selector, `SIGTERM`/`SIGKILL`.
  - `coustom-notes` — Markdown editor with Edit/Split/Preview (`QTextBrowser`, links disabled for privacy), pinned notes (`.pins.json`), export (`.md`/`.html`), atomic save (`coustom-notes-index`).
  - `coustom-music` — Mystify-inspired **100% offline** local music player via private `AF_UNIX` `mpv` IPC (`--no-config --load-scripts=no --no-ytdl`), recursive library & playlists, **Queue with Undo**, offline synced `.lrc` lyrics, and 6-band Equalizer (`lavfi=[equalizer=...]`).
  - `coustom-calc`, `coustom-about`, `coustom-lock`.
- **Glass Theme (`picom` + Beer-Lambert/Fresnel math)** — hardware GPUs get `picom` `dual_kawase` frosted blur (`ui/themes/picom/picom-glx.conf`); QEMU/software VMs auto-fall back to `xrender` (`picom-sw.conf`). Shell panels and all native apps share `design::paintGlassSurface()` / `design::applyGlassWindow()`.

## Build Pipeline

Host packages:

- Arch/Garuda: `debootstrap debian-archive-keyring squashfs-tools libisoburn mtools dosfstools grub`
- Debian/Ubuntu: `debootstrap debian-archive-keyring squashfs-tools xorriso mtools dosfstools grub-pc-bin grub-efi-amd64-bin`

```bash
cd build
sudo ./run_build.sh          # full ISO build -> /var/lib/coustom-os-build/output/
sudo ./run_build.sh --probe  # build with boot probe, then ../tools/boot-test/boot_test.py <iso>
```

Individual stages:

```bash
sudo ./01_bootstrap_rootfs.sh   # Debian Trixie debootstrap (skips if rootfs exists)
sudo ./02_chroot_setup.sh       # kernel, systemd, X11/Openbox, backlight udev rule, first-boot setup
sudo ./05_install_blood.sh      # pinned Blood toolchain + 10 native helpers
sudo ./06_build_ui.sh           # builds all 9 C++20/Qt6 binaries inside chroot
sudo ./03_build_iso.sh          # squashfs + hybrid BIOS/UEFI GRUB ISO
```

Pass `UI_SHELL=python` to stages 2 & 6 to boot `de/session.py` instead, or `WITH_BLOOD=0` to stages 2 & 5 to omit Blood.

## Local UI Development

```bash
cd ui
make -j$(nproc)
./build/coustom-shell
```

[ui/.clangd](ui/.clangd) configures `-std=c++20` and Qt6 include paths for `clangd`.

## Blood Toolchain Helpers (10)

Built by `build/05_install_blood.sh` (pinned `BLOOD_VERSION` + SHA-256 in `build/00_config.sh`, requires x86-64-v3 host CPU; shipped binaries target generic x86-64). Blood is pre-alpha — do not build security-critical components with it.

| Binary | Source | Purpose |
| --- | --- | --- |
| `coustom-info` | `blood/sysinfo` | OS / procfs snapshot (`--json`) |
| `coustom-apps` | `blood/apps` | Precedence-aware XDG `.desktop` scanner |
| `coustom-status` | `blood/status` | Volume, network/Wi-Fi scan & connect, battery, backlight brightness |
| `coustom-config` | `blood/config` | Validated atomic settings store (`~/.config/coustom-os/settings.json`) |
| `coustom-display` | `blood/display` | `xrandr` output/mode parser and resolution setter |
| `coustom-calc-eval` | `blood/calc` | Calculator expression evaluator |
| `coustom-monitor-data` | `blood/monitor` | CPU, memory, load, and process table JSON snapshot |
| `coustom-notes-index` | `blood/notes` | Markdown note indexer & atomic saver |
| `coustom-files-list` | `blood/files` | Directory listing, filtering, and file-kind classifier |
| `coustom-music-index` | `blood/music` | Offline recursive audio scanner & synced `.lrc` parser |

## First-Boot Security & Privacy

- Live ISO boots with placeholder `coustom:coustom` for convenience.
- Disk installs via `tools/installer/coustom-install.sh` create the user's chosen account directly (password passed via `0600` temp file, never argv/logs).
- On non-live boots where no custom user exists yet, `tools/firstboot/coustom-firstboot.service` runs once on `tty1` to set hostname/user/password (via stdin to `chpasswd`), optionally disable autologin, and lock the placeholder `coustom` account.
- X11/Openbox only (no Wayland path) — see `docs/decisions/ADR-001-display-server-choice.md`.
- Legacy Python / PyQt6 DE (`de/`) is retained as fallback (`UI_SHELL=python`) and hosts the live-to-disk installer UI (`de/installer.py` + `tools/installer/coustom-install.sh`).
