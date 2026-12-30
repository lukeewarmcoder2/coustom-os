"""
Coustom OS — Settings Panel.

Tabbed settings window with:
  • Appearance — wallpaper picker, accent colour
  • Display    — resolution picker via xrandr
  • Network    — nmcli connection list
  • About      — OS name, version, kernel
"""

import argparse
import json
import os
import shutil
import subprocess
import sys

from PyQt6.QtCore import Qt
from PyQt6.QtGui import QFont, QColor, QPixmap
from PyQt6.QtWidgets import (
    QMainWindow, QWidget, QVBoxLayout, QHBoxLayout, QTabWidget,
    QPushButton, QLabel, QComboBox, QListWidget, QListWidgetItem,
    QFileDialog, QColorDialog, QMessageBox, QGroupBox, QFormLayout,
    QSizePolicy, QApplication,
)

from config import settings, SETTINGS_FILE
from icons import make_status_dot_icon


# ===========================================================================
# Appearance tab
# ===========================================================================
class AppearanceTab(QWidget):
    def __init__(self, parent=None):
        super().__init__(parent)
        layout = QVBoxLayout(self)
        layout.setSpacing(16)

        # -- Wallpaper group ------------------------------------------------
        wp_group = QGroupBox("Wallpaper")
        wp_layout = QVBoxLayout(wp_group)

        self.wp_preview = QLabel("No wallpaper selected")
        self.wp_preview.setFixedHeight(150)
        self.wp_preview.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.wp_preview.setStyleSheet(f"""
            background: {settings['desktop_bg']};
            border: 1px solid {settings['taskbar_hover']};
            border-radius: {settings['border_radius']}px;
            color: {settings['taskbar_fg']};
        """)
        wp_layout.addWidget(self.wp_preview)

        btn_row = QHBoxLayout()
        self.btn_choose_wp = QPushButton("Choose Image…")
        self.btn_choose_wp.clicked.connect(self._choose_wallpaper)
        btn_row.addWidget(self.btn_choose_wp)

        self.btn_clear_wp = QPushButton("Clear Wallpaper")
        self.btn_clear_wp.clicked.connect(self._clear_wallpaper)
        btn_row.addWidget(self.btn_clear_wp)
        btn_row.addStretch()
        wp_layout.addLayout(btn_row)

        layout.addWidget(wp_group)

        # -- Accent colour --------------------------------------------------
        accent_group = QGroupBox("Accent Colour")
        accent_layout = QHBoxLayout(accent_group)

        self.accent_preview = QLabel()
        self.accent_preview.setFixedSize(40, 40)
        self._set_accent_preview(settings["taskbar_accent"])
        accent_layout.addWidget(self.accent_preview)

        self.btn_accent = QPushButton("Change Accent")
        self.btn_accent.clicked.connect(self._choose_accent)
        accent_layout.addWidget(self.btn_accent)
        accent_layout.addStretch()

        layout.addWidget(accent_group)
        layout.addStretch()

        self._refresh_wallpaper_preview()

    def _choose_wallpaper(self):
        path, _ = QFileDialog.getOpenFileName(
            self, "Choose Wallpaper", os.path.expanduser("~"),
            "Images (*.png *.jpg *.jpeg *.bmp *.svg)"
        )
        if path:
            settings["wallpaper"] = path
            settings.save()
            self._refresh_wallpaper_preview()

    def _clear_wallpaper(self):
        settings["wallpaper"] = ""
        settings.save()
        self._refresh_wallpaper_preview()

    def _refresh_wallpaper_preview(self):
        wp = settings["wallpaper"]
        if wp and os.path.isfile(wp):
            pix = QPixmap(wp).scaled(
                self.wp_preview.width(), self.wp_preview.height(),
                Qt.AspectRatioMode.KeepAspectRatio,
                Qt.TransformationMode.SmoothTransformation,
            )
            self.wp_preview.setPixmap(pix)
        else:
            self.wp_preview.setText("No wallpaper — using solid colour")

    def _choose_accent(self):
        colour = QColorDialog.getColor(QColor(settings["taskbar_accent"]), self, "Accent Colour")
        if colour.isValid():
            hex_colour = colour.name()
            settings["taskbar_accent"] = hex_colour
            settings["startmenu_accent"] = hex_colour
            settings.save()
            self._set_accent_preview(hex_colour)

    def _set_accent_preview(self, colour: str):
        self.accent_preview.setStyleSheet(
            f"background: {colour}; border-radius: {settings['border_radius']}px;"
        )


