"""
Coustom OS — D-Bus Desktop Notification Daemon.

Registers ``org.freedesktop.Notifications`` at ``/org/freedesktop/Notifications``
via ``PyQt6.QtDBus`` and displays non-focus-stealing stacked toast popups in
the bottom-right corner above the taskbar.

Fails gracefully when no D-Bus session bus is available.
"""

from collections import deque
import sys

from PyQt6.QtCore import (
    Qt, QObject, QPointF, QSize, QTimer, pyqtClassInfo, pyqtSignal, pyqtSlot,
)
from PyQt6.QtGui import QColor, QGuiApplication, QIcon, QPainter, QPen, QPixmap
from PyQt6.QtWidgets import (
    QApplication, QFrame, QHBoxLayout, QLabel, QPushButton, QVBoxLayout, QWidget,
)

from config import settings

try:
    from PyQt6.QtDBus import QDBusConnection, QDBusMessage
    HAS_QTDBUS = True
except ImportError:
    HAS_QTDBUS = False


# ---------------------------------------------------------------------------
# Freedesktop Notifications constants
# ---------------------------------------------------------------------------
NOTIFICATIONS_SERVICE = "org.freedesktop.Notifications"
NOTIFICATIONS_PATH = "/org/freedesktop/Notifications"
NOTIFICATIONS_IFACE = "org.freedesktop.Notifications"

SERVER_NAME = "Coustom OS"
SERVER_VENDOR = "Coustom OS"
SERVER_VERSION = "0.1.0"
SPEC_VERSION = "1.2"

DEFAULT_EXPIRE_MS = 5000
MAX_VISIBLE_TOASTS = 4
TOAST_WIDTH = 340
TOAST_GAP = 8
SCREEN_MARGIN = 10

CLOSE_REASON_EXPIRED = 1
CLOSE_REASON_DISMISSED = 2
CLOSE_REASON_CALL = 3
CLOSE_REASON_UNDEFINED = 4

_NOTIFICATION_WINDOW_TYPE = "_NET_WM_WINDOW_TYPE_NOTIFICATION"
_SKIP_WM_STATES = (
    "_NET_WM_STATE_SKIP_TASKBAR",
    "_NET_WM_STATE_SKIP_PAGER",
)

_INTROSPECTION_XML = """<node>
  <interface name="org.freedesktop.Notifications">
    <method name="GetCapabilities">
      <arg direction="out" name="capabilities" type="as"/>
    </method>
    <method name="GetServerInformation">
      <arg direction="out" name="name" type="s"/>
      <arg direction="out" name="vendor" type="s"/>
      <arg direction="out" name="version" type="s"/>
      <arg direction="out" name="spec_version" type="s"/>
    </method>
    <method name="Notify">
      <arg direction="in" name="app_name" type="s"/>
      <arg direction="in" name="replaces_id" type="u"/>
      <arg direction="in" name="app_icon" type="s"/>
      <arg direction="in" name="summary" type="s"/>
      <arg direction="in" name="body" type="s"/>
      <arg direction="in" name="actions" type="as"/>
      <arg direction="in" name="hints" type="a{sv}"/>
      <arg direction="in" name="expire_timeout" type="i"/>
      <arg direction="out" name="id" type="u"/>
    </method>
    <method name="CloseNotification">
      <arg direction="in" name="id" type="u"/>
    </method>
    <signal name="NotificationClosed">
      <arg name="id" type="u"/>
      <arg name="reason" type="u"/>
    </signal>
  </interface>
</node>"""


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------
def _extract_urgency(hints: dict | None) -> int:
    """Extract freedesktop urgency level (0=low, 1=normal, 2=critical)."""
    if not hints:
        return 1
    raw = hints.get("urgency")
    if raw is None:
        return 1
    if isinstance(raw, (bytes, bytearray)) and len(raw) >= 1:
        return max(0, min(2, raw[0]))
    try:
        return max(0, min(2, int(raw)))
    except (TypeError, ValueError):
        return 1


def _urgency_color(urgency: int) -> str:
    if urgency == 0:
        return "#6c7086"
    if urgency == 2:
        return "#f38ba8"
    return settings["startmenu_accent"]


