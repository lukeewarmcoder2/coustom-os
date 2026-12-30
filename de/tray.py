"""
Coustom OS — Taskbar System Tray & Status Popups.

Provides:
  • Safe, non-blocking ALSA (amixer) and NetworkManager (nmcli) helpers
  • Crisp inline QPainter icons (no emoji / exotic Unicode glyphs)
  • Frameless popup base class reusing EWMHHelper SKIP_TASKBAR / SKIP_PAGER
  • CalendarPopup, VolumePopup, and NetworkPopup widgets
"""

from dataclasses import dataclass
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import threading
import time

from PyQt6.QtCore import Qt, QObject, QTimer, QDate, QPointF, QRectF, QSize, pyqtSignal
from PyQt6.QtGui import (
    QColor, QGuiApplication, QIcon, QPainter, QPainterPath, QPen, QPixmap,
)
from PyQt6.QtWidgets import (
    QApplication, QCalendarWidget, QFrame, QHBoxLayout, QLabel,
    QPushButton, QSlider, QVBoxLayout, QWidget,
)

from config import settings

SKIP_WM_STATES = (
    "_NET_WM_STATE_SKIP_TASKBAR",
    "_NET_WM_STATE_SKIP_PAGER",
)

_SUBPROCESS_TIMEOUT = 2.5
_SETTINGS_SCRIPT = Path(__file__).resolve().parent / "settings.py"


# ---------------------------------------------------------------------------
# Data models & safe subprocess helpers
# ---------------------------------------------------------------------------
@dataclass(frozen=True)
class VolumeStatus:
    available: bool
    percent: int = 0
    muted: bool = False
    control: str = "Master"
    has_switch: bool = True
    detail: str = ""


@dataclass(frozen=True)
class NetworkStatus:
    available: bool
    connected: bool = False
    conn_type: str = ""       # "wifi", "ethernet", or ""
    device: str = ""
    connection: str = ""      # SSID or connection profile name
    wifi_available: bool = False
    wifi_enabled: bool = False
    detail: str = ""


def _run_cmd(args: list[str], timeout: float = _SUBPROCESS_TIMEOUT) -> tuple[bool, str, str]:
    """Run a command safely with a timeout; never raises."""
    try:
        proc = subprocess.run(
            args,
            capture_output=True,
            text=True,
            timeout=timeout,
            check=False,
        )
        return proc.returncode == 0, proc.stdout or "", proc.stderr or ""
    except FileNotFoundError:
        return False, "", f"{args[0]} not found"
    except subprocess.TimeoutExpired:
        return False, "", f"{args[0]} timed out"
    except OSError as exc:
        return False, "", str(exc)


def _split_nmcli_terse(line: str) -> list[str]:
    """Split an ``nmcli -t`` line on unescaped colons."""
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


def parse_amixer_output(output: str, control: str = "Master") -> VolumeStatus | None:
    """Parse ``amixer sget <control>`` output into a VolumeStatus."""
    if not output:
        return None

    playback_lines = [
        line for line in output.splitlines()
        if "Playback" in line and "%" in line
    ]
    scan_text = "\n".join(playback_lines) if playback_lines else output

    pct_matches = [int(m) for m in re.findall(r"\[(\d{1,3})%\]", scan_text)]
    if not pct_matches:
        return None

    pct = max(0, min(100, round(sum(pct_matches) / len(pct_matches))))
    has_switch = "pswitch" in output or "[on]" in scan_text or "[off]" in scan_text
    muted = bool(re.search(r"\[off\]", scan_text))
    return VolumeStatus(
        available=True,
        percent=pct,
        muted=muted,
        control=control,
        has_switch=has_switch,
    )


def _query_blood_status(section: str, timeout: float) -> dict | None:
    exe = shutil.which("coustom-status")
    if not exe:
        return None
    try:
        raw = subprocess.check_output(
            [exe, section, "--json"],
            text=True,
            stderr=subprocess.DEVNULL,
            timeout=timeout,
        )
        data = json.loads(raw)
        return data if isinstance(data, dict) else None
    except Exception:
        return None


def query_volume(timeout: float = 2.0) -> VolumeStatus:
    """Query ALSA volume via Blood ``coustom-status`` (fallback: amixer)."""
    blood = _query_blood_status("volume", timeout=max(2.5, timeout + 0.5))
    if blood is not None:
        return VolumeStatus(
            available=bool(blood.get("available", False)),
            percent=max(0, min(100, int(blood.get("percent", 0)))),
            muted=bool(blood.get("muted", False)),
            control=str(blood.get("control") or "Master"),
            has_switch=bool(blood.get("has_switch", True)),
            detail=str(blood.get("detail") or ""),
        )
    last_err = "Audio unavailable"
    for control in ("Master", "PCM"):
        ok, stdout, stderr = _run_cmd(["amixer", "sget", control], timeout=timeout)
        if ok:
            parsed = parse_amixer_output(stdout, control=control)
            if parsed is not None:
                return parsed
            last_err = f"Unable to parse {control} mixer"
        else:
            if stderr.strip().endswith("not found"):
                return VolumeStatus(available=False, detail="amixer not installed")
            if stderr.strip().endswith("timed out"):
                return VolumeStatus(available=False, detail="amixer timed out")
            last_err = stderr.strip() or f"No {control} control"
    return VolumeStatus(available=False, detail=last_err)


