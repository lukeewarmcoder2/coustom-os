#!/usr/bin/env python3
"""
Coustom OS — Session Lock Screen.

Covers every screen with a frameless, bypass-WM overlay displaying the clock,
date, current username, and a password prompt verified against PAM via
``/bin/su`` over a pseudo-terminal (no root needed, no hardcoded credentials).

Security note:
  This is a lightweight X11 session lock matching the Python/PyQt6 Phase 4
  desktop. It uses BypassWindowManagerHint and focus enforcement to block WM dismissal (Alt-Tab / Alt-F4),
  but an X11 client cannot block kernel VT switching (Ctrl+Alt+F2) or killing
  the X server.
"""

from __future__ import annotations

import errno
import fcntl
import getpass
import os
import pty
import select
import signal
import subprocess
import sys
import termios
import time
from typing import Callable

from PyQt6.QtCore import QThread, Qt, QTimer, pyqtSignal
from PyQt6.QtGui import QColor, QPainter, QPixmap
from PyQt6.QtWidgets import (
    QApplication, QFrame, QHBoxLayout, QLabel, QLineEdit,
    QPushButton, QVBoxLayout, QWidget,
)

from config import settings
from icons import make_lock_icon


def verify_password(username: str, password: str, timeout: float = 12.0) -> tuple[bool, str]:
    """Verify *username*'s login password using ``/bin/su`` on a PTY."""
    if not password:
        return False, "Enter your password."

    su_bin = "/bin/su" if os.path.isfile("/bin/su") else "su"
    master_fd, slave_fd = pty.openpty()
    proc: subprocess.Popen | None = None

    def _setup_ctty() -> None:
        os.setsid()
        try:
            fcntl.ioctl(slave_fd, termios.TIOCSCTTY, 0)
        except OSError:
            pass

    child_env = {
        "PATH": os.environ.get("PATH", "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"),
        "LC_ALL": "C",
        "LANG": "C",
    }

    try:
        proc = subprocess.Popen(
            [su_bin, "-s", "/bin/sh", "-c", "true", username],
            stdin=slave_fd,
            stdout=slave_fd,
            stderr=slave_fd,
            close_fds=True,
            env=child_env,
            preexec_fn=_setup_ctty,
        )
        os.close(slave_fd)
        slave_fd = -1

        buf = b""
        sent_pw = False
        deadline = time.monotonic() + timeout

        while time.monotonic() < deadline:
            remaining = max(0.05, deadline - time.monotonic())
            readable, _, _ = select.select([master_fd], [], [], min(0.25, remaining))
            if readable:
                try:
                    chunk = os.read(master_fd, 1024)
                except OSError as exc:
                    if exc.errno == errno.EIO:
                        break
                    raise
                if not chunk:
                    break
                buf += chunk
                if not sent_pw and b"password" in buf.lower():
                    payload = password.encode("utf-8") + b"\n"
                    view = memoryview(payload)
                    written = 0
                    while written < len(payload):
                        written += os.write(master_fd, view[written:])
                    sent_pw = True
            elif proc.poll() is not None:
                break

        # After EIO/EOF on the PTY slave, the child may still be exiting;
        # wait for it rather than misreporting exit as a timeout.
        try:
            rc = proc.wait(timeout=max(0.5, deadline - time.monotonic()))
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait(timeout=1.0)
            return False, "Authentication timed out."

        if rc == 0:
            return True, ""
        return False, "Incorrect password."
    except FileNotFoundError:
        return False, "su command not available."
    except Exception:
        return False, "Authentication failed."
    finally:
        if slave_fd >= 0:
            try:
                os.close(slave_fd)
            except OSError:
                pass
        try:
            os.close(master_fd)
        except OSError:
            pass
        if proc is not None and proc.poll() is None:
            try:
                proc.kill()
                proc.wait(timeout=1.0)
            except Exception:
                pass