def _make_close_icon(color: str | None = None, size: int = 12) -> QIcon:
    """Draw a crisp close 'X' icon with QPainter (no Unicode glyphs)."""
    scale = 2
    pm = QPixmap(size * scale, size * scale)
    pm.fill(Qt.GlobalColor.transparent)
    pm.setDevicePixelRatio(scale)
    painter = QPainter(pm)
    painter.setRenderHint(QPainter.RenderHint.Antialiasing)
    pen = QPen(
        QColor(color or "#a6adc8"),
        1.6,
        Qt.PenStyle.SolidLine,
        Qt.PenCapStyle.RoundCap,
    )
    painter.setPen(pen)
    pad = 2.5
    painter.drawLine(QPointF(pad, pad), QPointF(size - pad, size - pad))
    painter.drawLine(QPointF(size - pad, pad), QPointF(pad, size - pad))
    painter.end()
    return QIcon(pm)


# ---------------------------------------------------------------------------
# Toast popup widget
# ---------------------------------------------------------------------------
class NotificationToast(QWidget):
    """A single non-focus-stealing notification toast."""

    closed = pyqtSignal(int, int)

    def __init__(
        self,
        notification_id: int,
        app_name: str,
        summary: str,
        body: str,
        hints: dict | None = None,
        expire_timeout: int = -1,
        ewmh=None,
        parent=None,
    ):
        super().__init__(parent)
        self.notification_id = notification_id
        self._ewmh = ewmh
        self._closed_emitted = False

        self._expire_timer = QTimer(self)
        self._expire_timer.setSingleShot(True)
        self._expire_timer.timeout.connect(
            lambda: self.dismiss(CLOSE_REASON_EXPIRED)
        )

        self._setup_window()
        self._build_ui()
        self.update_content(app_name, summary, body, hints, expire_timeout)

    def _setup_window(self):
        self.setObjectName("NotificationToast")
        self.setWindowFlags(
            Qt.WindowType.FramelessWindowHint
            | Qt.WindowType.WindowStaysOnTopHint
            | Qt.WindowType.Tool
            | Qt.WindowType.WindowDoesNotAcceptFocus
        )
        self.setAttribute(Qt.WidgetAttribute.WA_ShowWithoutActivating, True)
        self.setAttribute(Qt.WidgetAttribute.WA_StyledBackground, True)
        self.setAttribute(Qt.WidgetAttribute.WA_DeleteOnClose, False)
        self.setFixedWidth(TOAST_WIDTH)
        self.setCursor(Qt.CursorShape.PointingHandCursor)

    def _build_ui(self):
        outer = QHBoxLayout(self)
        outer.setContentsMargins(0, 0, 0, 0)
        outer.setSpacing(0)

        self.accent_bar = QFrame()
        self.accent_bar.setFixedWidth(4)
        outer.addWidget(self.accent_bar)

        content = QVBoxLayout()
        content.setContentsMargins(12, 8, 10, 10)
        content.setSpacing(4)

        header = QHBoxLayout()
        header.setContentsMargins(0, 0, 0, 0)
        header.setSpacing(6)

        self.app_label = QLabel()
        self.app_label.setTextFormat(Qt.TextFormat.PlainText)
        self.app_label.setStyleSheet(
            f"background: transparent; color: #a6adc8; "
            f"font-size: {max(8, settings['font_size'] - 2)}px; font-weight: bold;"
        )
        header.addWidget(self.app_label, stretch=1)

        self.close_btn = QPushButton()
        self.close_btn.setFixedSize(20, 20)
        self.close_btn.setIcon(_make_close_icon())
        self.close_btn.setIconSize(QSize(12, 12))
        self.close_btn.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        self.close_btn.setCursor(Qt.CursorShape.PointingHandCursor)
        self.close_btn.setToolTip("Dismiss")
        self.close_btn.setStyleSheet(f"""
            QPushButton {{
                background: transparent;
                border: none;
                border-radius: 3px;
            }}
            QPushButton:hover {{
                background: {settings['startmenu_hover']};
            }}
        """)
        self.close_btn.clicked.connect(
            lambda: self.dismiss(CLOSE_REASON_DISMISSED)
        )
        header.addWidget(self.close_btn)
        content.addLayout(header)

        self.summary_label = QLabel()
        self.summary_label.setTextFormat(Qt.TextFormat.PlainText)
        self.summary_label.setWordWrap(True)
        self.summary_label.setStyleSheet(
            f"background: transparent; color: {settings['startmenu_fg']}; "
            f"font-size: {settings['font_size']}px; font-weight: bold;"
        )
        content.addWidget(self.summary_label)

        self.body_label = QLabel()
        self.body_label.setTextFormat(Qt.TextFormat.PlainText)
        self.body_label.setWordWrap(True)
        self.body_label.setStyleSheet(
            f"background: transparent; color: #bac2de; "
            f"font-size: {max(9, settings['font_size'] - 1)}px;"
        )
        content.addWidget(self.body_label)

        outer.addLayout(content, stretch=1)

        self.setStyleSheet(f"""
            QWidget#NotificationToast {{
                background: {settings['startmenu_bg']};
                border: 1px solid {settings['startmenu_hover']};
                border-radius: 6px;
            }}
        """)

    def update_content(
        self,
        app_name: str,
        summary: str,
        body: str,
        hints: dict | None = None,
        expire_timeout: int = -1,
    ):
        urgency = _extract_urgency(hints)
        accent = _urgency_color(urgency)
        self.accent_bar.setStyleSheet(
            f"background: {accent}; border-top-left-radius: 6px; border-bottom-left-radius: 6px;"
        )

        self.app_label.setText((app_name or "").strip() or "Notification")
        self.summary_label.setText(summary or "")

        clean_body = (body or "").strip()
        if clean_body:
            self.body_label.setText(clean_body)
            self.body_label.show()
        else:
            self.body_label.clear()
            self.body_label.hide()

        self.adjustSize()
        self._schedule_expiry(expire_timeout)

    def _schedule_expiry(self, expire_timeout: int):
        self._expire_timer.stop()
        if expire_timeout == 0:
            return
        delay = DEFAULT_EXPIRE_MS if expire_timeout < 0 else int(expire_timeout)
        self._expire_timer.start(max(1, delay))

    def dismiss(self, reason: int = CLOSE_REASON_DISMISSED):
        if self._closed_emitted:
            return
        self._closed_emitted = True
        self._expire_timer.stop()
        self.hide()
        self.closed.emit(self.notification_id, reason)

    def mousePressEvent(self, event):
        if event.button() == Qt.MouseButton.LeftButton:
            self.dismiss(CLOSE_REASON_DISMISSED)
            return
        super().mousePressEvent(event)

    # -- EWMH hints (pre-map + post-map) ------------------------------------

    def _get_wid(self) -> int:
        try:
            return int(self.winId())
        except Exception:
            return 0

    def _apply_ewmh_pre_map(self):
        if not self._ewmh:
            return
        wid = self._get_wid()
        if wid:
            QGuiApplication.sync()
            self._ewmh.set_window_type(wid, _NOTIFICATION_WINDOW_TYPE)
            self._ewmh.add_wm_state(wid, _SKIP_WM_STATES, send_message=False)

    def _apply_ewmh_post_map(self):
        if not self._ewmh or not self.isVisible():
            return
        wid = self._get_wid()
        if wid:
            self._ewmh.set_window_type(wid, _NOTIFICATION_WINDOW_TYPE)
            self._ewmh.add_wm_state(wid, _SKIP_WM_STATES, send_message=True)

    def show_no_focus(self):
        """Apply EWMH hints and show without stealing keyboard focus."""
        self._apply_ewmh_pre_map()
        self.show()

    def showEvent(self, event):
        super().showEvent(event)
        self._apply_ewmh_pre_map()
        QTimer.singleShot(0, self._apply_ewmh_post_map)