def _volume_from_dict(data: dict) -> VolumeStatus:
    return VolumeStatus(
        available=bool(data.get("available", False)),
        percent=max(0, min(100, int(data.get("percent", 0)))),
        muted=bool(data.get("muted", False)),
        control=str(data.get("control") or "Master"),
        has_switch=bool(data.get("has_switch", True)),
        detail=str(data.get("detail") or ""),
    )


def _network_from_dict(data: dict) -> NetworkStatus:
    return NetworkStatus(
        available=bool(data.get("available", False)),
        connected=bool(data.get("connected", False)),
        conn_type=str(data.get("conn_type") or ""),
        device=str(data.get("device") or ""),
        connection=str(data.get("connection") or ""),
        wifi_available=bool(data.get("wifi_available", False)),
        wifi_enabled=bool(data.get("wifi_enabled", False)),
        detail=str(data.get("detail") or ""),
    )


def set_volume(percent: int, control: str = "Master", timeout: float = 2.0) -> VolumeStatus:
    """Set ALSA playback volume percentage via Blood ``coustom-status`` (fallback: amixer)."""
    clamped = max(0, min(100, int(percent)))
    exe = shutil.which("coustom-status")
    if exe:
        try:
            raw = subprocess.check_output(
                [exe, "volume-set", str(clamped), "--control", control, "--json"],
                text=True, stderr=subprocess.DEVNULL, timeout=max(2.5, timeout + 0.5),
            )
            data = json.loads(raw)
            if isinstance(data, dict):
                return _volume_from_dict(data)
        except Exception:
            pass
    ok, stdout, _ = _run_cmd(["amixer", "sset", control, f"{clamped}%"], timeout=timeout)
    if ok:
        parsed = parse_amixer_output(stdout, control=control)
        if parsed is not None:
            return parsed
    return query_volume(timeout=timeout)


def toggle_mute(control: str = "Master", timeout: float = 2.0) -> VolumeStatus:
    """Toggle ALSA mute switch via Blood ``coustom-status`` (fallback: amixer)."""
    exe = shutil.which("coustom-status")
    if exe:
        try:
            raw = subprocess.check_output(
                [exe, "volume-toggle", "--control", control, "--json"],
                text=True, stderr=subprocess.DEVNULL, timeout=max(2.5, timeout + 0.5),
            )
            data = json.loads(raw)
            if isinstance(data, dict):
                return _volume_from_dict(data)
        except Exception:
            pass
    ok, stdout, _ = _run_cmd(["amixer", "sset", control, "toggle"], timeout=timeout)
    if ok:
        parsed = parse_amixer_output(stdout, control=control)
        if parsed is not None:
            return parsed
    return query_volume(timeout=timeout)


def parse_nmcli_device_output(output: str) -> tuple[bool, str, str, str, bool]:
    """Parse ``nmcli -t -f DEVICE,TYPE,STATE,CONNECTION device status``.

    Returns ``(connected, conn_type, device, connection, has_wifi_device)``.
    """
    has_wifi = False
    active_ethernet: tuple[str, str, str] | None = None
    active_wifi: tuple[str, str, str] | None = None
    active_other: tuple[str, str, str] | None = None

    for raw in output.splitlines():
        line = raw.strip()
        if not line:
            continue
        parts = _split_nmcli_terse(line)
        if len(parts) < 4:
            continue
        device, dev_type, state, connection = parts[0], parts[1].lower(), parts[2].lower(), parts[3]
        if dev_type == "loopback":
            continue
        if dev_type == "wifi":
            has_wifi = True
        if state.startswith("connected"):
            if dev_type == "wifi" and active_wifi is None:
                active_wifi = (dev_type, device, connection)
            elif dev_type == "ethernet" and active_ethernet is None:
                active_ethernet = (dev_type, device, connection)
            elif dev_type not in ("bridge", "tun") and active_other is None:
                active_other = (dev_type, device, connection)

    chosen = active_wifi or active_ethernet or active_other
    if chosen is not None:
        return True, chosen[0], chosen[1], chosen[2], has_wifi
    return False, "", "", "", has_wifi


def parse_nmcli_wifi_enabled(output: str) -> bool | None:
    """Parse ``nmcli radio wifi`` output."""
    val = output.strip().lower()
    if val == "enabled":
        return True
    if val == "disabled":
        return False
    return None


