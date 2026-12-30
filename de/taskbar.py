"""
Coustom OS — Taskbar.

A bottom-anchored panel providing:
  • Start button (left)       — toggles the start menu
  • Window list (centre)      — one button per open window (EWMH)
  • System tray area (right)  — clock, optional battery indicator
"""

import json
import shutil
import subprocess
import time

from PyQt6.QtCore import Qt, QTimer, QSize
from PyQt6.QtGui import QFont, QColor, QGuiApplication, QPainter, QIcon
from PyQt6.QtWidgets import (
    QWidget, QHBoxLayout, QVBoxLayout, QPushButton, QLabel, QSizePolicy,
    QApplication, QSpacerItem, QFrame,
)

from config import settings
from icons import make_start_icon
from tray import (
    CalendarPopup, NetworkPopup, NetworkStatus, StatusWorker,
    VolumePopup, VolumeStatus,
    make_battery_icon, make_network_icon, make_volume_icon,
)

# ---------------------------------------------------------------------------
# Try to import python-xlib for EWMH window tracking.  If unavailable
# (e.g. during development on a non-X11 machine) we degrade gracefully.
# ---------------------------------------------------------------------------
try:
    from Xlib import X, display as xdisplay
    from Xlib.protocol.event import ClientMessage
    HAS_XLIB = True
except ImportError:
    HAS_XLIB = False


# ---------------------------------------------------------------------------
# EWMH constants & helpers
# ---------------------------------------------------------------------------
_NET_WM_STATE_REMOVE = 0
_NET_WM_STATE_ADD = 1
_NET_WM_STATE_TOGGLE = 2

NORMAL_WINDOW_TYPE = "_NET_WM_WINDOW_TYPE_NORMAL"
_DOCK_WINDOW_TYPE = "_NET_WM_WINDOW_TYPE_DOCK"
_DOCK_WM_STATES = (
    "_NET_WM_STATE_ABOVE",
    "_NET_WM_STATE_STICKY",
    "_NET_WM_STATE_SKIP_TASKBAR",
    "_NET_WM_STATE_SKIP_PAGER",
)
NON_TASKBAR_WINDOW_TYPES = frozenset({
    "_NET_WM_WINDOW_TYPE_DOCK",
    "_NET_WM_WINDOW_TYPE_DESKTOP",
    "_NET_WM_WINDOW_TYPE_POPUP_MENU",
    "_NET_WM_WINDOW_TYPE_MENU",
    "_NET_WM_WINDOW_TYPE_UTILITY",
    "_NET_WM_WINDOW_TYPE_SPLASH",
    "_NET_WM_WINDOW_TYPE_TOOLTIP",
    "_NET_WM_WINDOW_TYPE_NOTIFICATION",
})