# ---------------------------------------------------------------------------
# Toast stack manager
# ---------------------------------------------------------------------------
class NotificationManager(QObject):
    """Manages toast lifecycle, replacement, queueing, and stacking."""

    notification_closed = pyqtSignal(int, int)

    def __init__(self, ewmh=None, taskbar_height_fn=None, parent=None):
        super().__init__(parent)
        self._ewmh = ewmh
        self._taskbar_height_fn = taskbar_height_fn or (lambda: settings["taskbar_height"])
        self._next_id = 1
        self._visible: list[NotificationToast] = []
        self._by_id: dict[int, NotificationToast] = {}
        self._pending: deque[dict] = deque()

    def _allocate_id(self) -> int:
        nid = self._next_id
        self._next_id += 1
        if self._next_id > 0xFFFFFFFF:
            self._next_id = 1
        return nid

    @property
    def visible_toasts(self) -> list[NotificationToast]:
        return list(self._visible)

    def notify(
        self,
        app_name: str,
        replaces_id: int,
        app_icon: str,
        summary: str,
        body: str,
        actions: list[str] | None = None,
        hints: dict | None = None,
        expire_timeout: int = -1,
    ) -> int:
        """Show or queue a notification toast and return its assigned ID."""
        if replaces_id and replaces_id > 0:
            existing = self._by_id.get(replaces_id)
            if existing is not None:
                existing.update_content(app_name, summary, body, hints, expire_timeout)
                self._relayout()
                return replaces_id
            for queued in self._pending:
                if queued["id"] == replaces_id:
                    queued.update({
                        "app_name": app_name,
                        "app_icon": app_icon,
                        "summary": summary,
                        "body": body,
                        "hints": dict(hints) if hints else {},
                        "expire_timeout": expire_timeout,
                    })
                    return replaces_id

        nid = replaces_id if (replaces_id and replaces_id > 0) else self._allocate_id()
        payload = {
            "id": nid,
            "app_name": app_name,
            "app_icon": app_icon,
            "summary": summary,
            "body": body,
            "hints": dict(hints) if hints else {},
            "expire_timeout": expire_timeout,
        }

        if len(self._visible) >= MAX_VISIBLE_TOASTS:
            self._pending.append(payload)
            return nid

        self._show_payload(payload)
        return nid

    def _show_payload(self, payload: dict):
        toast = NotificationToast(
            notification_id=payload["id"],
            app_name=payload["app_name"],
            summary=payload["summary"],
            body=payload["body"],
            hints=payload["hints"],
            expire_timeout=payload["expire_timeout"],
            ewmh=self._ewmh,
        )
        toast.closed.connect(self._on_toast_closed)
        self._visible.append(toast)
        self._by_id[toast.notification_id] = toast
        self._relayout()
        toast.show_no_focus()

    def _on_toast_closed(self, nid: int, reason: int):
        toast = self._by_id.pop(nid, None)
        if toast is not None:
            if toast in self._visible:
                self._visible.remove(toast)
            toast.deleteLater()
        self.notification_closed.emit(nid, reason)
        self._drain_queue()
        self._relayout()

    def _drain_queue(self):
        while self._pending and len(self._visible) < MAX_VISIBLE_TOASTS:
            self._show_payload(self._pending.popleft())

    def close_notification(self, nid: int, reason: int = CLOSE_REASON_CALL) -> bool:
        """Close a visible or queued notification by ID."""
        toast = self._by_id.get(nid)
        if toast is not None:
            toast.dismiss(reason)
            return True

        for idx, queued in enumerate(self._pending):
            if queued["id"] == nid:
                del self._pending[idx]
                self.notification_closed.emit(nid, reason)
                return True
        return False

    def close_all(self, reason: int = CLOSE_REASON_UNDEFINED):
        """Dismiss all visible and queued notifications."""
        queued_ids = [item["id"] for item in self._pending]
        self._pending.clear()
        for nid in queued_ids:
            self.notification_closed.emit(nid, reason)
        for toast in list(self._visible):
            toast.dismiss(reason)

    def _relayout(self):
        screen = QApplication.primaryScreen()
        if screen is None:
            return
        geo = screen.geometry()
        taskbar_h = int(self._taskbar_height_fn() or 0)
        x = geo.x() + geo.width() - TOAST_WIDTH - SCREEN_MARGIN
        bottom_y = geo.y() + geo.height() - taskbar_h - SCREEN_MARGIN

        y = bottom_y
        for toast in self._visible:
            toast.adjustSize()
            h = toast.height()
            y -= h
            toast.move(x, max(geo.y() + SCREEN_MARGIN, y))
            y -= TOAST_GAP