# ===========================================================================
# Display tab
# ===========================================================================
class DisplayTab(QWidget):
    def __init__(self, parent=None):
        super().__init__(parent)
        layout = QVBoxLayout(self)
        layout.setSpacing(16)

        group = QGroupBox("Screen Resolution")
        form = QFormLayout(group)

        self.res_combo = QComboBox()
        self._populate_resolutions()
        form.addRow("Resolution:", self.res_combo)

        self.btn_apply = QPushButton("Apply")
        self.btn_apply.clicked.connect(self._apply_resolution)
        form.addRow("", self.btn_apply)

        layout.addWidget(group)
        layout.addStretch()

    def _populate_resolutions(self):
        """Read available resolutions via Blood ``coustom-display`` (fallback: xrandr)."""
        self.res_combo.clear()
        exe = shutil.which("coustom-display")
        if exe:
            try:
                raw = subprocess.check_output([exe, "--json"], text=True, stderr=subprocess.DEVNULL, timeout=3.0)
                info = json.loads(raw)
                if isinstance(info, dict) and info.get("available"):
                    primary = info.get("primary_output")
                    target_modes = []
                    for out in info.get("outputs") or []:
                        if out.get("name") == primary and out.get("connected"):
                            target_modes = out.get("modes") or []
                            break
                    if not target_modes:
                        for out in info.get("outputs") or []:
                            if out.get("connected") and out.get("modes"):
                                target_modes = out.get("modes") or []
                                break
                    for m in target_modes:
                        mode = str(m.get("mode") or "")
                        if not mode:
                            continue
                        label = f"{mode}  ← current" if m.get("current") else mode
                        self.res_combo.addItem(label, mode)
                    if self.res_combo.count() > 0:
                        return
            except Exception:
                pass
        try:
            output = subprocess.check_output(["xrandr"], text=True, stderr=subprocess.DEVNULL)
            for line in output.splitlines():
                line = line.strip()
                if line and line[0].isdigit() and "x" in line.split()[0]:
                    mode = line.split()[0]
                    current = "*" in line
                    label = f"{mode}  ← current" if current else mode
                    self.res_combo.addItem(label, mode)
        except Exception:
            self.res_combo.addItem("(xrandr unavailable)")

    def _apply_resolution(self):
        mode = self.res_combo.currentData()
        if not mode:
            return
        exe = shutil.which("coustom-display")
        if exe:
            try:
                proc = subprocess.run([exe, "set", str(mode)], capture_output=True, text=True, timeout=3.0, check=False)
                if proc.returncode == 0:
                    return
                QMessageBox.warning(self, "Display Error", (proc.stderr or proc.stdout).strip() or "Failed to set resolution.")
                return
            except Exception:
                pass
        try:
            subprocess.check_call(["xrandr", "--output", self._primary_output(), "--mode", mode])
        except Exception as e:
            QMessageBox.warning(self, "Display Error", str(e))

    def _primary_output(self) -> str:
        """Best-effort detection of the primary output name."""
        try:
            output = subprocess.check_output(["xrandr"], text=True, stderr=subprocess.DEVNULL)
            for line in output.splitlines():
                if " connected" in line:
                    return line.split()[0]
        except Exception:
            pass
        return "default"


