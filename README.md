<div align="center">

# Coustom OS

**A lean, privacy-first Debian Trixie desktop OS powered by a native C++20/Qt6 Midnight Glass shell and 11 Blood systems helpers.**

Zero Electron · Zero telemetry · Offline-first · Hybrid post-quantum defaults

[![Release](https://img.shields.io/github/v/release/lukeewarmcoder2/coustom-os?style=flat-square&color=7dcfff&label=release)](https://github.com/lukeewarmcoder2/coustom-os/releases/latest)
[![Base](https://img.shields.io/badge/base-Debian%2013%20Trixie-c0a3f9?style=flat-square)](https://www.debian.org/releases/trixie/)
[![Shell](https://img.shields.io/badge/shell-C%2B%2B20%20%2F%20Qt6-73daca?style=flat-square)](#native-app-suite-11-binaries)
[![Helpers](https://img.shields.io/badge/helpers-Blood%200.0.26%20(11)-f7768e?style=flat-square)](#blood-helpers-11-tools--3131-tests)
[![Idle RAM](https://img.shields.io/badge/idle%20RAM-~239%20MB%20est.-73daca?style=flat-square)](#measured-performance)

</div>

---

## Highlights

- **Midnight Glass Shell (`coustom-shell`)** — Floating glass islands top bar, animated **Dynamic Pill** (clock, `coustom-music` waveform, Focus Timer, notification flashes), live `/proc` CPU/RAM micro-island, persistent EWMH workspaces (`1..N`), MRU `Alt+Tab` switcher, in-memory clipboard history (wiped on lock), Wi-Fi & Control Center popups, Spotlight launcher, and integrated D-Bus notification daemon (`org.freedesktop.Notifications`).
- **Infinity Hub (`Settings → Infinity Hub`)** — Material-You accent extraction from wallpaper, pitch-black AMOLED mode, local `/proc` Privacy Chips (`● MIC`, `● CAM`), Power Profiles (`Saver` / `Balanced` / `Perf`), and configurable lock-screen clock styles.
- **Glass Optics (`picom`)** — Hardware GPUs use `dual_kawase` frosted blur (`ui/themes/picom/picom-glx.conf`); VMs and software displays auto-fall back to lightweight `xrender` (`picom-sw.conf`). Translucency and rim highlights use Beer-Lambert attenuation and Schlick Fresnel equations in `ui/src/design.hpp`.
- **Seamless `.exe` & `.apk` Support** — 64-bit `wine64` + `waydroid` / nested `weston` wired through `binfmt_misc` (`tools/compat/`). `waydroid` and `lxc` daemons stay **off at boot** and start only on demand when launching an `.apk`.
- **Low-Resource Kernel & Runtime Tuning** — Multi-stream `zram` (`lz4` primary + `zstd` recompression), MGLRU (`0x0007`), `earlyoom`, `libmimalloc3` (`MIMALLOC_PURGE_DELAY=0` scoped to `coustom-shell`), volatile `journald` (`16M` cap), `zstd` initramfs, and `xz -b 1M -Xdict-size 1M -Xbcj x86` SquashFS.
- **Post-Quantum Crypto Defaults** — OpenSSL `3.5+` TLS 1.3 (`X25519MLKEM768`), OpenSSH `10+` (`mlkem768x25519-sha256`), and dual Ed25519 + **ML-DSA-65** release signing.

## Measured Performance

| Metric | Before | After | Gain |
| --- | ---: | ---: | --- |
| Userspace boot (QEMU Live ISO) | `57.374s` | **`15.419s`** | **−73.1% (3.7× faster)** |
| Total boot (QEMU Live ISO) | `66.825s` | **`24.553s`** | **−63.3% (2.7× faster)** |
| Native UI binary suite (11 binaries, pre-strip) | `3,942,685 B` | **`1,952,538 B`** | **−50.5%** (`-Os -flto=auto --gc-sections`) |
| `coustom-shell` (pre-strip) | `809,539 B` | **`508,757 B`** | **−37.2%** |
| Build-time idle RAM estimate | — | **`~239 MB / 500 MB`** | `~261 MB` headroom |
| Live zram swap (2 GiB VM) | — | **`986.8 MiB`** (prio `100`) | Active on boot |
| `v0.2.0` ISO size (incl. Wine + Waydroid) | — | **`1016 MiB`** | `926 MiB` SquashFS |

## Download & Verify

Grab the latest release from [GitHub Releases](https://github.com/lukeewarmcoder2/coustom-os/releases/latest) and verify both integrity and post-quantum authenticity:

```bash
sha256sum -c SHA256SUMS
openssl pkeyutl -verify -pubin -inkey coustom-ed25519.pub.pem -rawin \
    -in SHA256SUMS -sigfile SHA256SUMS.ed25519.sig
openssl pkeyutl -verify -pubin -inkey coustom-mldsa65.pub.pem -rawin \
    -in SHA256SUMS -sigfile SHA256SUMS.mldsa65.sig
```

Quick QEMU test:

```bash
qemu-system-x86_64 -enable-kvm -m 2048 -smp 2 -cdrom CoustomOS-*.iso
```

## Keyboard Shortcuts

| Shortcut | Action |
| --- | --- |
| `Alt+Space` / `Super+Space` | Spotlight launcher |
| `Alt+Tab` / `Alt+Shift+Tab` | MRU window switcher |
| `Ctrl+Alt+Left` / `Right` | Switch workspace |
| `Ctrl+Alt+L` | Lock screen |
| `Print` | Screenshot → `~/Pictures/Screenshots/` |

*(All bindings use zero-polling X11 `XGrabKey` + `QSocketNotifier`.)*

## Native App Suite (11 binaries)

| App | Purpose |
| --- | --- |
| `coustom-shell` | Floating glass top bar, dynamic pill, dock, launcher, switcher, popups, notifications |
| `coustom-files` | File manager with Blood indexing, hidden toggle (`Ctrl+H`), XDG Trash, inline preview (`Space`), direct `.exe`/`.apk` launch |
| `coustom-music` | Offline Mystify-inspired player via private `AF_UNIX` `mpv` IPC (`--no-config --load-scripts=no --no-ytdl`), playlists, queue undo, synced `.lrc` lyrics, 6-band EQ |
| `coustom-viewer` | Lightweight native image viewer |
| `coustom-notes` | Markdown editor (Edit / Split / Preview, external links disabled), pinned notes, `.md`/`.html` export |
| `coustom-monitor` | Donut gauges, Bezier sparklines, sortable process table, state filters, `SIGTERM`/`SIGKILL` |
| `coustom-settings` | Display, Network, Sound, Theme/Wallpaper, and **Infinity Hub** |
| `coustom-installer` | 5-step glass live-to-disk installer wrapping `tools/installer/coustom-install.sh` (LUKS optional) |
| `coustom-calc` | Scientific calculator backed by `coustom-calc-eval` |
| `coustom-about` | System & build summary |
| `coustom-lock` | Glass lock screen with configurable clock styles |

## Blood Helpers (11 tools · 31/31 tests)

Built by `build/05_install_blood.sh` using pinned `BLOOD_VERSION=0.0.26` (SHA-256 verified, generic x86-64 output).

| Binary | Source | Purpose |
| --- | --- | --- |
| `coustom-info` | `blood/sysinfo` | OS / procfs snapshot (`--json`) |
| `coustom-apps` | `blood/apps` | Precedence-aware XDG `.desktop` scanner |
| `coustom-status` | `blood/status` | Volume, Wi-Fi scan/connect, battery, backlight brightness |
| `coustom-config` | `blood/config` | Validated atomic settings store (`~/.config/coustom-os/settings.json`) |
| `coustom-display` | `blood/display` | `xrandr` output/mode parser & setter |
| `coustom-calc-eval` | `blood/calc` | Recursive-descent evaluator (exact binary-scaling `%`, scientific notation, `cbrt`, `atan`/`asin`/`acos`, `exp`, `floor`/`ceil`/`round`, `n!`) |
| `coustom-monitor-data` | `blood/monitor` | `/proc` snapshot with `O(1)` tail rejection for top-`K` processes |
| `coustom-notes-index` | `blood/notes` | `O(n log n)` note indexer & atomic saver |
| `coustom-files-list` | `blood/files` | `O(n log n)` directory listing, filter & kind classifier |
| `coustom-music-index` | `blood/music` | Offline recursive audio scanner & synced `.lrc` parser |
| `coustom-oom` | `blood/oom` | On-demand `earlyoom` v1.8 memory-pressure evaluator & victim ranker |

## Build From Source

Host dependencies:
- **Arch / Garuda:** `debootstrap debian-archive-keyring squashfs-tools libisoburn mtools dosfstools grub`
- **Debian / Ubuntu:** `debootstrap debian-archive-keyring squashfs-tools xorriso mtools dosfstools grub-pc-bin grub-efi-amd64-bin`

```bash
cd build
sudo ./run_build.sh          # full pipeline (01 -> 02 -> 05 -> 06 -> 04 -> 03)
sudo ./run_build.sh --probe  # include boot-test probe
```

Individual stages:

```bash
sudo ./01_bootstrap_rootfs.sh  # Debian Trixie debootstrap (skips if rootfs exists)
sudo ./02_chroot_setup.sh      # Kernel, systemd, X11/Openbox, zram, MGLRU, earlyoom, Wine/Waydroid
sudo ./05_install_blood.sh     # Pinned Blood toolchain + 11 helpers (runs blood test)
sudo ./06_build_ui.sh          # 11 C++20/Qt6 binaries (-Os -flto=auto --gc-sections)
sudo ./04_optimize.sh          # Strip docs/man/locales, prebuild ld.so.cache, host-strip coustom-*
sudo ./03_build_iso.sh         # SquashFS (xz -b 1M -Xbcj x86) + hybrid BIOS/UEFI GRUB ISO
```

Useful toggles in `build/00_config.sh`: `FAST_BUILD=1` (`zstd` SquashFS for dev), `WITH_WINE=0`, `WITH_APK=0`, `WITH_BLOOD=0`, `UI_SHELL=python`.

### Local UI Development

```bash
cd ui
make -j$(nproc)
./build/coustom-shell
```

## Security & Privacy

- Live ISO uses placeholder `coustom:coustom`; disk installs via `coustom-installer` create your chosen user directly (passwords passed through `0600` temp files, never argv/logs).
- Non-live boots without a custom user trigger `tools/firstboot/coustom-firstboot.service` once on `tty1` to set hostname/user/password and lock the placeholder account.
- Clipboard history stays strictly in memory and clears on lock. `coustom-music` runs offline (`--no-ytdl --load-scripts=no`). `apt-daily*` timers are masked.
- Release signing keys stay outside the repository; only `.pub.pem` verification keys are published.
- X11/Openbox display architecture rationale: [ADR-001](docs/decisions/ADR-001-display-server-choice.md).

## Signing a Release

```bash
./tools/release/sign_iso.sh --keygen
sudo ./tools/release/sign_iso.sh --sign /var/lib/coustom-os-build/output/CoustomOS-0.2.0-amd64.iso "$HOME/.config/coustom-os/release-keys"
./tools/release/sign_iso.sh --verify /var/lib/coustom-os-build/output/CoustomOS-0.2.0-amd64.iso "$HOME/.config/coustom-os/release-keys"
```