class EWMHHelper:
    """Thin wrapper around python-xlib for EWMH window queries and hints."""

    def __init__(self):
        self.dpy = xdisplay.Display()
        self.root = self.dpy.screen().root
        self._atoms: dict = {}

    def atom(self, name: str):
        if name not in self._atoms:
            self._atoms[name] = self.dpy.intern_atom(name)
        return self._atoms[name]

    def get_client_list(self) -> list:
        """Return list of window IDs from _NET_CLIENT_LIST."""
        prop = self.root.get_full_property(self.atom("_NET_CLIENT_LIST"), X.AnyPropertyType)
        if prop is None:
            return []
        return list(prop.value)

    def get_active_window(self) -> int:
        prop = self.root.get_full_property(self.atom("_NET_ACTIVE_WINDOW"), X.AnyPropertyType)
        if prop is None:
            return 0
        return prop.value[0] if len(prop.value) else 0

    def get_window_name(self, wid: int) -> str:
        try:
            w = self.dpy.create_resource_object("window", wid)
            prop = w.get_full_property(self.atom("_NET_WM_NAME"), X.AnyPropertyType)
            if prop:
                return prop.value.decode("utf-8", errors="replace") if isinstance(prop.value, bytes) else str(prop.value)
            prop = w.get_full_property(self.atom("WM_NAME"), X.AnyPropertyType)
            if prop:
                return prop.value.decode("utf-8", errors="replace") if isinstance(prop.value, bytes) else str(prop.value)
        except Exception:
            pass
        return "(unknown)"

    def activate_window(self, wid: int):
        """Send _NET_ACTIVE_WINDOW client message to bring *wid* to front."""
        try:
            data = [2, int(time.time()), 0, 0, 0]
            ev = ClientMessage(
                window=wid,
                client_type=self.atom("_NET_ACTIVE_WINDOW"),
                data=(32, data),
            )
            self.root.send_event(ev, event_mask=X.SubstructureNotifyMask | X.SubstructureRedirectMask)
            self.dpy.flush()
        except Exception:
            pass

    def set_strut(self, wid: int, height: int, x: int = 0, width: int | None = None):
        """Reserve space at the bottom of the screen via _NET_WM_STRUT_PARTIAL."""
        try:
            w = self.dpy.create_resource_object("window", wid)
            screen_w = self.dpy.screen().width_in_pixels
            start_x = max(0, x)
            end_x = max(start_x, (x + width - 1) if width is not None else (screen_w - 1))
            # strut: left, right, top, bottom, left_y1, left_y2, right_y1, right_y2,
            #        top_x1, top_x2, bottom_x1, bottom_x2
            strut = [0, 0, 0, height, 0, 0, 0, 0, 0, 0, start_x, end_x]
            w.change_property(self.atom("_NET_WM_STRUT_PARTIAL"), self.atom("CARDINAL"), 32, strut)
            w.change_property(self.atom("_NET_WM_STRUT"), self.atom("CARDINAL"), 32, [0, 0, 0, height])
            self.dpy.flush()
        except Exception:
            pass

    def lower_window(self, wid: int):
        """Lower *wid* to the bottom of the X11 stacking order."""
        try:
            w = self.dpy.create_resource_object("window", wid)
            w.configure(stack_mode=X.Below)
            self.dpy.flush()
        except Exception:
            pass

    def _get_atom_list_property(self, wid: int, prop_name: str) -> list[int]:
        """Return atom IDs stored in an ATOM-list property on *wid*."""
        try:
            w = self.dpy.create_resource_object("window", wid)
            prop = w.get_full_property(self.atom(prop_name), X.AnyPropertyType)
            if prop is None or prop.value is None:
                return []
            return list(prop.value)
        except Exception:
            return []

    def get_wm_state(self, wid: int) -> list[int]:
        """Return atom IDs from _NET_WM_STATE on *wid*."""
        return self._get_atom_list_property(wid, "_NET_WM_STATE")

    def get_window_types(self, wid: int) -> list[int]:
        """Return atom IDs from _NET_WM_WINDOW_TYPE on *wid*."""
        return self._get_atom_list_property(wid, "_NET_WM_WINDOW_TYPE")

    def set_window_type(self, wid: int, type_name: str):
        """Set _NET_WM_WINDOW_TYPE on *wid* to a single EWMH window type atom."""
        try:
            w = self.dpy.create_resource_object("window", wid)
            w.change_property(
                self.atom("_NET_WM_WINDOW_TYPE"),
                self.atom("ATOM"),
                32,
                [self.atom(type_name)],
            )
            self.dpy.flush()
        except Exception:
            pass

    def add_wm_state(self, wid: int, state_names: list[str] | tuple[str, ...], send_message: bool = True):
        """Add EWMH _NET_WM_STATE atoms to *wid*.

        Use ``send_message=False`` before mapping to set the initial property
        while preserving existing state atoms (e.g. ``_NET_WM_STATE_ABOVE``),
        and ``send_message=True`` after mapping so EWMH-compliant window
        managers such as Openbox apply the change.
        """
        if not state_names:
            return
        try:
            atoms = [self.atom(name) for name in state_names]
            if not send_message:
                w = self.dpy.create_resource_object("window", wid)
                merged = self.get_wm_state(wid)
                for a in atoms:
                    if a not in merged:
                        merged.append(a)
                w.change_property(self.atom("_NET_WM_STATE"), self.atom("ATOM"), 32, merged)
            else:
                for i in range(0, len(atoms), 2):
                    atom1 = atoms[i]
                    atom2 = atoms[i + 1] if i + 1 < len(atoms) else 0
                    ev = ClientMessage(
                        window=wid,
                        client_type=self.atom("_NET_WM_STATE"),
                        data=(32, [_NET_WM_STATE_ADD, atom1, atom2, 1, 0]),
                    )
                    self.root.send_event(
                        ev,
                        event_mask=X.SubstructureNotifyMask | X.SubstructureRedirectMask,
                    )
            self.dpy.flush()
        except Exception:
            pass

    def should_show_in_taskbar(self, wid: int) -> bool:
        """Return True if *wid* should appear in the taskbar window list.

        Excludes windows with _NET_WM_STATE_SKIP_TASKBAR or whose effective
        _NET_WM_WINDOW_TYPE is non-normal (dock, desktop, popup_menu, menu,
        utility, splash, tooltip, notification).
        """
        skip_atom = self.atom("_NET_WM_STATE_SKIP_TASKBAR")
        if skip_atom in self.get_wm_state(wid):
            return False

        normal_atom = self.atom(NORMAL_WINDOW_TYPE)
        excluded_atoms = {self.atom(name) for name in NON_TASKBAR_WINDOW_TYPES}
        for wtype in self.get_window_types(wid):
            if wtype in excluded_atoms:
                return False
            if wtype == normal_atom:
                return True
        return True


