<div align="center">

<img src="docs/assets/banner.svg" alt="Coustom OS — Midnight Glass Desktop" width="100%" />

<br />

<p>
  <a href="https://github.com/lukeewarmcoder2/coustom-os/releases/latest"><img src="https://img.shields.io/github/v/release/lukeewarmcoder2/coustom-os?style=for-the-badge&color=7dcfff&labelColor=121726&label=Release" alt="Latest Release" /></a>
  <a href="https://www.debian.org/releases/trixie/"><img src="https://img.shields.io/badge/Debian%2013-Trixie-c0a3f9?style=for-the-badge&labelColor=121726" alt="Debian Trixie" /></a>
  <a href="#native-app-suite"><img src="https://img.shields.io/badge/C%2B%2B20%20%2F%20Qt6-11%20Apps-73daca?style=for-the-badge&labelColor=121726" alt="Native Qt6 Apps" /></a>
  <a href="#blood-helpers"><img src="https://img.shields.io/badge/Blood%200.0.26-11%20Tools-f7768e?style=for-the-badge&labelColor=121726" alt="Blood Helpers" /></a>
</p>

<p>
  <b>Zero Electron</b> · <b>Zero Telemetry</b> · <b>Offline-First</b> · <b>Hybrid Post-Quantum Defaults</b>
</p>

<p>
  <a href="#features">Features</a> ·
  <a href="#benchmarks">Benchmarks</a> ·
  <a href="#architecture">Architecture</a> ·
  <a href="#download--verify">Download</a> ·
  <a href="#build-from-source">Build</a> ·
  <a href="#security--privacy">Security</a>
</p>

</div>

---

## Why Coustom OS?

Most Linux desktops trade simplicity for megabytes of background daemons, browser runtimes, and telemetry. **Coustom OS** takes the opposite path: a **native C++20/Qt6 glass shell** layered over **X11 + Openbox**, paired with **11 pure-Blood systems helpers**, tuned to boot fast and stay lean on modest hardware.

<div align="center">
  <img src="docs/assets/palette.svg" alt="Midnight Glass WCAG 2.1 Verified Color Palette" width="94%" />
  <br />
  <sub>Midnight Glass elevation ladder &amp; accent tokens — Beer-Lambert transmittance + Schlick Fresnel highlights (WCAG 2.1 AA verified).</sub>
</div>

---

## Features

<table>
<tr>
<td width="50%" valign="top">

### Midnight Glass Shell
- **Floating glass top bar** with persistent EWMH workspaces (`1..N`) and live `/proc` CPU/RAM island (zero subprocesses)
- **Dynamic central pill** expanding for `coustom-music` waveform, Focus Timer (`5m` / `15m` / `25m`), and notifications
- **MRU `Alt+Tab` switcher**, floating dock, Spotlight launcher, and integrated D-Bus notification daemon
- **In-memory clipboard history** (auto-wiped on screen lock)
- **Adaptive `picom`** — `dual_kawase` blur on GPUs, automatic `xrender` fallback on VMs

</td>
<td width="50%" valign="top">

### Infinity Hub & Privacy
- **Material-You accent extraction** directly from your wallpaper
- **Pitch-black AMOLED mode** for OLED panels and power savings
- **Local Privacy Chips** (`● MIC`, `● CAM`) read straight from `/proc`
- **Power Profiles** (`Saver` / `Balanced` / `Perf`) in Control Center
- **Lock-screen clock styles** (`minimal` / `stacked` / `side`)
- **Zero telemetry** — `apt-daily*` timers masked, `coustom-music` fully offline

</td>
</tr>
<tr>
<td width="50%" valign="top">

### Seamless `.exe` & `.apk`
- Pre-installed 64-bit **`wine64`** and **`waydroid` + nested `weston`** wired via `binfmt_misc`
- Launch Windows and Android packages directly from `coustom-files` or terminal
- `waydroid` & `lxc` daemons stay **disabled at boot** — zero idle overhead until you open an `.apk`

</td>
<td width="50%" valign="top">

### Low-Resource Engine
- **Multi-stream `zram`**: fast `lz4` hot writes + `zstd` cold recompression (`986.8 MiB` live on a 2 GiB VM)
- **MGLRU** (`0x0007`) + tuned VM watermarks to avoid thrashing
- **`earlyoom`** resident guard protecting the desktop core
- **`libmimalloc3`** (`MIMALLOC_PURGE_DELAY=0`) scoped solely to `coustom-shell`
- Volatile `journald` (`16M` cap) + `zstd` initramfs + `xz -Xbcj x86` SquashFS

