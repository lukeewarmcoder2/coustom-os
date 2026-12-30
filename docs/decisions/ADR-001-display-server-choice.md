# ADR-001: Display Server — X11 (Xorg + Openbox), not Wayland

**Status:** Accepted (Phase 1–3). Revisit in Phase 5+ once legacy hardware
baseline is raised — see "Revisit trigger" below.

## Context

Two paths were on the table:

- **X11**: Xorg + a minimal invisible WM (Openbox), Python DE talks to the
  server via `python-xlib`/`ewmh`. This is what `coustom-os-knowledge.txt` §2
  already specifies.
- **Wayland**: a wlroots-based compositor, DE built as compositor extensions
  or layer-shell clients.

This has to be decided before Phase 2 (taskbar/start-menu) because the two
paths imply different DE architectures, not just a config flag.

## Decision

Lock **X11 + Openbox** for the DE-facing display backend through Phase 3.

## Why

**1. The taskbar design only exists cleanly on X11.**
§3 of the knowledge doc specifies the taskbar as an independent Python
process that tracks/minimizes/maximizes *arbitrary* application windows via
EWMH. EWMH/ICCCM is a mature, universal cross-app protocol — any process can
implement it with `python-xlib` against any EWMH-compliant WM. Wayland has no
equivalent universal protocol: a client generally cannot manipulate another
client's window without the compositor explicitly granting it via extension
protocols (e.g. `wlr-foreign-toplevel-management`), and only wlroots-based
compositors implement those. Reproducing the current taskbar spec on Wayland
means writing the taskbar *as part of* a custom compositor, not as an
independent app — a fundamentally different, much larger project.

**2. Legacy hardware compatibility.**
Wayland requires a working KMS/DRM driver — no DRM driver means no Wayland
session at all, full stop. X11 has decades of fallback drivers (`vesa`,
`fbdev`, `modesetting`) that get *something* on screen even on hardware with
no modern driver. Given the "run on legacy BIOS-era machines" requirement,
this is the deciding factor on its own.

**3. Tooling maturity matches the stated language split.**
The doc splits DE work to Python and low-level work to C/C++. `python-xlib`
is stable and well-documented. There is no comparable mature Python binding
for wlroots — a Wayland compositor would have to be written in C/C++,
pulling window management out of Python and contradicting the intended
split.

**4. Footprint is a wash, so it doesn't move the decision.**
Wayland's single-process compositor model is architecturally lighter than
X server + WM, but Openbox with no compositing (no drop shadows, no
transparency effects) is already minimal — this project isn't paying for
compositing effects on either path, so Wayland's usual RAM argument doesn't
apply here.

## Consequences

- `build/02_chroot_setup.sh` already installs `xserver-xorg xinit openbox`
  — no change needed, this ADR formalizes what was implicitly built.
- Phase 2 taskbar/start-menu are implemented as independent `python-xlib`/
  `ewmh` processes, per the original spec, with no compositor rewrite.
- Multi-monitor and HiDPI get X11's (weaker, RandR-based) handling rather
  than Wayland's per-output scaling — acceptable given the target hardware
  skews low-spec/legacy rather than HiDPI.
- If compositing effects are ever wanted, add `picom` as an optional,
  independently toggleable layer — never make it required.

## Alternatives considered and rejected

- **Wayland now, full compositor rewrite of the DE.** Rejected: too large a
  scope increase for Phase 1–3, incompatible with the Python-first DE goal,
  and weaker legacy-driver coverage works against the universal-compatibility
  requirement.
- **Support both via a runtime-detected backend.** Rejected for now: doubles
  the DE's window-management code path (EWMH client vs. layer-shell/
  foreign-toplevel client) for no near-term benefit; revisit once X11-only
  is proven on real hardware.

## Revisit trigger

Reconsider Wayland once: (a) the minimum supported hardware baseline is
raised past "must run on driver-less legacy machines," and (b) the taskbar/
start-menu are stable enough on X11 that a parallel Wayland implementation
is worth the duplicated window-management code.
