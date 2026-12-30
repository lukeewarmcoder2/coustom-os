"""
Coustom OS — Desktop Surface & Context Menu.

Renders the full-screen desktop background (solid colour or wallpaper image
with fill/fit/stretch/center/tile scaling), watches settings.json for live
wallpaper updates, closes open shell popups on desktop click, and provides
a right-click context menu.

X11/Openbox notes:
  • Uses _NET_WM_WINDOW_TYPE_DESKTOP (without Qt.WindowType.Tool) plus
    _NET_WM_STATE_BELOW / STICKY / SKIP_TASKBAR / SKIP_PAGER applied both
    before and after mapping so Openbox keeps this window strictly in the
    Desktop layer below the Dock taskbar and all normal windows.
  • Never accepts focus so clicking empty desktop does not fight the WM
    stacking order or raise the desktop over the taskbar.
"""

from __future__ import annotations

import os
from pathlib import Path
import subprocess
import sys

from PyQt6.QtCore import QFileSystemWatcher, QPoint, Qt, QTimer
from PyQt6.QtGui import QActionGroup, QColor, QGuiApplication, QPainter, QPixmap
from PyQt6.QtWidgets import QApplication, QFileDialog, QMenu, QWidget

from config import CONFIG_DIR, SETTINGS_FILE, settings

_DESKTOP_WINDOW_TYPE = "_NET_WM_WINDOW_TYPE_DESKTOP"
_DESKTOP_WM_STATES = (
    "_NET_WM_STATE_BELOW",
    "_NET_WM_STATE_STICKY",
    "_NET_WM_STATE_SKIP_TASKBAR",
    "_NET_WM_STATE_SKIP_PAGER",
)
_WALLPAPER_MODES = (
    ("fill", "Fill (crop)"),
    ("fit", "Fit"),
    ("stretch", "Stretch"),
    ("center", "Center"),
    ("tile", "Tile"),
)
_DE_DIR = Path(__file__).resolve().parent


