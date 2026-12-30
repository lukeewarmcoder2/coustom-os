#!/usr/bin/env python3
"""
Coustom OS Desktop Environment — Session Manager.

This is the entry point for the entire DE.  It is launched by Openbox's
autostart and creates:
  • The desktop background (solid colour or wallpaper on the X root window)
  • The taskbar panel (bottom of screen)
  • The start menu (toggled by the taskbar's Start button)

Child windows (file manager, settings, apps) are launched on demand by the
start menu or desktop shortcuts.
"""

import os
import signal
import sys

# Ensure the de/ directory is on the Python path so local imports work
# regardless of how session.py is invoked (e.g. from /opt/coustom-os/de/).
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from PyQt6.QtCore import Qt, QTimer
from PyQt6.QtGui import QColor, QPalette, QPixmap, QScreen, QGuiApplication
from PyQt6.QtWidgets import QApplication, QWidget, QLabel

from config import settings
from taskbar import Taskbar
from startmenu import StartMenu
from notifications import NotificationDaemon


# ---------------------------------------------------------------------------
# Desktop background widget
# ---------------------------------------------------------------------------
class DesktopBackground(QWidget):
    """Full-screen background widget: solid colour or wallpaper image."""

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setWindowFlags(
            Qt.WindowType.FramelessWindowHint
            | Qt.WindowType.WindowStaysOnBottomHint
            | Qt.WindowType.Tool
        )
        self.setAttribute(Qt.WidgetAttribute.WA_X11NetWmWindowTypeDesktop)

        screen = QApplication.primaryScreen()
        if screen:
            geo = screen.geometry()
            self.setGeometry(geo)
        else:
            self.resize(1920, 1080)

        self._apply_background()

    def _apply_background(self):
        wp = settings["wallpaper"]
        if wp and os.path.isfile(wp):
            pix = QPixmap(wp).scaled(
                self.width(), self.height(),
                Qt.AspectRatioMode.KeepAspectRatioByExpanding,
                Qt.TransformationMode.SmoothTransformation,
            )
            # Centre-crop
            x_offset = (pix.width() - self.width()) // 2
            y_offset = (pix.height() - self.height()) // 2
            pix = pix.copy(x_offset, y_offset, self.width(), self.height())

            bg_label = QLabel(self)
            bg_label.setPixmap(pix)
            bg_label.setGeometry(0, 0, self.width(), self.height())
        else:
            self.setStyleSheet(f"background: {settings['desktop_bg']};")


# ---------------------------------------------------------------------------
# Session orchestrator
# ---------------------------------------------------------------------------
class Session:
    """Manages the lifecycle of all DE components."""

    def __init__(self, app: QApplication):
        self.app = app
        self.desktop: DesktopBackground | None = None
        self.taskbar: Taskbar | None = None
        self.start_menu: StartMenu | None = None
        self.notifications: NotificationDaemon | None = None

    def start(self):
        """Create and show all DE components."""
        # Desktop background
        self.desktop = DesktopBackground()
        self.desktop.show()

        # Taskbar and start menu share one X11/EWMH connection.
        self.taskbar = Taskbar(
            start_menu_toggle_callback=self._toggle_start_menu,
            start_menu_close_callback=self._close_start_menu,
        )
        self.start_menu = StartMenu(ewmh=self.taskbar._ewmh)
        self.notifications = NotificationDaemon(
            ewmh=self.taskbar._ewmh,
            taskbar_height_fn=lambda: self.taskbar.height() if self.taskbar else settings["taskbar_height"],
        )
        self.notifications.start()
        self.app.aboutToQuit.connect(self.notifications.stop)
        self.taskbar.show()

    def _close_start_menu(self):
        """Hide the start menu if it is currently visible."""
        if self.start_menu is not None and self.start_menu.isVisible():
            self.start_menu.hide()

    def _toggle_start_menu(self):
        """Toggle the start menu, anchored above the Start button."""
        if self.taskbar is None or self.start_menu is None:
            return
        if not self.start_menu.isVisible():
            self.taskbar.close_tray_popups()
        btn = self.taskbar.start_btn
        # Global position of the start button's top-left corner
        pos = btn.mapToGlobal(btn.rect().topLeft())
        self.start_menu.toggle(pos.x(), pos.y())


# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------
def main():
    # Allow clean shutdown on SIGTERM/SIGINT (e.g. from openbox --exit).
    signal.signal(signal.SIGTERM, lambda *_: QApplication.instance().quit())
    signal.signal(signal.SIGINT, lambda *_: QApplication.instance().quit())

    app = QApplication(sys.argv)
    app.setApplicationName("Coustom OS Desktop")
    app.setApplicationVersion("0.1.0")

    # Use a dark palette as the application-wide default so any unstyled
    # widget still looks reasonable.
    palette = QPalette()
    palette.setColor(QPalette.ColorRole.Window, QColor(settings["desktop_bg"]))
    palette.setColor(QPalette.ColorRole.WindowText, QColor(settings["taskbar_fg"]))
    palette.setColor(QPalette.ColorRole.Base, QColor(settings["taskbar_bg"]))
    palette.setColor(QPalette.ColorRole.Text, QColor(settings["taskbar_fg"]))
    palette.setColor(QPalette.ColorRole.Button, QColor(settings["taskbar_hover"]))
    palette.setColor(QPalette.ColorRole.ButtonText, QColor(settings["taskbar_fg"]))
    palette.setColor(QPalette.ColorRole.Highlight, QColor(settings["taskbar_accent"]))
    palette.setColor(QPalette.ColorRole.HighlightedText, QColor("#11111b"))
    app.setPalette(palette)

    session = Session(app)
    session.start()

    sys.exit(app.exec())


if __name__ == "__main__":
    main()