def query_network_status(timeout: float = _SUBPROCESS_TIMEOUT) -> NetworkStatus:
    """Query network state via Blood ``coustom-status`` (fallback: nmcli)."""
    blood = _query_blood_status("network", timeout=max(3.5, timeout + 1.0))
    if blood is not None:
        return NetworkStatus(
            available=bool(blood.get("available", False)),
            connected=bool(blood.get("connected", False)),
            conn_type=str(blood.get("conn_type") or ""),
            device=str(blood.get("device") or ""),
            connection=str(blood.get("connection") or ""),
            wifi_available=bool(blood.get("wifi_available", False)),
            wifi_enabled=bool(blood.get("wifi_enabled", False)),
            detail=str(blood.get("detail") or ""),
        )
    ok, stdout, stderr = _run_cmd(
        ["nmcli", "-t", "-f", "DEVICE,TYPE,STATE,CONNECTION", "device", "status"],
        timeout=timeout,
    )
    if not ok:
        reason = stderr.strip() or "NetworkManager unavailable"
        if reason.endswith("not found"):
            reason = "nmcli not installed"
        elif reason.endswith("timed out"):
            reason = "nmcli timed out"
        return NetworkStatus(available=False, detail=reason)

    connected, conn_type, device, connection, has_wifi = parse_nmcli_device_output(stdout)

    wifi_available = has_wifi
    wifi_enabled = False
    if has_wifi:
        w_ok, w_out, _ = _run_cmd(["nmcli", "radio", "wifi"], timeout=timeout)
        if w_ok:
            parsed_wifi = parse_nmcli_wifi_enabled(w_out)
            if parsed_wifi is not None:
                wifi_enabled = parsed_wifi
            else:
                wifi_available = False
        else:
            wifi_available = False

    if connected:
        label = connection or device
        detail = f"{label} ({device})" if connection and device else label
    else:
        detail = "Disconnected"

    return NetworkStatus(
        available=True,
        connected=connected,
        conn_type=conn_type,
        device=device,
        connection=connection,
        wifi_available=wifi_available,
        wifi_enabled=wifi_enabled,
        detail=detail,
    )


def set_wifi_enabled(enabled: bool, timeout: float = 3.0) -> NetworkStatus:
    """Toggle Wi-Fi radio via Blood ``coustom-status`` (fallback: nmcli)."""
    state = "on" if enabled else "off"
    exe = shutil.which("coustom-status")
    if exe:
        try:
            raw = subprocess.check_output(
                [exe, "wifi", state, "--json"],
                text=True, stderr=subprocess.DEVNULL, timeout=max(3.5, timeout + 0.5),
            )
            data = json.loads(raw)
            if isinstance(data, dict):
                return _network_from_dict(data)
        except Exception:
            pass
    _run_cmd(["nmcli", "radio", "wifi", state], timeout=timeout)
    return query_network_status(timeout=timeout)


