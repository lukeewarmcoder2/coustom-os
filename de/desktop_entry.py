"""
Freedesktop .desktop file parser.

Uses the native Blood helper ``coustom-apps --json`` when installed for
precedence-aware scanning and parsing, and falls back to an equivalent
pure-Python implementation when ``coustom-apps`` is unavailable (e.g.
``WITH_BLOOD=0`` builds or development hosts).
"""

import configparser
from dataclasses import dataclass, field
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
from typing import List, Optional

from config import APPLICATIONS_DIRS

_FIELD_CODE_RE = re.compile(r"%[fFuUdDnNickvm]")
_SKIP_CATEGORIES = frozenset({"Application", "GTK", "Qt", "GNOME", "KDE", "XFCE", "X-"})


def strip_field_codes(exec_cmd: str) -> str:
    """Remove XDG Exec field codes, unescape ``%%``, and collapse spaces."""
    parts: list[str] = []
    i = 0
    n = len(exec_cmd)
    while i < n:
        ch = exec_cmd[i]
        if ch == "%" and i + 1 < n:
            nxt = exec_cmd[i + 1]
            if nxt == "%":
                parts.append("%")
                i += 2
                continue
            if nxt in "fFuUdDnNickvm":
                i += 2
                continue
        parts.append(ch)
        i += 1
    return re.sub(r"[ \t]+", " ", "".join(parts)).strip()


def _primary_category(categories: List[str]) -> str:
    for cat in categories:
        if cat not in _SKIP_CATEGORIES and not cat.startswith("X-"):
            return cat
    return "Other"


def _xdg_app_dirs() -> List[Path]:
    """Return XDG application directories ordered highest-precedence first."""
    dirs: List[Path] = []
    seen: set[str] = set()

    def add(p: Path) -> None:
        key = str(p)
        if key and key not in seen:
            seen.add(key)
            dirs.append(p)

    data_home = os.environ.get("XDG_DATA_HOME", "").strip()
    if data_home:
        add(Path(data_home) / "applications")
    else:
        add(Path.home() / ".local" / "share" / "applications")

    raw_dirs = os.environ.get("XDG_DATA_DIRS", "").strip() or "/usr/local/share:/usr/share"
    for base in raw_dirs.split(":"):
        cleaned = base.strip()
        if cleaned:
            add(Path(cleaned) / "applications")

    # Preserve any extra static directories defined in config.APPLICATIONS_DIRS.
    for extra in reversed(APPLICATIONS_DIRS):
        add(extra)
    return dirs


@dataclass
class DesktopEntry:
    """Parsed representation of a .desktop file."""
    name: str
    exec_cmd: str
    icon: str = ""
    categories: List[str] = field(default_factory=list)
    comment: str = ""
    filepath: str = ""
    desktop_id: str = ""
    _launch_cmd: str = ""

    @property
    def primary_category(self) -> str:
        """Return the first useful category, or 'Other'."""
        return _primary_category(self.categories)

    def launch_command(self) -> str:
        """Return the exec string with field codes stripped (e.g. %f, %U)."""
        if self._launch_cmd:
            return self._launch_cmd
        return strip_field_codes(self.exec_cmd)


def _parse_desktop_state(path: Path) -> tuple[str, Optional[DesktopEntry]]:
    """Return ('show', entry), ('mask', None), or ('ignore', None)."""
    cp = configparser.ConfigParser(interpolation=None, strict=False)
    cp.optionxform = str  # preserve case of keys (Name vs Name[fr])
    try:
        with open(path, "r", encoding="utf-8") as f:
            cp.read_file(f)
    except (configparser.Error, OSError, UnicodeDecodeError):
        return "ignore", None

    if "Desktop Entry" not in cp:
        return "ignore", None

    section = cp["Desktop Entry"]

    if section.get("NoDisplay", "false").strip().lower() == "true":
        return "mask", None
    if section.get("Hidden", "false").strip().lower() == "true":
        return "mask", None
    if section.get("Type", "Application").strip() != "Application":
        return "ignore", None

    name = section.get("Name", "").strip()
    exec_cmd = section.get("Exec", "").strip()
    if not name or not exec_cmd:
        return "ignore", None

    categories_raw = section.get("Categories", "")
    categories = [c.strip() for c in categories_raw.split(";") if c.strip()]

    return "show", DesktopEntry(
        name=name,
        exec_cmd=exec_cmd,
        icon=section.get("Icon", "").strip(),
        categories=categories,
        comment=section.get("Comment", "").strip(),
        filepath=str(path),
        desktop_id=path.name,
        _launch_cmd=strip_field_codes(exec_cmd),
    )


def parse_desktop_file(path: Path) -> Optional[DesktopEntry]:
    """Parse a single .desktop file. Returns None if it should be hidden."""
    status, entry = _parse_desktop_state(path)
    return entry if status == "show" else None


def _scan_with_blood() -> Optional[List[DesktopEntry]]:
    exe = shutil.which("coustom-apps")
    if not exe:
        return None
    try:
        raw = subprocess.check_output(
            [exe, "--json"],
            text=True,
            stderr=subprocess.DEVNULL,
            timeout=2.0,
        )
        payload = json.loads(raw)
        if not isinstance(payload, list):
            return None
        entries: List[DesktopEntry] = []
        for item in payload:
            if not isinstance(item, dict):
                continue
            name = str(item.get("name") or "").strip()
            exec_cmd = str(item.get("exec_cmd") or "").strip()
            if not name or not exec_cmd:
                continue
            cats = item.get("categories")
            entries.append(
                DesktopEntry(
                    name=name,
                    exec_cmd=exec_cmd,
                    icon=str(item.get("icon") or ""),
                    categories=[str(c) for c in cats] if isinstance(cats, list) else [],
                    comment=str(item.get("comment") or ""),
                    filepath=str(item.get("filepath") or ""),
                    desktop_id=str(item.get("id") or ""),
                    _launch_cmd=str(item.get("launch_cmd") or ""),
                )
            )
        return entries
    except Exception:
        return None


def _collect_desktop_files(app_dir: Path) -> List[tuple[str, Path]]:
    found: List[tuple[str, Path]] = []

    def walk(cur: Path, prefix: str, depth: int) -> None:
        if depth > 4:
            return
        try:
            children = sorted(cur.iterdir(), key=lambda p: p.name)
        except OSError:
            return
        for child in children:
            if child.is_dir():
                walk(child, f"{prefix}{child.name}-", depth + 1)
            elif child.name.endswith(".desktop") and child.is_file():
                found.append((f"{prefix}{child.name}", child))

    if app_dir.is_dir():
        walk(app_dir, "", 0)
    return found


def scan_desktop_files() -> List[DesktopEntry]:
    """Scan standard XDG application dirs and return sorted entries."""
    blood_entries = _scan_with_blood()
    if blood_entries is not None:
        return blood_entries

    entries: List[DesktopEntry] = []
    seen_ids: set[str] = set()
    seen_names: set[str] = set()

    for app_dir in _xdg_app_dirs():
        for desktop_id, desktop_file in _collect_desktop_files(app_dir):
            if desktop_id in seen_ids:
                continue
            status, entry = _parse_desktop_state(desktop_file)
            if status == "mask":
                seen_ids.add(desktop_id)
                continue
            if status == "show" and entry is not None:
                entry.desktop_id = desktop_id
                seen_ids.add(desktop_id)
                key = entry.name.casefold()
                if key not in seen_names:
                    entries.append(entry)
                    seen_names.add(key)

    entries.sort(key=lambda e: (e.name.lower(), e.desktop_id))
    return entries