def _spawn(cmd: list[str]) -> None:
    """Launch an external app or helper without blocking the DE session."""
    try:
        subprocess.Popen(
            cmd,
            start_new_session=True,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
    except OSError:
        pass


class DesktopWindow(QWidget):
    """Full-screen desktop background window with wallpaper and context menu."""

    def __init__(
        self,
        ewmh=None,
        on_desktop_click=None,
        on_lock=None,
        parent=None,
    ):
        super().__init__(parent)
        self._ewmh = ewmh
        self._on_desktop_click = on_desktop_click
        self._on_lock = on_lock
        self._screen_conn_target = None

        self._raw_wallpaper_path = ""
        self._raw_wallpaper_mtime: float | None = None
        self._raw_pixmap = QPixmap()
        self._cached_pixmap = QPixmap()
        self._cached_key: tuple[str, str, int, int, float] | None = None

        self.setObjectName("DesktopWindow")
        self.setWindowFlags(
            Qt.WindowType.FramelessWindowHint
            | Qt.WindowType.WindowStaysOnBottomHint
            | Qt.WindowType.WindowDoesNotAcceptFocus
        )
        self.setAttribute(Qt.WidgetAttribute.WA_ShowWithoutActivating, True)
        self.setAttribute(Qt.WidgetAttribute.WA_X11NetWmWindowTypeDesktop, True)
        self.setFocusPolicy(Qt.FocusPolicy.NoFocus)

        self._bind_screen_signals()
        self._fit_to_screen()
        self._setup_settings_watcher()
        self.reload_settings()

    # -- screen geometry ----------------------------------------------------

    def _bind_screen_signals(self):
        app = QApplication.instance()
        if app is not None:
            app.primaryScreenChanged.connect(self._on_primary_screen_changed)
        self._connect_screen(QApplication.primaryScreen())

    def _connect_screen(self, screen):
        if self._screen_conn_target is screen:
            return
        if self._screen_conn_target is not None:
            try:
                self._screen_conn_target.geometryChanged.disconnect(self._fit_to_screen)
            except (TypeError, RuntimeError):
                pass
        self._screen_conn_target = screen
        if screen is not None:
            screen.geometryChanged.connect(self._fit_to_screen)

    def _on_primary_screen_changed(self, screen):
        self._connect_screen(screen)
        self._fit_to_screen()

    def _fit_to_screen(self, _geo=None):
        screen = QApplication.primaryScreen()
        if screen is not None:
            self.setGeometry(screen.geometry())
        else:
            self.resize(1920, 1080)
        self._cached_key = None
        self.update()
        if self.isVisible():
            self._keep_behind()

    # -- EWMH desktop layer enforcement -------------------------------------

    def _get_wid(self) -> int:
        try:
            return int(self.winId())
        except Exception:
            return 0

    def _apply_desktop_hints(self, send_message: bool = False):
        """Force _NET_WM_WINDOW_TYPE_DESKTOP and bottom/sticky/skip states."""
        if not self._ewmh:
            return
        wid = self._get_wid()
        if not wid:
            return
        if not send_message:
            QGuiApplication.sync()
        self._ewmh.set_window_type(wid, _DESKTOP_WINDOW_TYPE)
        self._ewmh.add_wm_state(wid, _DESKTOP_WM_STATES, send_message=send_message)
        self._ewmh.lower_window(wid)

    def _keep_behind(self):
        """Ensure this window stays at the very bottom of the stack."""
        self.lower()
        if self._ewmh:
            wid = self._get_wid()
            if wid:
                self._ewmh.lower_window(wid)

    def show(self):
        self._apply_desktop_hints(send_message=False)
        super().show()

    def showEvent(self, event):
        super().showEvent(event)
        self._apply_desktop_hints(send_message=False)
        QTimer.singleShot(0, lambda: self._apply_desktop_hints(send_message=True))
        QTimer.singleShot(100, self._keep_behind)

    # -- settings watcher & wallpaper rendering -----------------------------

    def _setup_settings_watcher(self):
        self._watcher = QFileSystemWatcher(self)
        self._reload_timer = QTimer(self)
        self._reload_timer.setSingleShot(True)
        self._reload_timer.setInterval(120)
        self._reload_timer.timeout.connect(self.reload_settings)

        self._watcher.fileChanged.connect(self._schedule_reload)
        self._watcher.directoryChanged.connect(self._schedule_reload)
        self._sync_watched_paths()

    def _sync_watched_paths(self):
        watched_dirs = set(self._watcher.directories())
        watched_files = set(self._watcher.files())

        cfg_dir = str(CONFIG_DIR)
        if CONFIG_DIR.is_dir() and cfg_dir not in watched_dirs:
            self._watcher.addPath(cfg_dir)

        settings_path = str(SETTINGS_FILE)
        if SETTINGS_FILE.is_file() and settings_path not in watched_files:
            self._watcher.addPath(settings_path)

    def _schedule_reload(self, _path: str = ""):
        self._sync_watched_paths()
        self._reload_timer.start()

    def reload_settings(self):
        """Reload config.settings from disk and repaint wallpaper."""
        settings.load()
        self._sync_watched_paths()
        self._load_wallpaper_source()
        self._cached_key = None
        self.update()

    def _load_wallpaper_source(self):
        wp = str(settings.get("wallpaper") or "").strip()
        if not wp or not os.path.isfile(wp):
            self._raw_wallpaper_path = ""
            self._raw_wallpaper_mtime = None
            self._raw_pixmap = QPixmap()
            return

        try:
            mtime = os.path.getmtime(wp)
        except OSError:
            mtime = None

        if wp == self._raw_wallpaper_path and mtime == self._raw_wallpaper_mtime and not self._raw_pixmap.isNull():
            return

        pm = QPixmap(wp)
        if pm.isNull():
            self._raw_wallpaper_path = ""
            self._raw_wallpaper_mtime = None
            self._raw_pixmap = QPixmap()
            return

        self._raw_wallpaper_path = wp
        self._raw_wallpaper_mtime = mtime
        self._raw_pixmap = pm

    def _scaled_wallpaper(self) -> QPixmap:
        w, h = self.width(), self.height()
        if w <= 0 or h <= 0 or self._raw_pixmap.isNull():
            return QPixmap()

        mode = str(settings.get("wallpaper_mode") or "fill").lower()
        dpr = float(self.devicePixelRatioF() or 1.0)
        key = (self._raw_wallpaper_path, mode, w, h, dpr)
        if key == self._cached_key and not self._cached_pixmap.isNull():
            return self._cached_pixmap

        target_w = max(1, int(round(w * dpr)))
        target_h = max(1, int(round(h * dpr)))

        if mode == "stretch":
            pix = self._raw_pixmap.scaled(
                target_w,
                target_h,
                Qt.AspectRatioMode.IgnoreAspectRatio,
                Qt.TransformationMode.SmoothTransformation,
            )
        elif mode == "fit":
            pix = self._raw_pixmap.scaled(
                target_w,
                target_h,
                Qt.AspectRatioMode.KeepAspectRatio,
                Qt.TransformationMode.SmoothTransformation,
            )
        elif mode == "center":
            pix = self._raw_pixmap
        elif mode == "tile":
            pix = self._raw_pixmap
        else:
            # Default: "fill" (centre-cropped)
            scaled = self._raw_pixmap.scaled(
                target_w,
                target_h,
                Qt.AspectRatioMode.KeepAspectRatioByExpanding,
                Qt.TransformationMode.SmoothTransformation,
            )
            x_off = max(0, (scaled.width() - target_w) // 2)
            y_off = max(0, (scaled.height() - target_h) // 2)
            pix = scaled.copy(x_off, y_off, target_w, target_h)

        if mode in ("fill", "fit", "stretch"):
            pix.setDevicePixelRatio(dpr)

        self._cached_pixmap = pix
        self._cached_key = key
        return pix

    def paintEvent(self, _event):
        painter = QPainter(self)
        bg = QColor(str(settings.get("desktop_bg") or "#181825"))
        painter.fillRect(self.rect(), bg)

        pix = self._scaled_wallpaper()
        if pix.isNull():
            painter.end()
            return

        mode = str(settings.get("wallpaper_mode") or "fill").lower()
        if mode == "tile":
            painter.drawTiledPixmap(self.rect(), pix)
        elif mode in ("fit", "center"):
            draw_w = pix.width() / pix.devicePixelRatio()
            draw_h = pix.height() / pix.devicePixelRatio()
            x = int(round((self.width() - draw_w) / 2))
            y = int(round((self.height() - draw_h) / 2))
            painter.drawPixmap(x, y, pix)
        else:
            painter.drawPixmap(0, 0, pix)
        painter.end()

    def resizeEvent(self, event):
        super().resizeEvent(event)
        self._cached_key = None

    # -- mouse interactions & context menu ----------------------------------

    def mousePressEvent(self, event):
        if self._on_desktop_click is not None:
            self._on_desktop_click()
        self._keep_behind()

        if event.button() == Qt.MouseButton.RightButton:
            self._show_context_menu(event.globalPosition().toPoint())
            event.accept()
            return
        event.accept()

    def _menu_stylesheet(self) -> str:
        return f"""
            QMenu {{
                background: {settings['startmenu_bg']};
                color: {settings['startmenu_fg']};
                border: 1px solid {settings['startmenu_hover']};
                border-radius: 6px;
                padding: 4px;
                font-size: {settings['font_size']}px;
            }}
            QMenu::item {{
                padding: 6px 20px 6px 12px;
                border-radius: 4px;
            }}
            QMenu::item:selected {{
                background: {settings['startmenu_hover']};
            }}
            QMenu::item:disabled {{
                color: #6c7086;
            }}
            QMenu::separator {{
                height: 1px;
                background: {settings['startmenu_hover']};
                margin: 4px 6px;
            }}
        """

    def _show_context_menu(self, global_pos: QPoint):
        menu = QMenu(self)
        menu.setStyleSheet(self._menu_stylesheet())

        act_terminal = menu.addAction("Open Terminal")
        act_terminal.triggered.connect(lambda: _spawn(["lxterminal"]))

        act_files = menu.addAction("Open Files")
        act_files.triggered.connect(
            lambda: _spawn([sys.executable, str(_DE_DIR / "filemanager.py")])
        )

        act_refresh = menu.addAction("Refresh Desktop")
        act_refresh.triggered.connect(self.reload_settings)

        menu.addSeparator()

        act_wp = menu.addAction("Change Wallpaper…")
        act_wp.triggered.connect(self._choose_wallpaper)

        mode_menu = menu.addMenu("Wallpaper Mode")
        mode_menu.setStyleSheet(self._menu_stylesheet())
        mode_group = QActionGroup(mode_menu)
        mode_group.setExclusive(True)
        current_mode = str(settings.get("wallpaper_mode") or "fill").lower()
        for mode_id, label in _WALLPAPER_MODES:
            act = mode_menu.addAction(label)
            act.setCheckable(True)
            act.setChecked(mode_id == current_mode)
            act.triggered.connect(lambda _checked=False, m=mode_id: self._set_wallpaper_mode(m))
            mode_group.addAction(act)

        act_clear_wp = menu.addAction("Clear Wallpaper")
        act_clear_wp.setEnabled(bool(str(settings.get("wallpaper") or "").strip()))
        act_clear_wp.triggered.connect(self._clear_wallpaper)

        menu.addSeparator()

        act_display = menu.addAction("Display Settings…")
        act_display.triggered.connect(
            lambda: _spawn([sys.executable, str(_DE_DIR / "settings.py"), "--tab", "display"])
        )

        act_appearance = menu.addAction("Appearance Settings…")
        act_appearance.triggered.connect(
            lambda: _spawn([sys.executable, str(_DE_DIR / "settings.py"), "--tab", "appearance"])
        )

        act_settings = menu.addAction("Settings…")
        act_settings.triggered.connect(
            lambda: _spawn([sys.executable, str(_DE_DIR / "settings.py")])
        )

        if self._on_lock is not None:
            menu.addSeparator()
            act_lock = menu.addAction("Lock Screen")
            act_lock.triggered.connect(self._on_lock)

        menu.exec(global_pos)
        self._keep_behind()

    def _choose_wallpaper(self):
        path, _ = QFileDialog.getOpenFileName(
            None,
            "Choose Wallpaper",
            os.path.expanduser("~"),
            "Images (*.png *.jpg *.jpeg *.bmp *.webp *.svg)",
        )
        if path:
            settings["wallpaper"] = path
            settings.save()
            self.reload_settings()

    def _set_wallpaper_mode(self, mode: str):
        settings["wallpaper_mode"] = mode
        settings.save()
        self._cached_key = None
        self.update()

    def _clear_wallpaper(self):
        settings["wallpaper"] = ""
        settings.save()
        self.reload_settings()
