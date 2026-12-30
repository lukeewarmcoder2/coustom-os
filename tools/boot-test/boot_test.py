#!/usr/bin/env python3
"""Boot a Coustom OS ISO in QEMU (BIOS and UEFI) and check the guest report."""

from __future__ import annotations

import argparse
import asyncio
import json
import os
import shutil
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path

START = "@@PROBE_START"
END = "@@PROBE_END"
QEMU = "qemu-system-x86_64"

# (code, vars) pairs: Arch/Garuda first, then Debian/Ubuntu.
OVMF_PAIRS: tuple[tuple[str, str], ...] = (
    ("/usr/share/edk2/x64/OVMF_CODE.4m.fd", "/usr/share/edk2/x64/OVMF_VARS.4m.fd"),
    ("/usr/share/OVMF/OVMF_CODE_4M.fd", "/usr/share/OVMF/OVMF_VARS_4M.fd"),
    ("/usr/share/OVMF/OVMF_CODE.fd", "/usr/share/OVMF/OVMF_VARS.fd"),
)


@dataclass(frozen=True)
class Config:
    iso: Path
    out: Path
    ram_mib: int
    cpus: int
    max_used_mib: int
    timeout: int


def parse_report(lines: list[str]) -> dict[str, str]:
    """Extract key=value fields that precede the first '---' section."""
    fields: dict[str, str] = {}
    for line in lines:
        if line.startswith("---"):
            break
        key, sep, value = line.partition("=")
        if sep:
            fields[key] = value
    return fields


def evaluate(fields: dict[str, str], max_used_mib: int) -> list[str]:
    """Return failure reasons; an empty list means the boot passed."""
    problems: list[str] = []
    if fields.get("de_running") != "yes":
        problems.append("desktop process is not running")
    used = fields.get("mem_used_mib", "")
    if not used.isdigit():
        problems.append("no memory figure in report")
    elif int(used) > max_used_mib:
        problems.append(f"idle RAM {used} MiB exceeds {max_used_mib} MiB")
    if fields.get("failed_units") != "0":
        problems.append(f"failed systemd units: {fields.get('failed_units', '?')}")
    return problems


def firmware_args(mode: str, workdir: Path) -> list[str]:
    if mode == "bios":
        return []
    for code, variables in OVMF_PAIRS:
        if Path(code).is_file() and Path(variables).is_file():
            writable = workdir / "OVMF_VARS.fd"
            shutil.copyfile(variables, writable)
            return [
                "-drive", f"if=pflash,format=raw,readonly=on,file={code}",
                "-drive", f"if=pflash,format=raw,file={writable}",
            ]
    raise RuntimeError("OVMF not found (install edk2-ovmf or ovmf)")


def qemu_command(cfg: Config, mode: str, workdir: Path) -> list[str]:
    kvm = os.access("/dev/kvm", os.R_OK | os.W_OK)
    return [
        QEMU,
        "-accel", "kvm" if kvm else "tcg",
        "-cpu", "host" if kvm else "qemu64",
        "-m", str(cfg.ram_mib),
        "-smp", str(cfg.cpus),
        "-cdrom", str(cfg.iso),
        "-boot", "d",
        "-vga", "std",
        "-display", "none",
        "-nic", "user,model=virtio-net-pci",
        "-serial", "stdio",
        "-monitor", "none",
        "-qmp", f"unix:{workdir / 'qmp.sock'},server=on,wait=off",
        "-no-reboot",
        *firmware_args(mode, workdir),
    ]


async def screenshot(sock: Path, target: Path) -> None:
    """Capture the guest screen over QMP (PNG needs QEMU >= 7.1)."""
    reader, writer = await asyncio.open_unix_connection(str(sock))
    try:
        await reader.readline()  # greeting
        commands: tuple[dict[str, object], ...] = (
            {"execute": "qmp_capabilities"},
            {
                "execute": "screendump",
                "arguments": {"filename": str(target), "format": "png"},
            },
        )
        for command in commands:
            writer.write(json.dumps(command).encode() + b"\n")
            await writer.drain()
            while line := await reader.readline():
                reply = json.loads(line)
                if "error" in reply:
                    raise RuntimeError(reply["error"].get("desc", "QMP error"))
                if "return" in reply:
                    break
    finally:
        writer.close()