# ---------------------------------------------------------------------------
# Window button (one per open window in the task list)
# ---------------------------------------------------------------------------
class WindowButton(QPushButton):
    """Button representing a single open window in the taskbar."""

    def __init__(self, wid: int, title: str, is_active: bool, ewmh: "EWMHHelper", parent=None):
        super().__init__(parent)
        self.wid = wid
        self.ewmh = ewmh
        self.setFixedHeight(settings["taskbar_height"] - 8)
        self.setMaximumWidth(200)
        self.setSizePolicy(QSizePolicy.Policy.Preferred, QSizePolicy.Policy.Fixed)

        display_title = title if len(title) <= 24 else title[:21] + "…"
        self.setText(display_title)
        self.setToolTip(title)

        bg = settings["taskbar_active"] if is_active else settings["taskbar_bg"]
        self.setStyleSheet(f"""
            QPushButton {{
                background: {bg};
                color: {settings['taskbar_fg']};
                border: none;
                border-radius: {settings['border_radius']}px;
                padding: 0 10px;
                font-size: {settings['font_size'] - 1}px;
                text-align: left;
            }}
            QPushButton:hover {{
                background: {settings['taskbar_hover']};
            }}
        """)
        self.clicked.connect(self._on_click)

    def _on_click(self):
        self.ewmh.activate_window(self.wid)


