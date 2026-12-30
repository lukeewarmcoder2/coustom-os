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

from PyQt6.QtGui import QColor, QPalette
from PyQt6.QtWidgets import QApplication

from config import settings
from desktop import DesktopWindow
from lockscreen import LockScreen
from taskbar import Taskbar
from startmenu import StartMenu
from notifications import NotificationDaemon


# ---------------------------------------------------------------------------
# Session orchestrator
# ---------------------------------------------------------------------------
class Session:
    """Manages the lifecycle of all DE components."""

    def __init__(self, app: QApplication):
        self.app = app
        self.desktop: DesktopWindow | None = None
        self.taskbar: Taskbar | None = None
        self.start_menu: StartMenu | None = None
        self.notifications: NotificationDaemon | None = None
        self.lock_screen: LockScreen | None = None

    def start(self):
        """Create and show all DE components."""
        self.lock_screen = LockScreen()

        # Taskbar, desktop, start menu, and notifications share one X11/EWMH connection.
        self.taskbar = Taskbar(
            start_menu_toggle_callback=self._toggle_start_menu,
            start_menu_close_callback=self._close_start_menu,
        )
        self.desktop = DesktopWindow(
            ewmh=self.taskbar._ewmh,
            on_desktop_click=self.taskbar.close_all_popups,
            on_lock=self.lock,
        )
        self.desktop.show()

        self.start_menu = StartMenu(
            ewmh=self.taskbar._ewmh,
            lock_callback=self.lock,
        )
        self.notifications = NotificationDaemon(
            ewmh=self.taskbar._ewmh,
            taskbar_height_fn=lambda: self.taskbar.height() if self.taskbar else settings["taskbar_height"],
        )
        self.notifications.start()
        self.app.aboutToQuit.connect(self.notifications.stop)
        self.taskbar.show()
        self.desktop.lower()

    def lock(self):
        """Close open shell popups and engage the session lock screen."""
        if self.taskbar is not None:
            self.taskbar.close_all_popups()
        if self.lock_screen is not None:
            self.lock_screen.lock()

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