async def read_report(stream: asyncio.StreamReader, log: Path) -> list[str]:
    """Tee serial output to a log and return the lines between the markers."""
    report: list[str] = []
    inside = False
    pending = b""
    with log.open("wb") as handle:
        # Read chunks: firmware output can exceed readline()'s buffer limit.
        while chunk := await stream.read(4096):
            handle.write(chunk)
            handle.flush()
            *complete, pending = (pending + chunk).split(b"\n")
            for raw in complete:
                line = raw.decode(errors="replace").rstrip("\r")
                if END in line and inside:
                    return report
                if START in line:
                    inside, report = True, []
                elif inside:
                    report.append(line)
    raise RuntimeError("serial closed before the report completed")


async def run_mode(cfg: Config, mode: str) -> bool:
    with tempfile.TemporaryDirectory(prefix="coustom-qemu-") as tmp:
        workdir = Path(tmp)
        proc = await asyncio.create_subprocess_exec(
            *qemu_command(cfg, mode, workdir),
            stdin=asyncio.subprocess.DEVNULL,
            stdout=asyncio.subprocess.PIPE,
        )
        assert proc.stdout is not None
        problems: list[str]
        try:
            report = await asyncio.wait_for(
                read_report(proc.stdout, cfg.out / f"{mode}-serial.log"),
                cfg.timeout,
            )
            (cfg.out / f"{mode}-report.txt").write_text("\n".join(report) + "\n")
            problems = evaluate(parse_report(report), cfg.max_used_mib)
        except asyncio.TimeoutError:
            problems = [f"no report within {cfg.timeout}s (see screenshot)"]
        except RuntimeError as exc:
            problems = [str(exc)]
        finally:
            if proc.returncode is None:
                try:
                    await asyncio.wait_for(
                        screenshot(workdir / "qmp.sock", cfg.out / f"{mode}.png"), 10
                    )
                except (OSError, ValueError, RuntimeError, asyncio.TimeoutError) as exc:
                    print(f"[{mode}] screenshot failed: {exc}", file=sys.stderr)
                if proc.returncode is None:
                    proc.kill()
            await proc.wait()

    print(f"[{mode}] {'PASS' if not problems else 'FAIL'}")
    for problem in problems:
        print(f"[{mode}]   - {problem}")
    return not problems


def positive(text: str) -> int:
    value = int(text)
    if value <= 0:
        raise argparse.ArgumentTypeError("must be a positive integer")
    return value


async def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("iso", type=Path)
    parser.add_argument("--mode", choices=("bios", "uefi", "both"), default="both")
    parser.add_argument("--out", type=Path, default=Path("boot-results"))
    parser.add_argument("--ram", type=positive, default=1024, help="guest MiB")
    parser.add_argument("--cpus", type=positive, default=2)
    parser.add_argument("--max-used", type=positive, default=500, help="idle MiB")
    parser.add_argument("--timeout", type=positive, default=420, help="seconds")
    args = parser.parse_args()

    if not args.iso.is_file():
        parser.error(f"ISO not found: {args.iso}")
    if "," in str(args.iso):
        parser.error("ISO path must not contain commas (QEMU option syntax)")
    if shutil.which(QEMU) is None:
        parser.error(f"{QEMU} is not installed")

    args.out.mkdir(parents=True, exist_ok=True)
    cfg = Config(
        iso=args.iso.resolve(),
        out=args.out.resolve(),
        ram_mib=args.ram,
        cpus=args.cpus,
        max_used_mib=args.max_used,
        timeout=args.timeout,
    )
    modes = ("bios", "uefi") if args.mode == "both" else (args.mode,)
    try:
        results = [await run_mode(cfg, mode) for mode in modes]
    except (OSError, RuntimeError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(asyncio.run(main()))