# ---------------------------------------------------------------------------
# Taskbar widget
# ---------------------------------------------------------------------------
class Taskbar(QWidget):
    """The main taskbar panel anchored to the bottom of the screen."""

    def __init__(self, start_menu_toggle_callback=None, start_menu_close_callback=None, parent=None):
        super().__init__(parent)
        self._start_menu_toggle = start_menu_toggle_callback
        self._start_menu_close = start_menu_close_callback
        self._ewmh = EWMHHelper() if HAS_XLIB else None
        self._worker = StatusWorker(self)
        self._worker.volume_updated.connect(self._on_volume_updated)
        self._worker.network_updated.connect(self._on_network_updated)
        self._volume_status = VolumeStatus(available=False, detail="Checking audio...")
        self._network_status = NetworkStatus(available=False, detail="Checking network...")

        self._screen_conn_target = None
        self._setup_window()
        self._bind_screen_signals()
        self._build_ui()
        self._build_popups()
        self._start_timers()
        self._worker.refresh_volume()
        self._worker.refresh_network()

    # -- window setup -------------------------------------------------------

    def _setup_window(self):
        # Do NOT combine Qt.WindowType.Tool with WA_X11NetWmWindowTypeDock:
        # Qt6 XCB can emit UTILITY/transient hints that let Openbox lower the
        # taskbar behind the fullscreen desktop window when the desktop is clicked.
        self.setWindowFlags(
            Qt.WindowType.FramelessWindowHint
            | Qt.WindowType.WindowStaysOnTopHint
            | Qt.WindowType.WindowDoesNotAcceptFocus
        )
        self.setAttribute(Qt.WidgetAttribute.WA_ShowWithoutActivating, True)
        self.setAttribute(Qt.WidgetAttribute.WA_X11NetWmWindowTypeDock, True)
        self.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        self.setFixedHeight(settings["taskbar_height"])

        screen = QApplication.primaryScreen()
        geo = screen.geometry() if screen else None
        if geo:
            h = settings["taskbar_height"]
            self.setGeometry(geo.x(), geo.y() + geo.height() - h, geo.width(), h)
        else:
            self.resize(1920, settings["taskbar_height"])

        self.setStyleSheet(f"background: {settings['taskbar_bg']};")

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
                self._screen_conn_target.geometryChanged.disconnect(self._position_at_bottom)
            except (TypeError, RuntimeError):
                pass
        self._screen_conn_target = screen
        if screen is not None:
            screen.geometryChanged.connect(self._position_at_bottom)

    def _on_primary_screen_changed(self, screen):
        self._connect_screen(screen)
        self._position_at_bottom()

    def _apply_dock_hints(self, send_message: bool = False):
        """Force _NET_WM_WINDOW_TYPE_DOCK and sticky/above/skip states."""
        if not self._ewmh:
            return
        try:
            wid = int(self.winId())
        except Exception:
            return
        if not wid:
            return
        if not send_message:
            QGuiApplication.sync()
        self._ewmh.set_window_type(wid, _DOCK_WINDOW_TYPE)
        self._ewmh.add_wm_state(wid, _DOCK_WM_STATES, send_message=send_message)

    def _position_at_bottom(self, _geo=None):
        """Place the taskbar at the very bottom of the primary screen."""
        screen = QApplication.primaryScreen()
        if screen is None:
            return
        geo = screen.geometry()
        h = settings["taskbar_height"]
        self.setGeometry(geo.x(), geo.y() + geo.height() - h, geo.width(), h)

        # Re-assert dock hints, stacking order, and strut reservation.
        if self._ewmh and self.winId():
            wid = int(self.winId())
            self._apply_dock_hints(send_message=True)
            self._ewmh.set_strut(wid, h, x=geo.x(), width=geo.width())
        self.raise_()

    # -- UI -----------------------------------------------------------------

    def _build_ui(self):
        layout = QHBoxLayout(self)
        layout.setContentsMargins(4, 2, 8, 2)
        layout.setSpacing(4)

        # Start button
        self.start_btn = QPushButton(" Start")
        self.start_btn.setIcon(make_start_icon("#11111b", 14))
        self.start_btn.setIconSize(QSize(14, 14))
        self.start_btn.setFixedSize(84, settings["taskbar_height"] - 6)
        self.start_btn.setStyleSheet(f"""
            QPushButton {{
                background: {settings['taskbar_accent']};
                color: #11111b;
                border: none;
                border-radius: {settings['border_radius']}px;
                font-weight: bold;
                font-size: {settings['font_size']}px;
            }}
            QPushButton:hover {{
                background: #a6c8ff;
            }}
            QPushButton:pressed {{
                background: #7ba3e0;
            }}
        """)
        self.start_btn.clicked.connect(self._on_start_clicked)
        layout.addWidget(self.start_btn)

        # Separator
        sep = QFrame()
        sep.setFrameShape(QFrame.Shape.VLine)
        sep.setStyleSheet(f"color: {settings['taskbar_hover']};")
        layout.addWidget(sep)

        # Window list area — dynamically populated
        self.window_list_widget = QWidget()
        self.window_list_layout = QHBoxLayout(self.window_list_widget)
        self.window_list_layout.setContentsMargins(0, 0, 0, 0)
        self.window_list_layout.setSpacing(3)
        layout.addWidget(self.window_list_widget, stretch=1)

        # Right side: system tray / status area
        tray_btn_style = f"""
            QPushButton {{
                background: transparent;
                color: {settings['taskbar_fg']};
                border: none;
                border-radius: {settings['border_radius']}px;
                padding: 0 8px;
                font-size: {settings['font_size'] - 1}px;
            }}
            QPushButton:hover {{
                background: {settings['taskbar_hover']};
            }}
            QPushButton:pressed {{
                background: {settings['taskbar_active']};
            }}
        """
        btn_h = settings["taskbar_height"] - 6

        tray = QHBoxLayout()
        tray.setContentsMargins(0, 0, 0, 0)
        tray.setSpacing(4)

        # Separator before status area
        tray_sep = QFrame()
        tray_sep.setFrameShape(QFrame.Shape.VLine)
        tray_sep.setStyleSheet(f"color: {settings['taskbar_hover']};")
        tray.addWidget(tray_sep)

        # Network quick-status button
        self.network_btn = QPushButton("...")
        self.network_btn.setFixedHeight(btn_h)
        self.network_btn.setIconSize(QSize(16, 16))
        self.network_btn.setIcon(make_network_icon(False, "", False))
        self.network_btn.setCursor(Qt.CursorShape.PointingHandCursor)
        self.network_btn.setStyleSheet(tray_btn_style)
        self.network_btn.setToolTip("Network: checking...")
        self.network_btn.clicked.connect(self._on_network_clicked)
        tray.addWidget(self.network_btn)

        # Volume quick-control button
        self.volume_btn = QPushButton("--")
        self.volume_btn.setFixedHeight(btn_h)
        self.volume_btn.setIconSize(QSize(16, 16))
        self.volume_btn.setIcon(make_volume_icon(0, False, False))
        self.volume_btn.setCursor(Qt.CursorShape.PointingHandCursor)
        self.volume_btn.setStyleSheet(tray_btn_style)
        self.volume_btn.setToolTip("Volume: checking...")
        self.volume_btn.clicked.connect(self._on_volume_clicked)
        tray.addWidget(self.volume_btn)

        # Battery indicator (best-effort, crisp QPainter icon)
        self.battery_widget = QWidget()
        bat_layout = QHBoxLayout(self.battery_widget)
        bat_layout.setContentsMargins(4, 0, 4, 0)
        bat_layout.setSpacing(4)
        self.battery_icon_label = QLabel()
        self.battery_icon_label.setFixedSize(16, 16)
        self.battery_label = QLabel()
        self.battery_label.setStyleSheet(f"color: {settings['taskbar_fg']}; font-size: {settings['font_size'] - 1}px;")
        bat_layout.addWidget(self.battery_icon_label)
        bat_layout.addWidget(self.battery_label)
        self._update_battery()
        tray.addWidget(self.battery_widget)

        # Live Clock button (time + date)
        self.clock_btn = QPushButton()
        self.clock_btn.setFixedHeight(btn_h)
        self.clock_btn.setMinimumWidth(82)
        self.clock_btn.setCursor(Qt.CursorShape.PointingHandCursor)
        self.clock_btn.setStyleSheet(tray_btn_style)

        clock_layout = QVBoxLayout(self.clock_btn)
        clock_layout.setContentsMargins(6, 1, 6, 1)
        clock_layout.setSpacing(0)

        self.clock_label = QLabel()
        self.clock_label.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.clock_label.setAttribute(Qt.WidgetAttribute.WA_TransparentForMouseEvents)
        self.clock_label.setStyleSheet(
            f"background: transparent; color: {settings['taskbar_fg']}; "
            f"font-size: {settings['font_size']}px; font-weight: bold;"
        )
        self.clock_date_label = QLabel()
        self.clock_date_label.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.clock_date_label.setAttribute(Qt.WidgetAttribute.WA_TransparentForMouseEvents)
        self.clock_date_label.setStyleSheet(
            f"background: transparent; color: #a6adc8; "
            f"font-size: {max(8, settings['font_size'] - 2)}px;"
        )
        clock_layout.addWidget(self.clock_label)
        clock_layout.addWidget(self.clock_date_label)
        self._update_clock()
        self.clock_btn.clicked.connect(self._on_clock_clicked)
        tray.addWidget(self.clock_btn)

        layout.addLayout(tray)

    def _build_popups(self):
        self.calendar_popup = CalendarPopup(ewmh=self._ewmh)
        self.volume_popup = VolumePopup(
            on_volume_change=lambda pct: self._worker.set_volume(pct, control=self._volume_status.control),
            on_mute_toggle=lambda: self._worker.toggle_mute(control=self._volume_status.control),
            on_refresh=self._worker.refresh_volume,
            ewmh=self._ewmh,
        )
        self.network_popup = NetworkPopup(
            on_wifi_toggle=self._worker.set_wifi,
            on_refresh=self._worker.refresh_network,
            ewmh=self._ewmh,
        )
        self._tray_popups = (self.calendar_popup, self.volume_popup, self.network_popup)

    def close_tray_popups(self, except_popup=None):
        """Hide all taskbar status popups except *except_popup*."""
        for popup in self._tray_popups:
            if popup is not except_popup and popup.isVisible():
                popup.hide()

    def close_all_popups(self, except_popup=None):
        """Hide all status popups and ask Session to close StartMenu."""
        self.close_tray_popups(except_popup=except_popup)
        if self._start_menu_close:
            self._start_menu_close()

    def _toggle_popup(self, popup, anchor_widget: QWidget, align_right_to_screen: bool = False):
        if popup.isVisible():
            popup.hide()
            return
        self.close_all_popups(except_popup=popup)
        taskbar_top_y = self.mapToGlobal(self.rect().topLeft()).y()
        popup.show_anchored(
            anchor_widget,
            align_right_to_screen=align_right_to_screen,
            taskbar_top_y=taskbar_top_y,
        )

    # -- timers -------------------------------------------------------------

    def _start_timers(self):
        # Clock: update every 10 seconds (only repaints when text changes)
        self._clock_timer = QTimer(self)
        self._clock_timer.timeout.connect(self._update_clock)
        self._clock_timer.start(10_000)

        # Window list: poll every 500ms
        self._wl_timer = QTimer(self)
        self._wl_timer.timeout.connect(self._refresh_window_list)
        self._wl_timer.start(500)

        # Battery: update every 60 seconds
        self._bat_timer = QTimer(self)
        self._bat_timer.timeout.connect(self._update_battery)
        self._bat_timer.start(60_000)

        # Volume & Network: poll every 10 seconds (non-blocking background threads)
        self._status_timer = QTimer(self)
        self._status_timer.timeout.connect(self._poll_status)
        self._status_timer.start(10_000)

    def _poll_status(self):
        self._worker.refresh_volume()
        self._worker.refresh_network()

    # -- callbacks ----------------------------------------------------------

    def _on_start_clicked(self):
        if self._start_menu_toggle:
            self._start_menu_toggle()

    def _on_clock_clicked(self):
        self._toggle_popup(self.calendar_popup, self.clock_btn, align_right_to_screen=True)

    def _on_volume_clicked(self):
        self._toggle_popup(self.volume_popup, self.volume_btn)

    def _on_network_clicked(self):
        self._toggle_popup(self.network_popup, self.network_btn)

    def _update_clock(self):
        time_str = time.strftime("%H:%M")
        date_str = time.strftime("%a %d %b")
        if self.clock_label.text() != time_str:
            self.clock_label.setText(time_str)
        if self.clock_date_label.text() != date_str:
            self.clock_date_label.setText(date_str)
        self.clock_btn.setToolTip(time.strftime("%A, %B %d, %Y"))

    def _on_volume_updated(self, status: VolumeStatus):
        self._volume_status = status
        self.volume_btn.setIcon(make_volume_icon(status.percent, status.muted, status.available))
        if not status.available:
            self.volume_btn.setText("--")
            self.volume_btn.setToolTip(f"Volume: {status.detail or 'unavailable'}")
        elif status.muted:
            self.volume_btn.setText("Muted")
            self.volume_btn.setToolTip(f"Volume: Muted ({status.percent}%, {status.control})")
        else:
            self.volume_btn.setText(f"{status.percent}%")
            self.volume_btn.setToolTip(f"Volume: {status.percent}% ({status.control})")
        self.volume_popup.update_status(status)

    def _on_network_updated(self, status: NetworkStatus):
        self._network_status = status
        self.network_btn.setIcon(
            make_network_icon(status.connected, status.conn_type, status.available)
        )
        if not status.available:
            self.network_btn.setText("N/A")
            self.network_btn.setToolTip(f"Network: {status.detail or 'unavailable'}")
        elif status.connected:
            if status.conn_type == "wifi":
                self.network_btn.setText("Wi-Fi")
            elif status.conn_type == "ethernet":
                self.network_btn.setText("LAN")
            else:
                self.network_btn.setText("Online")
            self.network_btn.setToolTip(f"Connected: {status.detail}")
        else:
            self.network_btn.setText("Offline")
            wifi_note = " (Wi-Fi on)" if status.wifi_available and status.wifi_enabled else (
                " (Wi-Fi off)" if status.wifi_available else ""
            )
            self.network_btn.setToolTip(f"Disconnected{wifi_note}")
        self.network_popup.update_status(status)

    def _update_battery(self):
        pct = None
        charging = False
        exe = shutil.which("coustom-status")
        if exe:
            try:
                raw = subprocess.check_output(
                    [exe, "battery", "--json"],
                    text=True,
                    stderr=subprocess.DEVNULL,
                    timeout=1.5,
                )
                data = json.loads(raw)
                if isinstance(data, dict):
                    if not data.get("present"):
                        self.battery_widget.hide()
                        return
                    pct = max(0, min(100, int(data.get("percent", 0))))
                    charging = bool(data.get("charging", False))
            except Exception:
                pct = None

        if pct is None:
            bat_path = "/sys/class/power_supply/BAT0/capacity"
            status_path = "/sys/class/power_supply/BAT0/status"
            try:
                with open(bat_path) as f:
                    pct = int(f.read().strip())
            except (FileNotFoundError, ValueError, OSError):
                self.battery_widget.hide()
                return

            try:
                with open(status_path) as f:
                    charging = f.read().strip().lower() == "charging"
            except OSError:
                pass

        self.battery_icon_label.setPixmap(make_battery_icon(pct, charging).pixmap(16, 16))
        self.battery_label.setText(f"{pct}%")
        state = "Charging" if charging else "Discharging"
        self.battery_widget.setToolTip(f"Battery: {pct}% ({state})")
        self.battery_widget.show()

    def closeEvent(self, event):
        self.close_tray_popups()
        super().closeEvent(event)

    def _refresh_window_list(self):
        if not self._ewmh:
            return

        # Clear old buttons
        while self.window_list_layout.count():
            item = self.window_list_layout.takeAt(0)
            w = item.widget()
            if w:
                w.deleteLater()

        clients = self._ewmh.get_client_list()
        active = self._ewmh.get_active_window()

        my_wid = int(self.winId()) if self.winId() else 0
        for wid in clients:
            if wid == my_wid:
                continue
            if not self._ewmh.should_show_in_taskbar(wid):
                continue
            title = self._ewmh.get_window_name(wid)
            btn = WindowButton(wid, title, wid == active, self._ewmh, self.window_list_widget)
            self.window_list_layout.addWidget(btn)

    # -- show override (position after the WM has placed us) ----------------

    def show(self):
        self._apply_dock_hints(send_message=False)
        super().show()

    def showEvent(self, event):
        super().showEvent(event)
        self._apply_dock_hints(send_message=False)
        QTimer.singleShot(0, lambda: self._apply_dock_hints(send_message=True))
        QTimer.singleShot(50, self._position_at_bottom)