</td>
</tr>
</table>

---

## Benchmarks

<div align="center">
  <img src="docs/assets/benchmarks.svg" alt="Coustom OS v0.2.0 Measured Benchmarks" width="96%" />
</div>

| Metric | Value |
| --- | --- |
| Build-time idle RAM estimate | **`~239 MB` / `500 MB`** (`~261 MB` headroom) |
| Live zram swap (2 GiB VM) | **`986.8 MiB`**, priority `100` |
| `v0.2.0` ISO size *(incl. Wine + Waydroid)* | **`1016 MiB`** (`926 MiB` SquashFS) |
| Blood test suite | **`11 / 11` tools · `31 / 31` tests passed** |
| Native UI compiler output | **`0` warnings** (`-Os -flto=auto --gc-sections`) |

---

## Architecture

```mermaid
flowchart LR
    K["Debian 13 Kernel (6.12)<br/>MGLRU · zram (lz4+zstd) · earlyoom"] --> X["X11 + Openbox<br/>picom (GLX / xrender)"]
    X --> S["coustom-shell<br/>C++20 / Qt6 · libmimalloc3"]
    X --> A["11 Native Qt6 Apps<br/>Files · Music · Notes · Monitor · ..."]
    S --> B["11 Blood 0.0.26 Helpers<br/>status · oom · calc · files · music · ..."]
    A --> B
    A -. "on demand" .-> C["64-bit Wine / Waydroid + Weston<br/>(.exe & .apk via binfmt_misc)"]
```

---

## Download & Verify