# ---------------------------------------------------------------------------
# D-Bus service wrapper
# ---------------------------------------------------------------------------
if HAS_QTDBUS:
    @pyqtClassInfo("D-Bus Interface", NOTIFICATIONS_IFACE)
    @pyqtClassInfo("D-Bus Introspection", _INTROSPECTION_XML)
    class NotificationsDBusService(QObject):
        """Exposes ``org.freedesktop.Notifications`` on the session bus."""

        NotificationClosed = pyqtSignal("uint", "uint", name="NotificationClosed")

        def __init__(self, manager: NotificationManager, parent=None):
            super().__init__(parent)
            self._manager = manager
            self._bus: QDBusConnection | None = None
            self._registered = False
            self._manager.notification_closed.connect(self._emit_closed)

        def start(self) -> bool:
            bus = QDBusConnection.sessionBus()
            if not bus.isConnected():
                print(
                    "[notifications] No D-Bus session bus available; running without D-Bus.",
                    file=sys.stderr,
                )
                return False

            if not bus.registerService(NOTIFICATIONS_SERVICE):
                err = bus.lastError().message() or "service name already taken"
                print(
                    f"[notifications] Failed to register {NOTIFICATIONS_SERVICE}: {err}",
                    file=sys.stderr,
                )
                return False

            ok = bus.registerObject(
                NOTIFICATIONS_PATH,
                NOTIFICATIONS_IFACE,
                self,
                QDBusConnection.RegisterOption.ExportAllSlots
                | QDBusConnection.RegisterOption.ExportAllSignals,
            )
            if not ok:
                err = bus.lastError().message() or "object registration failed"
                print(
                    f"[notifications] Failed to register {NOTIFICATIONS_PATH}: {err}",
                    file=sys.stderr,
                )
                bus.unregisterService(NOTIFICATIONS_SERVICE)
                return False

            self._bus = bus
            self._registered = True
            return True

        def stop(self):
            if self._registered and self._bus is not None:
                self._bus.unregisterObject(NOTIFICATIONS_PATH)
                self._bus.unregisterService(NOTIFICATIONS_SERVICE)
                self._registered = False
                self._bus = None

        def _emit_closed(self, nid: int, reason: int):
            self.NotificationClosed.emit(int(nid), int(reason))

        @pyqtSlot(result="QStringList")
        def GetCapabilities(self):
            return ["body"]

        @pyqtSlot(QDBusMessage, result=str)
        def GetServerInformation(self, msg):
            msg.setDelayedReply(True)
            if self._bus is not None:
                reply = msg.createReply([
                    SERVER_NAME,
                    SERVER_VENDOR,
                    SERVER_VERSION,
                    SPEC_VERSION,
                ])
                self._bus.send(reply)
            return ""

        @pyqtSlot(str, "uint", str, str, str, "QStringList", "QVariantMap", int, result="uint")
        def Notify(
            self,
            app_name,
            replaces_id,
            app_icon,
            summary,
            body,
            actions,
            hints,
            expire_timeout,
        ):
            return self._manager.notify(
                app_name=app_name,
                replaces_id=int(replaces_id),
                app_icon=app_icon,
                summary=summary,
                body=body,
                actions=list(actions) if actions else [],
                hints=dict(hints) if hints else {},
                expire_timeout=int(expire_timeout),
            )

        @pyqtSlot("uint")
        def CloseNotification(self, nid):
            self._manager.close_notification(int(nid), reason=CLOSE_REASON_CALL)
else:
    class NotificationsDBusService(QObject):  # type: ignore[no-redef]
        """No-op fallback when PyQt6.QtDBus is unavailable."""

        def __init__(self, manager: NotificationManager, parent=None):
            super().__init__(parent)

        def start(self) -> bool:
            print("[notifications] PyQt6.QtDBus unavailable; running without D-Bus.", file=sys.stderr)
            return False

        def stop(self):
            pass


# ---------------------------------------------------------------------------
# High-level daemon facade used by Session
# ---------------------------------------------------------------------------
class NotificationDaemon(QObject):
    """Owns both the toast manager and the D-Bus service."""

    def __init__(self, ewmh=None, taskbar_height_fn=None, parent=None):
        super().__init__(parent)
        self.manager = NotificationManager(
            ewmh=ewmh,
            taskbar_height_fn=taskbar_height_fn,
            parent=self,
        )
        self.service = NotificationsDBusService(self.manager, parent=self)
        self.dbus_active = False

    def start(self) -> bool:
        self.dbus_active = self.service.start()
        return self.dbus_active

    def stop(self):
        self.service.stop()
        self.dbus_active = False
        self.manager.close_all()