# ===========================================================================
# Network tab
# ===========================================================================
class NetworkTab(QWidget):
    def __init__(self, parent=None):
        super().__init__(parent)
        layout = QVBoxLayout(self)
        layout.setSpacing(12)

        group = QGroupBox("Connections (NetworkManager)")
        g_layout = QVBoxLayout(group)

        self.conn_list = QListWidget()
        self.conn_list.setStyleSheet(f"""
            QListWidget {{
                background: {settings['desktop_bg']};
                color: {settings['taskbar_fg']};
                border: none;
                font-size: {settings['font_size']}px;
            }}
            QListWidget::item:selected {{
                background: {settings['taskbar_accent']};
                color: #11111b;
            }}
        """)
        g_layout.addWidget(self.conn_list)

        btn_row = QHBoxLayout()
        self.btn_refresh = QPushButton("Refresh")
        self.btn_refresh.clicked.connect(self._refresh_connections)
        btn_row.addWidget(self.btn_refresh)

        self.btn_connect = QPushButton("Connect")
        self.btn_connect.clicked.connect(self._connect)
        btn_row.addWidget(self.btn_connect)

        self.btn_disconnect = QPushButton("Disconnect")
        self.btn_disconnect.clicked.connect(self._disconnect)
        btn_row.addWidget(self.btn_disconnect)

        btn_row.addStretch()
        g_layout.addLayout(btn_row)

        layout.addWidget(group)
        layout.addStretch()

        self._refresh_connections()

    def _refresh_connections(self):
        self.conn_list.clear()
        exe = shutil.which("coustom-status")
        if exe:
            try:
                raw = subprocess.check_output(
                    [exe, "connections", "--json"],
                    text=True, stderr=subprocess.DEVNULL, timeout=3.0,
                )
                conns = json.loads(raw)
                if isinstance(conns, list):
                    for c in conns:
                        if not isinstance(c, dict):
                            continue
                        name = str(c.get("name") or "")
                        ctype = str(c.get("conn_type") or "")
                        device = str(c.get("device") or "")
                        item = QListWidgetItem(f"{name}  ({ctype})  [{device or 'disconnected'}]")
                        item.setIcon(make_status_dot_icon(active=bool(c.get("active"))))
                        item.setData(Qt.ItemDataRole.UserRole, name)
                        self.conn_list.addItem(item)
                    return
            except Exception:
                pass
        try:
            output = subprocess.check_output(
                ["nmcli", "-t", "-f", "NAME,TYPE,DEVICE,STATE", "connection", "show"],
                text=True, stderr=subprocess.DEVNULL,
            )
            for line in output.strip().splitlines():
                parts = self._split_nmcli_terse(line)
                if len(parts) >= 4:
                    name, ctype, device = parts[0], parts[1], parts[2]
                    item = QListWidgetItem(f"{name}  ({ctype})  [{device or 'disconnected'}]")
                    item.setIcon(make_status_dot_icon(active=bool(device)))
                    item.setData(Qt.ItemDataRole.UserRole, name)
                    self.conn_list.addItem(item)
                else:
                    self.conn_list.addItem(line)
        except FileNotFoundError:
            self.conn_list.addItem("(nmcli not available)")
        except Exception as e:
            self.conn_list.addItem(f"Error: {e}")

    @staticmethod
    def _split_nmcli_terse(line: str) -> list[str]:
        fields: list[str] = []
        buf: list[str] = []
        escaped = False
        for ch in line:
            if escaped:
                buf.append(ch)
                escaped = False
            elif ch == "\\":
                escaped = True
            elif ch == ":":
                fields.append("".join(buf))
                buf = []
            else:
                buf.append(ch)
        if escaped:
            buf.append("\\")
        fields.append("".join(buf))
        return fields

    def _selected_name(self) -> str:
        item = self.conn_list.currentItem()
        if not item:
            return ""
        data = item.data(Qt.ItemDataRole.UserRole)
        return str(data) if data else ""

    def _connect(self):
        name = self._selected_name()
        if not name:
            return
        exe = shutil.which("coustom-status")
        if exe:
            try:
                proc = subprocess.run([exe, "connect", name], capture_output=True, text=True, timeout=5.0, check=False)
                if proc.returncode == 0:
                    self._refresh_connections()
                    return
                QMessageBox.warning(self, "Connection Error", (proc.stderr or proc.stdout).strip() or "Connect failed.")
                return
            except Exception:
                pass
        try:
            subprocess.check_call(["nmcli", "connection", "up", name])
            self._refresh_connections()
        except Exception as e:
            QMessageBox.warning(self, "Connection Error", str(e))

    def _disconnect(self):
        name = self._selected_name()
        if not name:
            return
        exe = shutil.which("coustom-status")
        if exe:
            try:
                proc = subprocess.run([exe, "disconnect", name], capture_output=True, text=True, timeout=5.0, check=False)
                if proc.returncode == 0:
                    self._refresh_connections()
                    return
                QMessageBox.warning(self, "Disconnect Error", (proc.stderr or proc.stdout).strip() or "Disconnect failed.")
                return
            except Exception:
                pass
        try:
            subprocess.check_call(["nmcli", "connection", "down", name])
            self._refresh_connections()
        except Exception as e:
            QMessageBox.warning(self, "Disconnect Error", str(e))


