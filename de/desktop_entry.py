"""
Freedesktop .desktop file parser.

Reads Name, Exec, Icon, Categories, NoDisplay, Hidden from standard
.desktop entries and returns structured DesktopEntry objects.
"""

import configparser
import os
from dataclasses import dataclass, field
from pathlib import Path
from typing import List, Optional

from config import APPLICATIONS_DIRS


@dataclass
class DesktopEntry:
    """Parsed representation of a .desktop file."""
    name: str
    exec_cmd: str
    icon: str = ""
    categories: List[str] = field(default_factory=list)
    comment: str = ""
    filepath: str = ""

    @property
    def primary_category(self) -> str:
        """Return the first useful category, or 'Other'."""
        skip = {"Application", "GTK", "Qt", "GNOME", "KDE", "XFCE", "X-"}
        for cat in self.categories:
            if cat not in skip and not cat.startswith("X-"):
                return cat
        return "Other"

    def launch_command(self) -> str:
        """Return the exec string with field codes stripped (e.g. %f, %U)."""
        import re
        return re.sub(r"%[fFuUdDnNickvm]", "", self.exec_cmd).strip()


def parse_desktop_file(path: Path) -> Optional[DesktopEntry]:
    """Parse a single .desktop file. Returns None if it should be hidden."""
    cp = configparser.ConfigParser(interpolation=None, strict=False)
    try:
        cp.read(str(path), encoding="utf-8")
    except (configparser.Error, OSError, UnicodeDecodeError):
        return None

    if "Desktop Entry" not in cp:
        return None

    section = cp["Desktop Entry"]

    # Skip entries marked as hidden or not for display.
    if section.get("NoDisplay", "false").lower() == "true":
        return None
    if section.get("Hidden", "false").lower() == "true":
        return None
    if section.get("Type", "Application") != "Application":
        return None

    name = section.get("Name", "").strip()
    exec_cmd = section.get("Exec", "").strip()
    if not name or not exec_cmd:
        return None

    categories_raw = section.get("Categories", "")
    categories = [c.strip() for c in categories_raw.split(";") if c.strip()]

    return DesktopEntry(
        name=name,
        exec_cmd=exec_cmd,
        icon=section.get("Icon", ""),
        categories=categories,
        comment=section.get("Comment", ""),
        filepath=str(path),
    )


def scan_desktop_files() -> List[DesktopEntry]:
    """Scan all standard application dirs and return sorted entries."""
    entries: List[DesktopEntry] = []
    seen_names: set = set()

    for app_dir in APPLICATIONS_DIRS:
        if not app_dir.is_dir():
            continue
        for desktop_file in sorted(app_dir.glob("*.desktop")):
            entry = parse_desktop_file(desktop_file)
            if entry:
                key = entry.name.casefold()
                if key not in seen_names:
                    entries.append(entry)
                    seen_names.add(key)

    entries.sort(key=lambda e: e.name.lower())
    return entries