class _AuthWorker(QThread):
    finished_check = pyqtSignal(bool, str)

    def __init__(
        self,
        username: str,
        password: str,
        verify_fn: Callable[[str, str], tuple[bool, str]],
        parent=None,
    ):
        super().__init__(parent)
        self._username = username
        self._password = password
        self._verify_fn = verify_fn

    def run(self):
        ok, err = self._verify_fn(self._username, self._password)
        self._password = ""
        self.finished_check.emit(ok, err)


class _LockOverlay(QWidget):
    """Frameless bypass-WM fullscreen backdrop shared by primary & extra screens."""

    def __init__(self, screen_geo, parent=None):
        super().__init__(parent)
        self._allow_close = False
        self._pixmap = QPixmap()
        self.setWindowFlags(
            Qt.WindowType.FramelessWindowHint
            | Qt.WindowType.WindowStaysOnTopHint
            | Qt.WindowType.BypassWindowManagerHint
        )
        self.setGeometry(screen_geo)
        self._load_wallpaper()

    def _load_wallpaper(self):
        wp = str(settings.get("wallpaper") or "").strip()
        if not wp or not os.path.isfile(wp):
            self._pixmap = QPixmap()
            return
        pm = QPixmap(wp)
        if pm.isNull():
            self._pixmap = QPixmap()
            return
        scaled = pm.scaled(
            max(1, self.width()),
            max(1, self.height()),
            Qt.AspectRatioMode.KeepAspectRatioByExpanding,
            Qt.TransformationMode.SmoothTransformation,
        )
        x_off = max(0, (scaled.width() - self.width()) // 2)
        y_off = max(0, (scaled.height() - self.height()) // 2)
        self._pixmap = scaled.copy(x_off, y_off, self.width(), self.height())

    def paintEvent(self, _event):
        p = QPainter(self)
        p.fillRect(self.rect(), QColor(str(settings.get("desktop_bg") or "#181825")))
        if not self._pixmap.isNull():
            p.drawPixmap(0, 0, self._pixmap)
        p.fillRect(self.rect(), QColor(17, 17, 27, 185))
        p.end()

    def closeEvent(self, event):
        if self._allow_close:
            event.accept()
        else:
            event.ignore()


class LockScreen(QWidget):
    """Session lock controller managing overlays, focus enforcement, and auth."""

    unlocked = pyqtSignal()

    def __init__(
        self,
        username: str | None = None,
        verify_fn: Callable[[str, str], tuple[bool, str]] = verify_password,
        parent=None,
    ):
        super().__init__(parent)
        self._username = username or getpass.getuser()
        self._verify_fn = verify_fn
        self._locked = False
        self._auth_worker: _AuthWorker | None = None
        self._secondary_overlays: list[_LockOverlay] = []
        self._primary_overlay: _LockOverlay | None = None

        self._clock_timer = QTimer(self)
        self._clock_timer.timeout.connect(self._update_clock)

        self._guard_timer = QTimer(self)
        self._guard_timer.setInterval(500)
        self._guard_timer.timeout.connect(self._enforce_topmost)

    @property
    def is_locked(self) -> bool:
        return self._locked

    def lock(self):
        """Show lock overlays across all screens and focus the password input."""
        if self._locked:
            self._enforce_topmost()
            return

        settings.load()
        self._locked = True

        screens = QApplication.screens()
        primary = QApplication.primaryScreen()
        primary_geo = primary.geometry() if primary else self.geometry()

        self._secondary_overlays = []
        for scr in screens:
            if scr is primary:
                continue
            ov = _LockOverlay(scr.geometry())
            ov.showFullScreen()
            ov.raise_()
            self._secondary_overlays.append(ov)

        self._primary_overlay = self._build_primary_overlay(primary_geo)
        self._primary_overlay.showFullScreen()
        self._primary_overlay.raise_()
        self._primary_overlay.activateWindow()
        self._password_input.setFocus(Qt.FocusReason.ActiveWindowFocusReason)

        self._update_clock()
        self._clock_timer.start(10_000)
        self._guard_timer.start()

    def _build_primary_overlay(self, screen_geo) -> _LockOverlay:
        overlay = _LockOverlay(screen_geo)
        overlay.keyPressEvent = self._on_key_press
        overlay.mousePressEvent = self._on_overlay_click

        outer = QVBoxLayout(overlay)
        outer.setContentsMargins(24, 24, 24, 24)
        outer.addStretch(1)

        # Clock & date above card
        self._clock_label = QLabel()
        self._clock_label.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self._clock_label.setStyleSheet(
            f"color: {settings['taskbar_fg']}; font-size: 56px; font-weight: bold;"
        )
        outer.addWidget(self._clock_label)

        self._date_label = QLabel()
        self._date_label.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self._date_label.setStyleSheet(
            f"color: #a6adc8; font-size: 16px; margin-bottom: 24px;"
        )
        outer.addWidget(self._date_label)

        # Center unlock card
        card_row = QHBoxLayout()
        card_row.addStretch(1)

        card = QFrame()
        card.setFixedWidth(340)
        card.setStyleSheet(f"""
            QFrame {{
                background: {settings['taskbar_bg']};
                border: 1px solid {settings['taskbar_hover']};
                border-radius: 12px;
            }}
        """)
        card_layout = QVBoxLayout(card)
        card_layout.setContentsMargins(28, 28, 28, 24)
        card_layout.setSpacing(12)

        icon_lbl = QLabel()
        icon_lbl.setAlignment(Qt.AlignmentFlag.AlignCenter)
        icon_lbl.setStyleSheet("border: none; background: transparent;")
        icon_lbl.setPixmap(make_lock_icon(settings["taskbar_accent"], 32).pixmap(32, 32))
        card_layout.addWidget(icon_lbl)

        user_lbl = QLabel(self._username)
        user_lbl.setAlignment(Qt.AlignmentFlag.AlignCenter)
        user_lbl.setStyleSheet(
            f"border: none; background: transparent; color: {settings['taskbar_fg']}; "
            f"font-size: 18px; font-weight: bold;"
        )
        card_layout.addWidget(user_lbl)

        self._password_input = QLineEdit()
        self._password_input.setPlaceholderText("Password")
        self._password_input.setEchoMode(QLineEdit.EchoMode.Password)
        self._password_input.setFixedHeight(38)
        self._password_input.setStyleSheet(f"""
            QLineEdit {{
                background: {settings['taskbar_hover']};
                color: {settings['taskbar_fg']};
                border: 1px solid {settings['taskbar_active']};
                border-radius: 6px;
                padding: 0 12px;
                font-size: 13px;
            }}
            QLineEdit:focus {{
                border: 1px solid {settings['taskbar_accent']};
            }}
        """)
        self._password_input.returnPressed.connect(self._submit_password)
        self._password_input.installEventFilter(self)
        card_layout.addWidget(self._password_input)

        self._unlock_btn = QPushButton("Unlock")
        self._unlock_btn.setFixedHeight(36)
        self._unlock_btn.setCursor(Qt.CursorShape.PointingHandCursor)
        self._unlock_btn.setStyleSheet(f"""
            QPushButton {{
                background: {settings['taskbar_accent']};
                color: #11111b;
                border: none;
                border-radius: 6px;
                font-weight: bold;
                font-size: 13px;
            }}
            QPushButton:hover {{
                background: #a6c8ff;
            }}
            QPushButton:disabled {{
                background: {settings['taskbar_active']};
                color: #a6adc8;
            }}
        """)
        self._unlock_btn.clicked.connect(self._submit_password)
        card_layout.addWidget(self._unlock_btn)

        self._status_label = QLabel("")
        self._status_label.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self._status_label.setWordWrap(True)
        self._status_label.setStyleSheet(
            "border: none; background: transparent; color: #f38ba8; font-size: 12px;"
        )
        card_layout.addWidget(self._status_label)

        card_row.addWidget(card)
        card_row.addStretch(1)
        outer.addLayout(card_row)
        outer.addStretch(2)
        return overlay

    def eventFilter(self, obj, event):
        if self._locked and obj is getattr(self, "_password_input", None):
            if event.type() == event.Type.KeyPress:
                if event.key() == Qt.Key.Key_Escape:
                    self._password_input.clear()
                    self._status_label.setText("")
                    return True
                if event.modifiers() & Qt.KeyboardModifier.AltModifier and event.key() in (
                    Qt.Key.Key_F4, Qt.Key.Key_Tab,
                ):
                    return True
        return super().eventFilter(obj, event)

    def _on_overlay_click(self, event):
        if self._locked and hasattr(self, "_password_input"):
            self._password_input.setFocus(Qt.FocusReason.MouseFocusReason)
        event.accept()

    def _on_key_press(self, event):
        if event.key() == Qt.Key.Key_Escape:
            self._password_input.clear()
            self._status_label.setText("")
            event.accept()
            return
        if event.modifiers() & Qt.KeyboardModifier.AltModifier and event.key() in (
            Qt.Key.Key_F4, Qt.Key.Key_Tab,
        ):
            event.accept()
            return
        QWidget.keyPressEvent(self._primary_overlay, event)

    def _update_clock(self):
        if self._primary_overlay is None:
            return
        self._clock_label.setText(time.strftime("%H:%M"))
        self._date_label.setText(time.strftime("%A, %d %B %Y"))

    def _enforce_topmost(self):
        if not self._locked:
            return
        for ov in self._secondary_overlays:
            ov.raise_()
        if self._primary_overlay is not None:
            self._primary_overlay.raise_()
            self._primary_overlay.activateWindow()
            if not self._password_input.hasFocus():
                self._password_input.setFocus(Qt.FocusReason.ActiveWindowFocusReason)

    def _submit_password(self):
        if not self._locked or self._auth_worker is not None:
            return
        pw = self._password_input.text()
        if not pw:
            self._status_label.setText("Enter your password.")
            return
        self._password_input.setEnabled(False)
        self._unlock_btn.setEnabled(False)
        self._status_label.setStyleSheet(
            "border: none; background: transparent; color: #a6adc8; font-size: 12px;"
        )
        self._status_label.setText("Checking password…")

        worker = _AuthWorker(self._username, pw, self._verify_fn, self)
        worker.finished_check.connect(self._on_auth_result)
        self._auth_worker = worker
        worker.start()

    def _on_auth_result(self, ok: bool, err: str):
        self._auth_worker = None
        if ok:
            self.unlock()
            return
        self._password_input.setEnabled(True)
        self._unlock_btn.setEnabled(True)
        self._password_input.clear()
        self._status_label.setStyleSheet(
            "border: none; background: transparent; color: #f38ba8; font-size: 12px;"
        )
        self._status_label.setText(err or "Incorrect password.")
        self._password_input.setFocus(Qt.FocusReason.ActiveWindowFocusReason)

    def unlock(self):
        """Release grabs, tear down overlays, and notify listeners."""
        if not self._locked:
            return
        self._locked = False
        self._clock_timer.stop()
        self._guard_timer.stop()

        for ov in self._secondary_overlays:
            ov._allow_close = True
            ov.close()
        self._secondary_overlays = []

        if self._primary_overlay is not None:
            self._primary_overlay._allow_close = True
            self._primary_overlay.close()
            self._primary_overlay = None

        self.unlocked.emit()


def main() -> int:
    # Isolated PAM check entrypoint for the native C++20/Qt6 lock screen UI.
    # Reads the password strictly from stdin (never argv/env/disk) and reuses
    # the live-verified verify_password() helper.
    if len(sys.argv) == 2 and sys.argv[1] == "--check-stdin":
        pw = sys.stdin.readline().rstrip("\r\n")
        ok, err = verify_password(getpass.getuser(), pw)
        if ok:
            return 0
        sys.stderr.write((err or "Incorrect password.") + "\n")
        return 1

    signal.signal(signal.SIGTERM, signal.SIG_IGN)
    signal.signal(signal.SIGINT, signal.SIG_IGN)
    app = QApplication(sys.argv)
    app.setApplicationName("Coustom OS Lock Screen")
    locker = LockScreen()
    locker.unlocked.connect(app.quit)
    locker.lock()
    return app.exec()


if __name__ == "__main__":
    sys.exit(main())