# ===========================================================================
# About tab
# ===========================================================================
class AboutTab(QWidget):
    def __init__(self, parent=None):
        super().__init__(parent)
        layout = QVBoxLayout(self)
        layout.setSpacing(12)
        layout.setContentsMargins(24, 24, 24, 24)

        title = QLabel("Coustom OS")
        title.setStyleSheet(f"""
            font-size: 28px;
            font-weight: bold;
            color: {settings['taskbar_accent']};
        """)
        layout.addWidget(title)

        version = QLabel(f"Version 0.1.0 · Phase 2")
        version.setStyleSheet(f"font-size: {settings['font_size'] + 2}px; color: {settings['taskbar_fg']};")
        layout.addWidget(version)

        layout.addSpacing(16)

        # System info (prefers Blood-built coustom-info when available)
        sysinfo = self._load_sysinfo()
        if sysinfo:
            info_lines = [
                ("OS", str(sysinfo.get("os") or "(unknown)")),
                ("Kernel", str(sysinfo.get("kernel") or self._run("uname -r"))),
                ("CPU", f"{sysinfo.get('cpu', 'unknown')} ({sysinfo.get('cpu_threads', 0)} threads)"),
                ("Memory", f"{sysinfo.get('mem_used_mib', 0)} / {sysinfo.get('mem_total_mib', 0)} MiB"),
                ("Architecture", self._run("uname -m")),
                ("Hostname", self._run("hostname")),
                ("Display Server", "X11 (Xorg + Openbox)"),
                ("DE Toolkit", "Python 3 + PyQt6 + Blood helpers"),
                ("Config File", str(SETTINGS_FILE)),
            ]
        else:
            info_lines = [
                ("Kernel", self._run("uname -r")),
                ("Architecture", self._run("uname -m")),
                ("Hostname", self._run("hostname")),
                ("Display Server", "X11 (Xorg + Openbox)"),
                ("DE Toolkit", "Python 3 + PyQt6"),
                ("Config File", str(SETTINGS_FILE)),
            ]

        for label_text, value_text in info_lines:
            row = QHBoxLayout()
            lbl = QLabel(f"{label_text}:")
            lbl.setStyleSheet(f"font-weight: bold; color: {settings['taskbar_fg']}; font-size: {settings['font_size']}px;")
            lbl.setFixedWidth(140)
            row.addWidget(lbl)

            val = QLabel(value_text)
            val.setStyleSheet(f"color: {settings['taskbar_fg']}; font-size: {settings['font_size']}px;")
            val.setTextInteractionFlags(Qt.TextInteractionFlag.TextSelectableByMouse)
            row.addWidget(val, stretch=1)

            layout.addLayout(row)

        layout.addStretch()

    @staticmethod
    def _load_sysinfo() -> dict | None:
        exe = shutil.which("coustom-info")
        if not exe:
            return None
        try:
            raw = subprocess.check_output(
                [exe, "--json"], text=True, stderr=subprocess.DEVNULL, timeout=2.0
            )
            data = json.loads(raw)
            return data if isinstance(data, dict) else None
        except Exception:
            return None

    @staticmethod
    def _run(cmd: str) -> str:
        try:
            return subprocess.check_output(cmd.split(), text=True, stderr=subprocess.DEVNULL).strip()
        except Exception:
            return "(unknown)"


