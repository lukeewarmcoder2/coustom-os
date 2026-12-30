"""
Coustom OS — Start Menu.

Popup panel anchored above the Start button.  Shows an app list parsed from
.desktop files, a search bar for real-time filtering, and power/session buttons.
"""

import subprocess

from PyQt6.QtCore import Qt, QTimer, QProcess
from PyQt6.QtGui import QFont, QColor, QIcon, QGuiApplication
from PyQt6.QtWidgets import (
    QWidget, QVBoxLayout, QHBoxLayout, QLineEdit, QScrollArea,
    QPushButton, QLabel, QSizePolicy, QFrame, QApplication,
)

from config import settings
from desktop_entry import scan_desktop_files, DesktopEntry
from taskbar import EWMHHelper, HAS_XLIB

_SKIP_WM_STATES = (
    "_NET_WM_STATE_SKIP_TASKBAR",
    "_NET_WM_STATE_SKIP_PAGER",
)


class AppButton(QPushButton):
    """A single application entry inside the start menu."""

    def __init__(self, entry: DesktopEntry, close_callback, parent=None):
        super().__init__(parent)
        self.entry = entry
        self._close_menu = close_callback

        self.setText(f"  {entry.name}")
        self.setToolTip(entry.comment or entry.exec_cmd)
        self.setFixedHeight(36)
        self.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Fixed)
        self.setCursor(Qt.CursorShape.PointingHandCursor)

        self.setStyleSheet(f"""
            QPushButton {{
                background: transparent;
                color: {settings['startmenu_fg']};
                border: none;
                border-radius: {settings['border_radius']}px;
                text-align: left;
                padding-left: 12px;
                font-size: {settings['font_size']}px;
            }}
            QPushButton:hover {{
                background: {settings['startmenu_hover']};
            }}
        """)
        self.clicked.connect(self._launch)

    def _launch(self):
        cmd = self.entry.launch_command()
        try:
            subprocess.Popen(cmd, shell=True, start_new_session=True,
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        except Exception:
            pass
        self._close_menu()


class StartMenu(QWidget):
    """The start menu popup panel."""

    def __init__(self, parent=None, ewmh=None):
        super().__init__(parent)
        self._ewmh = ewmh if ewmh is not None else (EWMHHelper() if HAS_XLIB else None)
        self._entries = []
        self._app_buttons: list[AppButton] = []
        self._setup_window()
        self._build_ui()
        self._load_entries()

    # -- window setup -------------------------------------------------------

    def _setup_window(self):
        # Use Tool (not Popup, which collides with Tool's bitmask and would
        # imply override-redirect if used alone) so Openbox manages the window
        # and keyboard focus on the search QLineEdit works reliably.
        self.setWindowFlags(
            Qt.WindowType.FramelessWindowHint
            | Qt.WindowType.WindowStaysOnTopHint
            | Qt.WindowType.Tool
        )
        self.setFixedSize(settings["startmenu_width"], settings["startmenu_height"])
        self.setStyleSheet(f"""
            QWidget#StartMenuRoot {{
                background: {settings['startmenu_bg']};
                border: 1px solid {settings['startmenu_hover']};
                border-radius: 8px;
            }}
        """)
        self.setObjectName("StartMenuRoot")

    # -- UI -----------------------------------------------------------------

    def _build_ui(self):
        root = QVBoxLayout(self)
        root.setContentsMargins(8, 10, 8, 8)
        root.setSpacing(6)

        # Search bar
        self.search_input = QLineEdit()
        self.search_input.setPlaceholderText("🔍  Search apps…")
        self.search_input.setFixedHeight(34)
        self.search_input.setStyleSheet(f"""
            QLineEdit {{
                background: {settings['startmenu_hover']};
                color: {settings['startmenu_fg']};
                border: 1px solid {settings['startmenu_accent']};
                border-radius: {settings['border_radius']}px;
                padding: 0 10px;
                font-size: {settings['font_size']}px;
            }}
        """)
        self.search_input.textChanged.connect(self._filter_apps)
        root.addWidget(self.search_input)

        # Scrollable app list
        scroll = QScrollArea()
        scroll.setWidgetResizable(True)
        scroll.setHorizontalScrollBarPolicy(Qt.ScrollBarPolicy.ScrollBarAlwaysOff)
        scroll.setStyleSheet("""
            QScrollArea { background: transparent; border: none; }
            QScrollBar:vertical {
                background: transparent; width: 6px;
            }
            QScrollBar::handle:vertical {
                background: #45475a; border-radius: 3px; min-height: 20px;
            }
        """)

        self.app_container = QWidget()
        self.app_layout = QVBoxLayout(self.app_container)
        self.app_layout.setContentsMargins(0, 0, 0, 0)
        self.app_layout.setSpacing(2)
        self.app_layout.addStretch()

        scroll.setWidget(self.app_container)
        root.addWidget(scroll, stretch=1)

        # Separator
        sep = QFrame()
        sep.setFrameShape(QFrame.Shape.HLine)
        sep.setStyleSheet(f"color: {settings['startmenu_hover']};")
        root.addWidget(sep)

        # Power buttons row
        power_row = QHBoxLayout()
        power_row.setSpacing(6)

        for label, tooltip, cmd in [
            ("⏻", "Shut down", "systemctl poweroff"),
            ("⟳", "Restart", "systemctl reboot"),
            ("⎋", "Log out", "__logout__"),
        ]:
            btn = QPushButton(label)
            btn.setToolTip(tooltip)
            btn.setFixedSize(42, 34)
            btn.setCursor(Qt.CursorShape.PointingHandCursor)
            btn.setStyleSheet(f"""
                QPushButton {{
                    background: {settings['startmenu_hover']};
                    color: {settings['startmenu_fg']};
                    border: none;
                    border-radius: {settings['border_radius']}px;
                    font-size: 16px;
                }}
                QPushButton:hover {{
                    background: #f38ba8;
                    color: #11111b;
                }}
            """)
            btn.clicked.connect(lambda checked, c=cmd: self._power_action(c))
            power_row.addWidget(btn)

        power_row.addStretch()
        root.addLayout(power_row)

    # -- data ---------------------------------------------------------------

    def _load_entries(self):
        self._entries = scan_desktop_files()
        self._rebuild_app_list(self._entries)

    def _rebuild_app_list(self, entries: list[DesktopEntry]):
        # Clear existing
        for btn in self._app_buttons:
            btn.deleteLater()
        self._app_buttons.clear()

        # Group by primary category
        groups: dict[str, list[DesktopEntry]] = {}
        for e in entries:
            groups.setdefault(e.primary_category, []).append(e)

        # Remove the stretch at the bottom
        while self.app_layout.count():
            item = self.app_layout.takeAt(0)
            w = item.widget()
            if w:
                w.deleteLater()

        for cat_name in sorted(groups.keys()):
            # Category header
            header = QLabel(cat_name)
            header.setStyleSheet(f"""
                color: {settings['startmenu_accent']};
                font-size: {settings['font_size'] - 1}px;
                font-weight: bold;
                padding: 6px 12px 2px 12px;
            """)
            self.app_layout.addWidget(header)

            for entry in groups[cat_name]:
                btn = AppButton(entry, self.hide)
                self.app_layout.addWidget(btn)
                self._app_buttons.append(btn)

        self.app_layout.addStretch()

    # -- search filter ------------------------------------------------------

    def _filter_apps(self, text: str):
        query = text.lower().strip()
        if not query:
            self._rebuild_app_list(self._entries)
            return
        filtered = [e for e in self._entries if query in e.name.lower() or query in e.comment.lower()]
        self._rebuild_app_list(filtered)

    # -- power actions ------------------------------------------------------

    def _power_action(self, cmd: str):
        self.hide()
        if cmd == "__logout__":
            QApplication.instance().quit()
        else:
            subprocess.Popen(cmd.split(), start_new_session=True)

    # -- EWMH hints ---------------------------------------------------------

    def _get_wid(self) -> int:
        try:
            return int(self.winId())
        except Exception:
            return 0

    def _apply_skip_state_property(self):
        """Set SKIP_TASKBAR/SKIP_PAGER directly on the unmapped X window."""
        if not self._ewmh:
            return
        wid = self._get_wid()
        if wid:
            QGuiApplication.sync()
            self._ewmh.add_wm_state(wid, _SKIP_WM_STATES, send_message=False)

    def _send_skip_state_message(self):
        """Ask the WM via _NET_WM_STATE ClientMessage after mapping."""
        if not self._ewmh or not self.isVisible():
            return
        wid = self._get_wid()
        if wid:
            self._ewmh.add_wm_state(wid, _SKIP_WM_STATES, send_message=True)

    def _focus_search_input(self):
        if not self.isVisible():
            return
        self.raise_()
        self.activateWindow()
        if not self.search_input.hasFocus():
            self.search_input.setFocus(Qt.FocusReason.ActiveWindowFocusReason)

    def showEvent(self, event):
        super().showEvent(event)
        self._apply_skip_state_property()
        QTimer.singleShot(0, self._send_skip_state_message)
        QTimer.singleShot(0, self._focus_search_input)

    # -- positioning --------------------------------------------------------

    def show_anchored(self, taskbar_x: int, taskbar_y: int):
        """Show the menu anchored above the start button."""
        x = taskbar_x
        y = taskbar_y - self.height()
        self.move(x, y)
        self.search_input.clear()
        self._apply_skip_state_property()
        self.show()
        self.raise_()
        self.activateWindow()
        self.search_input.setFocus(Qt.FocusReason.ActiveWindowFocusReason)

    def toggle(self, taskbar_x: int, taskbar_y: int):
        if self.isVisible():
            self.hide()
        else:
            self.show_anchored(taskbar_x, taskbar_y)
