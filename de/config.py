"""
Coustom OS Desktop Environment — Centralized Configuration.

Holds all theme colours, font settings, paths, icon sizes, and layout
constants.  User overrides are read/written to
~/.config/coustom-os/settings.json.
"""

import json
import os
from pathlib import Path

# ---------------------------------------------------------------------------
# Paths
# ---------------------------------------------------------------------------
XDG_CONFIG_HOME = Path(os.environ.get("XDG_CONFIG_HOME", Path.home() / ".config"))
CONFIG_DIR = XDG_CONFIG_HOME / "coustom-os"
SETTINGS_FILE = CONFIG_DIR / "settings.json"

DE_ROOT = Path(__file__).resolve().parent  # /opt/coustom-os/de  at runtime

APPLICATIONS_DIRS = [
    Path("/usr/share/applications"),
    Path("/usr/local/share/applications"),
    Path.home() / ".local" / "share" / "applications",
]

# ---------------------------------------------------------------------------
# Appearance defaults (Windows 10-ish: dark taskbar, blue accent)
# ---------------------------------------------------------------------------
DEFAULTS = {
    # Taskbar
    "taskbar_height": 40,
    "taskbar_bg": "#1e1e2e",          # Dark charcoal
    "taskbar_fg": "#cdd6f4",          # Light text
    "taskbar_accent": "#89b4fa",      # Blue accent
    "taskbar_hover": "#313244",       # Hover highlight
    "taskbar_active": "#45475a",      # Active window button

    # Start menu
    "startmenu_bg": "#1e1e2e",
    "startmenu_fg": "#cdd6f4",
    "startmenu_hover": "#313244",
    "startmenu_accent": "#89b4fa",
    "startmenu_width": 420,
    "startmenu_height": 560,

    # General UI
    "font_family": "Sans",
    "font_size": 11,
    "icon_size": 24,
    "border_radius": 4,

    # Desktop
    "wallpaper": "",                  # Empty = solid colour
    "wallpaper_mode": "fill",         # fill, fit, stretch, center, tile
    "desktop_bg": "#181825",          # Deep dark blue-black

    # File manager
    "filemanager_icon_size": 48,
}


class Settings:
    """Read/write user settings, falling back to DEFAULTS."""

    def __init__(self):
        self._data: dict = {}
        self.load()

    # -- persistence --------------------------------------------------------

    def load(self):
        """Load settings from disk, merging with defaults."""
        self._data = dict(DEFAULTS)
        if SETTINGS_FILE.is_file():
            try:
                with open(SETTINGS_FILE, "r") as f:
                    user = json.load(f)
                self._data.update(user)
            except (json.JSONDecodeError, OSError):
                pass  # Corrupt file — fall back to defaults silently.

    def save(self):
        """Persist only the values that differ from defaults."""
        CONFIG_DIR.mkdir(parents=True, exist_ok=True)
        delta = {k: v for k, v in self._data.items() if DEFAULTS.get(k) != v}
        with open(SETTINGS_FILE, "w") as f:
            json.dump(delta, f, indent=2)

    # -- access -------------------------------------------------------------

    def get(self, key: str):
        return self._data.get(key, DEFAULTS.get(key))

    def set(self, key: str, value):
        self._data[key] = value

    def __getitem__(self, key: str):
        return self.get(key)

    def __setitem__(self, key: str, value):
        self.set(key, value)


# Module-level singleton so every component shares the same instance.
settings = Settings()