# ===========================================================================
# Main Settings window
# ===========================================================================
class SettingsPanel(QMainWindow):
    """Tabbed settings window for Coustom OS."""

    def __init__(self, initial_tab: str | None = None, parent=None):
        super().__init__(parent)
        self.setWindowTitle("Settings — Coustom OS")
        self.setMinimumSize(600, 440)
        self.resize(680, 520)

        self._tab_indices: dict[str, int] = {}
        self._apply_theme()
        self._build_ui()
        if initial_tab:
            self.select_tab(initial_tab)

    def _apply_theme(self):
        self.setStyleSheet(f"""
            QMainWindow {{
                background: {settings['desktop_bg']};
            }}
            QTabWidget::pane {{
                background: {settings['desktop_bg']};
                border: 1px solid {settings['taskbar_hover']};
                border-radius: {settings['border_radius']}px;
            }}
            QTabBar::tab {{
                background: {settings['taskbar_bg']};
                color: {settings['taskbar_fg']};
                padding: 8px 18px;
                border: none;
                font-size: {settings['font_size']}px;
            }}
            QTabBar::tab:selected {{
                background: {settings['taskbar_accent']};
                color: #11111b;
                font-weight: bold;
            }}
            QTabBar::tab:hover {{
                background: {settings['taskbar_hover']};
            }}
            QGroupBox {{
                color: {settings['taskbar_fg']};
                font-weight: bold;
                font-size: {settings['font_size']}px;
                border: 1px solid {settings['taskbar_hover']};
                border-radius: {settings['border_radius']}px;
                margin-top: 12px;
                padding-top: 16px;
            }}
            QGroupBox::title {{
                subcontrol-origin: margin;
                padding: 0 8px;
            }}
            QPushButton {{
                background: {settings['taskbar_hover']};
                color: {settings['taskbar_fg']};
                border: none;
                border-radius: {settings['border_radius']}px;
                padding: 6px 14px;
                font-size: {settings['font_size']}px;
            }}
            QPushButton:hover {{
                background: {settings['taskbar_active']};
            }}
            QComboBox {{
                background: {settings['taskbar_hover']};
                color: {settings['taskbar_fg']};
                border: 1px solid {settings['taskbar_active']};
                border-radius: {settings['border_radius']}px;
                padding: 4px 8px;
                font-size: {settings['font_size']}px;
            }}
            QLabel {{
                color: {settings['taskbar_fg']};
            }}
        """)

    def _build_ui(self):
        self.tabs = QTabWidget()
        for label, widget in (
            ("Appearance", AppearanceTab()),
            ("Display", DisplayTab()),
            ("Network", NetworkTab()),
            ("About", AboutTab()),
        ):
            idx = self.tabs.addTab(widget, label)
            self._tab_indices[label.lower()] = idx
        self.setCentralWidget(self.tabs)

    def select_tab(self, name: str):
        idx = self._tab_indices.get(name.strip().lower())
        if idx is not None:
            self.tabs.setCurrentIndex(idx)


def launch_settings(initial_tab: str | None = None):
    """Convenience launcher."""
    panel = SettingsPanel(initial_tab=initial_tab)
    panel.show()
    return panel


def main() -> int:
    """Standalone entry point used by the .desktop file."""
    parser = argparse.ArgumentParser(description="Coustom OS Settings")
    parser.add_argument("--tab", default=None, help="Initial tab (appearance, display, network, about)")
    args, qt_args = parser.parse_known_args()
    app = QApplication([sys.argv[0], *qt_args])
    panel = launch_settings(initial_tab=args.tab)
    return app.exec()


if __name__ == "__main__":
    sys.exit(main())