Download `v0.2.0` from **[GitHub Releases](https://github.com/lukeewarmcoder2/coustom-os/releases/latest)** — every ISO is dual-signed with **Ed25519** and NIST post-quantum **ML-DSA-65**:

```bash
sha256sum -c SHA256SUMS
openssl pkeyutl -verify -pubin -inkey coustom-ed25519.pub.pem -rawin \
    -in SHA256SUMS -sigfile SHA256SUMS.ed25519.sig
openssl pkeyutl -verify -pubin -inkey coustom-mldsa65.pub.pem -rawin \
    -in SHA256SUMS -sigfile SHA256SUMS.mldsa65.sig
```

Test immediately in QEMU:

```bash
qemu-system-x86_64 -enable-kvm -m 2048 -smp 2 -cdrom CoustomOS-*.iso
```

---

## Keyboard Shortcuts

| Shortcut | Action | Shortcut | Action |
| :--- | :--- | :--- | :--- |
| `Alt+Space` / `Super+Space` | Spotlight launcher | `Ctrl+Alt+←` / `→` | Switch workspace |
| `Alt+Tab` / `Alt+Shift+Tab` | MRU window switcher | `Ctrl+Alt+L` | Lock screen |
| `Print` | Screenshot → `~/Pictures/Screenshots/` | `Ctrl+H` / `Space` *(Files)* | Hidden files / preview |

<sub>Zero-polling X11 bindings via <code>XGrabKey</code> + <code>QSocketNotifier</code>.</sub>

---

## Native App Suite

| Binary | Role |
| :--- | :--- |
| **`coustom-shell`** | Floating glass top bar, dynamic pill, dock, launcher, switcher, popups, notifications |
| **`coustom-files`** | File manager with Blood indexing, XDG Trash, preview pane, direct `.exe`/`.apk` launch |
| **`coustom-music`** | Offline Mystify-inspired player via private `mpv` IPC, playlists, queue undo, `.lrc` lyrics, 6-band EQ |
| **`coustom-viewer`** | Fast native image viewer |
| **`coustom-notes`** | Markdown editor (Edit / Split / Preview, external links disabled), pins, `.md`/`.html` export |
| **`coustom-monitor`** | Donut gauges, Bezier sparklines, sortable table, state filters, `SIGTERM`/`SIGKILL` |
| **`coustom-settings`** | Display, Network, Sound, Theme/Wallpaper, and **Infinity Hub** |
| **`coustom-installer`** | 5-step glass live-to-disk installer with optional LUKS encryption |
| **`coustom-calc`** | Scientific calculator backed by `coustom-calc-eval` |
| **`coustom-about`** | System & build summary |
| **`coustom-lock`** | Glass lock screen with configurable clock styles |

---

## Blood Helpers

<details>
<summary><b>View all 11 pure-Blood 0.0.26 CLI tools (31/31 tests passing)</b></summary>
<br />

Built by `build/05_install_blood.sh` with pinned `BLOOD_VERSION=0.0.26` (SHA-256 verified, generic x86-64 binaries).

| Binary | Source | Purpose |
| :--- | :--- | :--- |
| `coustom-info` | `blood/sysinfo` | OS / procfs snapshot (`--json`) |
| `coustom-apps` | `blood/apps` | Precedence-aware XDG `.desktop` scanner |
| `coustom-status` | `blood/status` | Volume, Wi-Fi scan/connect, battery, backlight brightness |
| `coustom-config` | `blood/config` | Validated atomic settings store (`settings.json`) |
| `coustom-display` | `blood/display` | `xrandr` output/mode parser & setter |
| `coustom-calc-eval` | `blood/calc` | Recursive-descent evaluator (exact binary-scaling `%`, scientific notation, `cbrt`, `atan`/`asin`/`acos`, `exp`, `floor`/`ceil`/`round`, `n!`) |
| `coustom-monitor-data` | `blood/monitor` | `/proc` telemetry with `O(1)` tail rejection for top-`K` processes |
| `coustom-notes-index` | `blood/notes` | `O(n log n)` note indexer & atomic saver |
| `coustom-files-list` | `blood/files` | `O(n log n)` directory listing, filter & kind classifier |
| `coustom-music-index` | `blood/music` | Offline recursive audio scanner & synced `.lrc` parser |
| `coustom-oom` | `blood/oom` | On-demand `earlyoom` v1.8 memory-pressure evaluator & victim ranker |

</details>

---

## Build From Source

<details>
<summary><b>Host prerequisites, pipeline stages & local UI dev</b></summary>
<br />

**Host packages**
- **Arch / Garuda:** `debootstrap debian-archive-keyring squashfs-tools libisoburn mtools dosfstools grub`
- **Debian / Ubuntu:** `debootstrap debian-archive-keyring squashfs-tools xorriso mtools dosfstools grub-pc-bin grub-efi-amd64-bin`

**Full pipeline**

```bash
cd build
sudo ./run_build.sh          # 01 -> 02 -> 05 -> 06 -> 04 -> 03
sudo ./run_build.sh --probe  # include automated boot-test probe
```

**Individual stages**

| Stage | Script | Action |
| :---: | :--- | :--- |
| `01` | `01_bootstrap_rootfs.sh` | Debian Trixie `debootstrap` *(skips if rootfs exists)* |
| `02` | `02_chroot_setup.sh` | Kernel, systemd, X11/Openbox, zram, MGLRU, `earlyoom`, Wine/Waydroid |
| `05` | `05_install_blood.sh` | Pinned Blood toolchain + 11 helpers *(runs `blood test`)* |
| `06` | `06_build_ui.sh` | 11 C++20/Qt6 binaries (`-Os -flto=auto --gc-sections`) |
| `04` | `04_optimize.sh` | Strip docs/man/locales, prebuild `ld.so.cache`, host-strip `coustom-*` |
| `03` | `03_build_iso.sh` | SquashFS (`xz -b 1M -Xbcj x86`) + hybrid BIOS/UEFI GRUB ISO |

**Build toggles** (`build/00_config.sh`): `FAST_BUILD=1` (`zstd` SquashFS), `WITH_WINE=0`, `WITH_APK=0`, `WITH_BLOOD=0`, `UI_SHELL=python`.

**Local UI build**

```bash
cd ui
make -j$(nproc)
./build/coustom-shell
```

</details>

---

## Security & Privacy

- **Hybrid post-quantum defaults:** OpenSSL `3.5+` TLS 1.3 (`X25519MLKEM768`) and OpenSSH `10+` (`mlkem768x25519-sha256`).
- **Safe credentials:** Disk installs pass passwords through `0600` temp files (never argv/logs). Non-live boots without a custom user trigger `coustom-firstboot.service` once on `tty1` to lock the placeholder `coustom:coustom` account.
- **No phone-home:** Offline music playback (`--no-ytdl --load-scripts=no`), external links disabled in Notes preview, `apt-daily*` masked, clipboard cleared on lock.
- **Signing keys:** Private keys stay strictly outside the repo; only `.pub.pem` verification keys are published.
- **Architecture decision:** [ADR-001 — Display Server Choice](docs/decisions/ADR-001-display-server-choice.md).

<div align="center">
  <br />
  <sub>Crafted for low-RAM hardware and zero clutter · <b>Coustom OS v0.2.0</b></sub>
</div>