def open_network_settings():
    """Launch Settings panel directly on the Network tab."""
    if not _SETTINGS_SCRIPT.is_file():
        return
    try:
        subprocess.Popen(
            [sys.executable, str(_SETTINGS_SCRIPT), "--tab", "network"],
            start_new_session=True,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
    except Exception:
        pass


# ---------------------------------------------------------------------------
# Crisp inline QPainter icons (zero emoji / font dependencies)
# ---------------------------------------------------------------------------
def _new_canvas(size: int) -> tuple[QPixmap, QPainter]:
    scale = 2
    pm = QPixmap(size * scale, size * scale)
    pm.fill(Qt.GlobalColor.transparent)
    pm.setDevicePixelRatio(scale)
    painter = QPainter(pm)
    painter.setRenderHint(QPainter.RenderHint.Antialiasing)
    return pm, painter


def make_volume_icon(
    percent: int,
    muted: bool,
    available: bool,
    color: str | None = None,
    size: int = 16,
) -> QIcon:
    """Draw a crisp speaker icon representing current volume/mute state."""
    fg = QColor(color or settings["taskbar_fg"])
    alert = QColor("#f38ba8")
    pm, p = _new_canvas(size)

    # Speaker cone
    cone = QPainterPath()
    cone.moveTo(2.0, 6.0)
    cone.lineTo(5.0, 6.0)
    cone.lineTo(8.5, 3.0)
    cone.lineTo(8.5, 13.0)
    cone.lineTo(5.0, 10.0)
    cone.lineTo(2.0, 10.0)
    cone.closeSubpath()

    base_color = fg if available else QColor("#6c7086")
    p.setPen(Qt.PenStyle.NoPen)
    p.setBrush(base_color)
    p.drawPath(cone)

    pen = QPen(base_color, 1.4, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap)
    p.setPen(pen)
    p.setBrush(Qt.BrushStyle.NoBrush)

    if not available or muted:
        p.setPen(QPen(alert if available else QColor("#6c7086"), 1.5, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap))
        p.drawLine(QPointF(10.5, 6.0), QPointF(14.0, 10.0))
        p.drawLine(QPointF(14.0, 6.0), QPointF(10.5, 10.0))
    else:
        if percent >= 1:
            p.drawArc(QRectF(7.5, 5.2, 4.6, 5.6), -50 * 16, 100 * 16)
        if percent > 50:
            p.drawArc(QRectF(6.5, 3.0, 8.2, 10.0), -50 * 16, 100 * 16)

    p.end()
    return QIcon(pm)


def make_network_icon(
    connected: bool,
    conn_type: str,
    available: bool,
    color: str | None = None,
    size: int = 16,
) -> QIcon:
    """Draw a crisp Wi-Fi, wired LAN, or disconnected icon."""
    fg = QColor(color or settings["taskbar_fg"])
    muted = QColor("#6c7086")
    alert = QColor("#f38ba8")
    pm, p = _new_canvas(size)

    if connected and conn_type == "ethernet":
        pen = QPen(fg, 1.3, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin)
        p.setPen(pen)
        p.setBrush(Qt.BrushStyle.NoBrush)
        # Jack body
        p.drawRoundedRect(QRectF(3.0, 3.0, 10.0, 7.5), 1.5, 1.5)
        # Pin lines
        p.drawLine(QPointF(5.5, 5.2), QPointF(5.5, 7.5))
        p.drawLine(QPointF(8.0, 5.2), QPointF(8.0, 7.5))
        p.drawLine(QPointF(10.5, 5.2), QPointF(10.5, 7.5))
        # Cable stem + base bar
        p.drawLine(QPointF(8.0, 10.5), QPointF(8.0, 13.0))
        p.drawLine(QPointF(4.0, 13.0), QPointF(12.0, 13.0))
    else:
        arc_color = fg if (available and connected) else muted
        pen = QPen(arc_color, 1.5, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap)
        p.setPen(pen)
        p.setBrush(Qt.BrushStyle.NoBrush)
        p.drawArc(QRectF(1.2, 3.2, 13.6, 13.6), 45 * 16, 90 * 16)
        p.drawArc(QRectF(3.6, 6.0, 8.8, 8.8), 45 * 16, 90 * 16)
        p.setPen(Qt.PenStyle.NoPen)
        p.setBrush(arc_color)
        p.drawEllipse(QPointF(8.0, 12.6), 1.4, 1.4)

        if not available or not connected:
            p.setPen(QPen(alert if available else muted, 1.5, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap))
            p.drawLine(QPointF(2.5, 13.5), QPointF(13.5, 2.5))

    p.end()
    return QIcon(pm)


def make_battery_icon(percent: int, charging: bool = False, color: str | None = None, size: int = 16) -> QIcon:
    """Draw a crisp battery icon proportional to *percent*."""
    fg = QColor(color or settings["taskbar_fg"])
    if charging:
        fill = QColor("#a6e3a1")
    elif percent <= 15:
        fill = QColor("#f38ba8")
    else:
        fill = fg

    pm, p = _new_canvas(size)
    p.setPen(QPen(fg, 1.2))
    p.setBrush(Qt.BrushStyle.NoBrush)
    p.drawRoundedRect(QRectF(1.5, 4.0, 11.5, 8.0), 1.2, 1.2)
    p.setPen(Qt.PenStyle.NoPen)
    p.setBrush(fg)
    p.drawRoundedRect(QRectF(13.2, 6.2, 1.6, 3.6), 0.6, 0.6)

    clamped = max(0, min(100, int(percent)))
    inner_w = max(0.0, 8.5 * (clamped / 100.0))
    if inner_w > 0:
        p.setBrush(fill)
        p.drawRoundedRect(QRectF(3.0, 5.5, inner_w, 5.0), 0.6, 0.6)

    p.end()
    return QIcon(pm)


# ---------------------------------------------------------------------------
# Frameless EWMH-aware popup base class
# ---------------------------------------------------------------------------
class TaskbarPopup(QWidget):
    """Base popup matching StartMenu's X11/Openbox SKIP_TASKBAR/PAGER pattern."""

    def __init__(self, ewmh=None, object_name: str = "TaskbarPopup", parent=None):
        super().__init__(parent)
        self._ewmh = ewmh
        self.setObjectName(object_name)
        self.setWindowFlags(
            Qt.WindowType.FramelessWindowHint
            | Qt.WindowType.WindowStaysOnTopHint
            | Qt.WindowType.Tool
        )
        self.setAttribute(Qt.WidgetAttribute.WA_StyledBackground, True)
        self.setStyleSheet(f"""
            QWidget#{object_name} {{
                background: {settings['startmenu_bg']};
                border: 1px solid {settings['startmenu_hover']};
                border-radius: 8px;
            }}
        """)

    # -- EWMH hints (same pre-map + post-map pattern as StartMenu) ----------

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
            self._ewmh.add_wm_state(wid, SKIP_WM_STATES, send_message=False)

    def _send_skip_state_message(self):
        """Ask the WM via _NET_WM_STATE ClientMessage after mapping."""
        if not self._ewmh or not self.isVisible():
            return
        wid = self._get_wid()
        if wid:
            self._ewmh.add_wm_state(wid, SKIP_WM_STATES, send_message=True)

    def showEvent(self, event):
        super().showEvent(event)
        self._apply_skip_state_property()
        QTimer.singleShot(0, self._send_skip_state_message)

    def keyPressEvent(self, event):
        if event.key() == Qt.Key.Key_Escape:
            self.hide()
            return
        super().keyPressEvent(event)

    # -- positioning --------------------------------------------------------

    def show_anchored(
        self,
        anchor_widget: QWidget,
        align_right_to_screen: bool = False,
        taskbar_top_y: int | None = None,
    ):
        """Show the popup anchored cleanly above the taskbar."""
        self.adjustSize()
        anchor_top_left = anchor_widget.mapToGlobal(anchor_widget.rect().topLeft())
        anchor_right_x = anchor_widget.mapToGlobal(anchor_widget.rect().topRight()).x()

        screen = QApplication.screenAt(anchor_top_left) or QApplication.primaryScreen()
        geo = screen.geometry() if screen else None

        top_y = taskbar_top_y if taskbar_top_y is not None else anchor_top_left.y()
        y = top_y - self.height() - 4

        if align_right_to_screen and geo is not None:
            x = geo.x() + geo.width() - self.width() - 4
        else:
            x = anchor_right_x - self.width()

        if geo is not None:
            min_x = geo.x() + 4
            max_x = max(min_x, geo.x() + geo.width() - self.width() - 4)
            x = max(min_x, min(x, max_x))
            y = max(geo.y() + 4, y)

        self.move(x, y)
        self._apply_skip_state_property()
        self.show()
        self.raise_()
        self.activateWindow()


# ---------------------------------------------------------------------------
# 1) Calendar popup
# ---------------------------------------------------------------------------
class CalendarPopup(TaskbarPopup):
    """Frameless calendar popup anchored above the bottom-right corner."""

    def __init__(self, ewmh=None, parent=None):
        super().__init__(ewmh=ewmh, object_name="CalendarPopup", parent=parent)
        self._build_ui()

    def _build_ui(self):
        root = QVBoxLayout(self)
        root.setContentsMargins(10, 10, 10, 10)
        root.setSpacing(8)

        header = QHBoxLayout()
        header.setSpacing(8)

        self.date_label = QLabel()
        self.date_label.setStyleSheet(f"""
            color: {settings['startmenu_fg']};
            font-size: {settings['font_size'] + 1}px;
            font-weight: bold;
        """)
        header.addWidget(self.date_label, stretch=1)

        self.today_btn = QPushButton("Today")
        self.today_btn.setCursor(Qt.CursorShape.PointingHandCursor)
        self.today_btn.setStyleSheet(f"""
            QPushButton {{
                background: {settings['startmenu_hover']};
                color: {settings['startmenu_accent']};
                border: none;
                border-radius: {settings['border_radius']}px;
                padding: 4px 10px;
                font-size: {settings['font_size'] - 1}px;
                font-weight: bold;
            }}
            QPushButton:hover {{
                background: {settings['taskbar_active']};
            }}
        """)
        self.today_btn.clicked.connect(self._jump_today)
        header.addWidget(self.today_btn)
        root.addLayout(header)

        self.calendar = QCalendarWidget()
        self.calendar.setGridVisible(False)
        self.calendar.setVerticalHeaderFormat(QCalendarWidget.VerticalHeaderFormat.NoVerticalHeader)
        self.calendar.setMinimumSize(290, 220)
        self.calendar.setStyleSheet(f"""
            QCalendarWidget QWidget {{
                background: {settings['startmenu_bg']};
                color: {settings['startmenu_fg']};
                alternate-background-color: {settings['startmenu_bg']};
            }}
            QCalendarWidget QWidget#qt_calendar_navigationbar {{
                background: {settings['startmenu_hover']};
                border-radius: {settings['border_radius']}px;
                padding: 2px;
            }}
            QCalendarWidget QToolButton {{
                color: {settings['startmenu_fg']};
                background: transparent;
                border: none;
                border-radius: {settings['border_radius']}px;
                padding: 4px 6px;
                font-weight: bold;
                font-size: {settings['font_size']}px;
            }}
            QCalendarWidget QToolButton:hover {{
                background: {settings['taskbar_active']};
            }}
            QCalendarWidget QToolButton::menu-indicator {{
                image: none;
            }}
            QCalendarWidget QSpinBox {{
                background: {settings['startmenu_bg']};
                color: {settings['startmenu_fg']};
                border: 1px solid {settings['taskbar_active']};
                border-radius: {settings['border_radius']}px;
            }}
            QCalendarWidget QAbstractItemView:enabled {{
                background: {settings['startmenu_bg']};
                color: {settings['startmenu_fg']};
                selection-background-color: {settings['startmenu_accent']};
                selection-color: #11111b;
                font-size: {settings['font_size']}px;
                outline: 0;
            }}
            QCalendarWidget QAbstractItemView:disabled {{
                color: #6c7086;
            }}
            QCalendarWidget QMenu {{
                background: {settings['startmenu_bg']};
                color: {settings['startmenu_fg']};
                border: 1px solid {settings['startmenu_hover']};
            }}
        """)
        root.addWidget(self.calendar)
        self._jump_today()

    def _jump_today(self):
        today = QDate.currentDate()
        self.calendar.setSelectedDate(today)
        self.calendar.showToday()
        self.date_label.setText(time.strftime("%A, %d %b %Y"))

    def show_anchored(self, anchor_widget: QWidget, align_right_to_screen: bool = True, taskbar_top_y: int | None = None):
        self._jump_today()
        super().show_anchored(
            anchor_widget,
            align_right_to_screen=align_right_to_screen,
            taskbar_top_y=taskbar_top_y,
        )


# ---------------------------------------------------------------------------
# 2) Volume popup
# ---------------------------------------------------------------------------
class VolumePopup(TaskbarPopup):
    """Compact volume slider + Mute popup wired to async amixer callbacks."""

    def __init__(self, on_volume_change, on_mute_toggle, on_refresh=None, ewmh=None, parent=None):
        super().__init__(ewmh=ewmh, object_name="VolumePopup", parent=parent)
        self._on_volume_change = on_volume_change
        self._on_mute_toggle = on_mute_toggle
        self._on_refresh = on_refresh
        self._status = VolumeStatus(available=False, detail="Checking audio...")
        self._pending_percent: int | None = None

        self._debounce = QTimer(self)
        self._debounce.setSingleShot(True)
        self._debounce.setInterval(100)
        self._debounce.timeout.connect(self._flush_volume)

        self._build_ui()
        self.update_status(self._status)

    def _build_ui(self):
        self.setFixedWidth(260)
        root = QVBoxLayout(self)
        root.setContentsMargins(12, 10, 12, 12)
        root.setSpacing(10)

        header = QHBoxLayout()
        title = QLabel("Volume")
        title.setStyleSheet(f"""
            color: {settings['startmenu_fg']};
            font-size: {settings['font_size'] + 1}px;
            font-weight: bold;
        """)
        header.addWidget(title)
        header.addStretch()

        self.pct_label = QLabel("--")
        self.pct_label.setStyleSheet(f"""
            color: {settings['startmenu_accent']};
            font-size: {settings['font_size']}px;
            font-weight: bold;
        """)
        header.addWidget(self.pct_label)
        root.addLayout(header)

        controls = QHBoxLayout()
        controls.setSpacing(10)

        self.mute_btn = QPushButton("Mute")
        self.mute_btn.setFixedHeight(30)
        self.mute_btn.setMinimumWidth(82)
        self.mute_btn.setIconSize(QSize(16, 16))
        self.mute_btn.setCursor(Qt.CursorShape.PointingHandCursor)
        self.mute_btn.setStyleSheet(f"""
            QPushButton {{
                background: {settings['startmenu_hover']};
                color: {settings['startmenu_fg']};
                border: none;
                border-radius: {settings['border_radius']}px;
                padding: 0 10px;
                font-size: {settings['font_size'] - 1}px;
            }}
            QPushButton:hover {{
                background: {settings['taskbar_active']};
            }}
            QPushButton:disabled {{
                color: #6c7086;
            }}
        """)
        self.mute_btn.clicked.connect(self._on_mute_clicked)
        controls.addWidget(self.mute_btn)

        self.slider = QSlider(Qt.Orientation.Horizontal)
        self.slider.setRange(0, 100)
        self.slider.setCursor(Qt.CursorShape.PointingHandCursor)
        self.slider.setStyleSheet(f"""
            QSlider::groove:horizontal {{
                background: {settings['startmenu_hover']};
                height: 6px;
                border-radius: 3px;
            }}
            QSlider::sub-page:horizontal {{
                background: {settings['startmenu_accent']};
                height: 6px;
                border-radius: 3px;
            }}
            QSlider::handle:horizontal {{
                background: {settings['startmenu_fg']};
                width: 14px;
                height: 14px;
                margin: -4px 0;
                border-radius: 7px;
            }}
            QSlider::handle:horizontal:disabled {{
                background: #6c7086;
            }}
        """)
        self.slider.valueChanged.connect(self._on_slider_changed)
        self.slider.sliderReleased.connect(self._flush_volume)
        controls.addWidget(self.slider, stretch=1)
        root.addLayout(controls)

        self.detail_label = QLabel()
        self.detail_label.setStyleSheet(f"color: #a6adc8; font-size: {settings['font_size'] - 2}px;")
        self.detail_label.setWordWrap(True)
        root.addWidget(self.detail_label)

    def update_status(self, status: VolumeStatus):
        self._status = status
        if not status.available:
            self.pct_label.setText("Unavailable")
            self.slider.setEnabled(False)
            self.mute_btn.setEnabled(False)
            self.mute_btn.setText("Mute")
            self.mute_btn.setIcon(make_volume_icon(0, False, False))
            self.detail_label.setText(status.detail or "Audio device unavailable")
            self.detail_label.show()
            return

        self.slider.setEnabled(True)
        self.mute_btn.setEnabled(status.has_switch)
        self.slider.blockSignals(True)
        self.slider.setValue(status.percent)
        self.slider.blockSignals(False)

        self.pct_label.setText("Muted" if status.muted else f"{status.percent}%")
        self.mute_btn.setText("Unmute" if status.muted else "Mute")
        self.mute_btn.setIcon(make_volume_icon(status.percent, status.muted, True))
        self.detail_label.setText(f"Output: {status.control}")
        self.detail_label.show()

    def _on_slider_changed(self, value: int):
        if not self._status.available:
            return
        self.pct_label.setText("Muted" if self._status.muted else f"{value}%")
        self.mute_btn.setIcon(make_volume_icon(value, self._status.muted, True))
        self._pending_percent = value
        self._debounce.start()

    def _flush_volume(self):
        if self._pending_percent is None:
            return
        value = self._pending_percent
        self._pending_percent = None
        self._debounce.stop()
        self._on_volume_change(value)

    def _on_mute_clicked(self):
        if self._status.available:
            self._on_mute_toggle()

    def show_anchored(self, anchor_widget: QWidget, align_right_to_screen: bool = False, taskbar_top_y: int | None = None):
        if self._on_refresh:
            self._on_refresh()
        super().show_anchored(
            anchor_widget,
            align_right_to_screen=align_right_to_screen,
            taskbar_top_y=taskbar_top_y,
        )


# ---------------------------------------------------------------------------
# 3) Network popup
# ---------------------------------------------------------------------------
class NetworkPopup(TaskbarPopup):
    """Compact network quick-status popup with Wi-Fi toggle and Settings link."""

    def __init__(self, on_wifi_toggle, on_refresh=None, ewmh=None, parent=None):
        super().__init__(ewmh=ewmh, object_name="NetworkPopup", parent=parent)
        self._on_wifi_toggle = on_wifi_toggle
        self._on_refresh = on_refresh
        self._status = NetworkStatus(available=False, detail="Checking network...")
        self._build_ui()
        self.update_status(self._status)

    def _build_ui(self):
        self.setFixedWidth(280)
        root = QVBoxLayout(self)
        root.setContentsMargins(12, 10, 12, 12)
        root.setSpacing(10)

        header = QHBoxLayout()
        title = QLabel("Network")
        title.setStyleSheet(f"""
            color: {settings['startmenu_fg']};
            font-size: {settings['font_size'] + 1}px;
            font-weight: bold;
        """)
        header.addWidget(title)
        header.addStretch()

        self.state_label = QLabel("Checking")
        self.state_label.setStyleSheet(f"color: #a6adc8; font-size: {settings['font_size'] - 1}px; font-weight: bold;")
        header.addWidget(self.state_label)
        root.addLayout(header)

        self.detail_label = QLabel()
        self.detail_label.setStyleSheet(f"color: {settings['startmenu_fg']}; font-size: {settings['font_size']}px;")
        self.detail_label.setWordWrap(True)
        root.addWidget(self.detail_label)

        self.wifi_btn = QPushButton("Wi-Fi: Unavailable")
        self.wifi_btn.setFixedHeight(32)
        self.wifi_btn.setCursor(Qt.CursorShape.PointingHandCursor)
        self.wifi_btn.setStyleSheet(f"""
            QPushButton {{
                background: {settings['startmenu_hover']};
                color: {settings['startmenu_fg']};
                border: none;
                border-radius: {settings['border_radius']}px;
                padding: 0 12px;
                font-size: {settings['font_size']}px;
            }}
            QPushButton:hover {{
                background: {settings['taskbar_active']};
            }}
            QPushButton:disabled {{
                color: #6c7086;
            }}
        """)
        self.wifi_btn.clicked.connect(self._on_wifi_clicked)
        root.addWidget(self.wifi_btn)

        sep = QFrame()
        sep.setFrameShape(QFrame.Shape.HLine)
        sep.setStyleSheet(f"color: {settings['startmenu_hover']};")
        root.addWidget(sep)

        self.settings_btn = QPushButton("Open Network Settings")
        self.settings_btn.setFixedHeight(32)
        self.settings_btn.setCursor(Qt.CursorShape.PointingHandCursor)
        self.settings_btn.setStyleSheet(f"""
            QPushButton {{
                background: {settings['startmenu_accent']};
                color: #11111b;
                border: none;
                border-radius: {settings['border_radius']}px;
                padding: 0 12px;
                font-size: {settings['font_size']}px;
                font-weight: bold;
            }}
            QPushButton:hover {{
                background: #a6c8ff;
            }}
        """)
        self.settings_btn.clicked.connect(self._on_open_settings)
        root.addWidget(self.settings_btn)

    def update_status(self, status: NetworkStatus):
        self._status = status
        if not status.available:
            self.state_label.setText("Unavailable")
            self.state_label.setStyleSheet(f"color: #f38ba8; font-size: {settings['font_size'] - 1}px; font-weight: bold;")
            self.detail_label.setText(status.detail or "NetworkManager unavailable")
            self.wifi_btn.setText("Wi-Fi: Unavailable")
            self.wifi_btn.setEnabled(False)
            return

        if status.connected:
            self.state_label.setText("Connected")
            self.state_label.setStyleSheet(f"color: #a6e3a1; font-size: {settings['font_size'] - 1}px; font-weight: bold;")
            kind = "Wi-Fi" if status.conn_type == "wifi" else ("Ethernet" if status.conn_type == "ethernet" else "Network")
            self.detail_label.setText(f"{kind}: {status.detail}")
        else:
            self.state_label.setText("Disconnected")
            self.state_label.setStyleSheet(f"color: #f9e2af; font-size: {settings['font_size'] - 1}px; font-weight: bold;")
            self.detail_label.setText("No active connection")

        if status.wifi_available:
            self.wifi_btn.setEnabled(True)
            self.wifi_btn.setText("Turn Wi-Fi Off" if status.wifi_enabled else "Turn Wi-Fi On")
        else:
            self.wifi_btn.setEnabled(False)
            self.wifi_btn.setText("Wi-Fi: Unavailable")

    def _on_wifi_clicked(self):
        if self._status.available and self._status.wifi_available:
            self.wifi_btn.setEnabled(False)
            self._on_wifi_toggle(not self._status.wifi_enabled)

    def _on_open_settings(self):
        self.hide()
        open_network_settings()

    def show_anchored(self, anchor_widget: QWidget, align_right_to_screen: bool = False, taskbar_top_y: int | None = None):
        if self._on_refresh:
            self._on_refresh()
        super().show_anchored(
            anchor_widget,
            align_right_to_screen=align_right_to_screen,
            taskbar_top_y=taskbar_top_y,
        )


# ---------------------------------------------------------------------------
# Background worker runner (keeps taskbar UI completely non-blocking)
# ---------------------------------------------------------------------------
class StatusWorker(QObject):
    """Lightweight signal bridge for running shell status commands off-thread."""

    volume_updated = pyqtSignal(object)
    network_updated = pyqtSignal(object)

    def __init__(self, parent=None):
        super().__init__(parent)
        self._vol_lock = threading.Lock()
        self._vol_busy = False
        self._vol_pending_pct: int | None = None
        self._vol_pending_ctrl: str = "Master"
        self._net_lock = threading.Lock()
        self._net_busy = False

    def _run_volume_job(self, initial_fn):
        def _task():
            try:
                status = initial_fn()
                self.volume_updated.emit(status)
            except Exception as exc:
                self.volume_updated.emit(VolumeStatus(available=False, detail=str(exc)))

            while True:
                with self._vol_lock:
                    if self._vol_pending_pct is None:
                        self._vol_busy = False
                        return
                    pct = self._vol_pending_pct
                    ctrl = self._vol_pending_ctrl
                    self._vol_pending_pct = None
                try:
                    status = set_volume(pct, control=ctrl)
                    self.volume_updated.emit(status)
                except Exception as exc:
                    self.volume_updated.emit(VolumeStatus(available=False, detail=str(exc)))

        threading.Thread(target=_task, daemon=True).start()

    def refresh_volume(self):
        with self._vol_lock:
            if self._vol_busy:
                return
            self._vol_busy = True
        self._run_volume_job(query_volume)

    def set_volume(self, percent: int, control: str = "Master"):
        with self._vol_lock:
            self._vol_pending_ctrl = control
            if self._vol_busy:
                self._vol_pending_pct = percent
                return
            self._vol_busy = True
        self._run_volume_job(lambda: set_volume(percent, control=control))

    def toggle_mute(self, control: str = "Master"):
        with self._vol_lock:
            if self._vol_busy:
                return
            self._vol_busy = True
        self._run_volume_job(lambda: toggle_mute(control=control))

    def refresh_network(self):
        with self._net_lock:
            if self._net_busy:
                return
            self._net_busy = True

        def _task():
            try:
                status = query_network_status()
            except Exception as exc:
                status = NetworkStatus(available=False, detail=str(exc))
            finally:
                with self._net_lock:
                    self._net_busy = False
            self.network_updated.emit(status)

        threading.Thread(target=_task, daemon=True).start()

    def set_wifi(self, enabled: bool):
        with self._net_lock:
            if self._net_busy:
                return
            self._net_busy = True

        def _task():
            try:
                status = set_wifi_enabled(enabled)
            except Exception as exc:
                status = NetworkStatus(available=False, detail=str(exc))
            finally:
                with self._net_lock:
                    self._net_busy = False
            self.network_updated.emit(status)

        threading.Thread(target=_task, daemon=True).start()
