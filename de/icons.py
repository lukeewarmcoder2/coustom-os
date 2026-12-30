"""
Coustom OS — Crisp inline QPainter icons.

Eliminates missing-glyph boxes on minimal fonts (such as fonts-dejavu-core)
by drawing sharp 2x HiDPI vector icons directly with QPainter.
"""

from __future__ import annotations

from PyQt6.QtCore import QPointF, QRectF, Qt
from PyQt6.QtGui import QColor, QIcon, QPainter, QPainterPath, QPen, QPixmap

from config import settings


def _new_canvas(size: int) -> tuple[QPixmap, QPainter]:
    scale = 2
    pm = QPixmap(size * scale, size * scale)
    pm.fill(Qt.GlobalColor.transparent)
    pm.setDevicePixelRatio(scale)
    painter = QPainter(pm)
    painter.setRenderHint(QPainter.RenderHint.Antialiasing)
    return pm, painter


def _resolve_color(color: str | None) -> QColor:
    return QColor(color if color is not None else settings["taskbar_fg"])


def make_start_icon(color: str | None = None, size: int = 16) -> QIcon:
    """Four-pane rounded grid for the taskbar Start button."""
    fg = _resolve_color(color)
    pm, p = _new_canvas(size)
    p.setPen(Qt.PenStyle.NoPen)
    p.setBrush(fg)
    pad = size * 0.14
    gap = size * 0.10
    cell = (size - 2 * pad - gap) / 2.0
    for r in range(2):
        for c in range(2):
            p.drawRoundedRect(
                QRectF(pad + c * (cell + gap), pad + r * (cell + gap), cell, cell),
                1.0,
                1.0,
            )
    p.end()
    return QIcon(pm)


def make_search_icon(color: str | None = None, size: int = 16) -> QIcon:
    """Magnifying glass icon."""
    fg = _resolve_color(color)
    pm, p = _new_canvas(size)
    pen = QPen(fg, 1.5, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap)
    p.setPen(pen)
    p.setBrush(Qt.BrushStyle.NoBrush)
    s = size / 16.0
    p.drawEllipse(QRectF(2.5 * s, 2.5 * s, 8.0 * s, 8.0 * s))
    p.drawLine(QPointF(9.5 * s, 9.5 * s), QPointF(13.5 * s, 13.5 * s))
    p.end()
    return QIcon(pm)


def make_power_icon(color: str | None = None, size: int = 16) -> QIcon:
    """Standard power button glyph."""
    fg = _resolve_color(color)
    pm, p = _new_canvas(size)
    pen = QPen(fg, 1.6, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap)
    p.setPen(pen)
    p.setBrush(Qt.BrushStyle.NoBrush)
    s = size / 16.0
    p.drawArc(QRectF(2.8 * s, 3.3 * s, 10.4 * s, 10.4 * s), 125 * 16, 290 * 16)
    p.drawLine(QPointF(8.0 * s, 2.2 * s), QPointF(8.0 * s, 7.6 * s))
    p.end()
    return QIcon(pm)


def make_restart_icon(color: str | None = None, size: int = 16) -> QIcon:
    """Circular arrow restart icon."""
    fg = _resolve_color(color)
    pm, p = _new_canvas(size)
    pen = QPen(fg, 1.6, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin)
    p.setPen(pen)
    p.setBrush(Qt.BrushStyle.NoBrush)
    s = size / 16.0
    p.drawArc(QRectF(2.8 * s, 2.8 * s, 10.4 * s, 10.4 * s), 45 * 16, 295 * 16)
    head = QPainterPath()
    head.moveTo(10.0 * s, 1.9 * s)
    head.lineTo(12.2 * s, 4.4 * s)
    head.lineTo(9.0 * s, 4.8 * s)
    p.drawPath(head)
    p.end()
    return QIcon(pm)


def make_logout_icon(color: str | None = None, size: int = 16) -> QIcon:
    """Door frame with outward arrow."""
    fg = _resolve_color(color)
    pm, p = _new_canvas(size)
    pen = QPen(fg, 1.5, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin)
    p.setPen(pen)
    p.setBrush(Qt.BrushStyle.NoBrush)
    s = size / 16.0
    frame = QPainterPath()
    frame.moveTo(8.0 * s, 2.5 * s)
    frame.lineTo(3.2 * s, 2.5 * s)
    frame.lineTo(3.2 * s, 13.5 * s)
    frame.lineTo(8.0 * s, 13.5 * s)
    p.drawPath(frame)
    p.drawLine(QPointF(6.5 * s, 8.0 * s), QPointF(13.2 * s, 8.0 * s))
    arrow = QPainterPath()
    arrow.moveTo(10.6 * s, 5.4 * s)
    arrow.lineTo(13.4 * s, 8.0 * s)
    arrow.lineTo(10.6 * s, 10.6 * s)
    p.drawPath(arrow)
    p.end()
    return QIcon(pm)


def make_lock_icon(color: str | None = None, size: int = 16) -> QIcon:
    """Padlock icon."""
    fg = _resolve_color(color)
    pm, p = _new_canvas(size)
    pen = QPen(fg, 1.5, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin)
    p.setPen(pen)
    p.setBrush(Qt.BrushStyle.NoBrush)
    s = size / 16.0
    # Shackle
    shackle = QPainterPath()
    shackle.moveTo(5.2 * s, 7.2 * s)
    shackle.lineTo(5.2 * s, 5.0 * s)
    shackle.arcTo(QRectF(5.2 * s, 2.2 * s, 5.6 * s, 5.6 * s), 180, -180)
    shackle.lineTo(10.8 * s, 7.2 * s)
    p.drawPath(shackle)
    # Body
    p.setBrush(fg)
    p.setPen(Qt.PenStyle.NoPen)
    p.drawRoundedRect(QRectF(3.2 * s, 7.2 * s, 9.6 * s, 6.8 * s), 1.6 * s, 1.6 * s)
    p.end()
    return QIcon(pm)


def make_sleep_icon(color: str | None = None, size: int = 16) -> QIcon:
    """Crescent moon icon for suspend/sleep."""
    fg = _resolve_color(color)
    pm, p = _new_canvas(size)
    s = size / 16.0
    outer = QPainterPath()
    outer.addEllipse(QRectF(2.5 * s, 2.5 * s, 11.0 * s, 11.0 * s))
    cut = QPainterPath()
    cut.addEllipse(QRectF(6.2 * s, 1.4 * s, 9.6 * s, 9.6 * s))
    moon = outer.subtracted(cut)
    p.setPen(Qt.PenStyle.NoPen)
    p.setBrush(fg)
    p.drawPath(moon)
    p.end()
    return QIcon(pm)


def make_arrow_icon(direction: str, color: str | None = None, size: int = 16) -> QIcon:
    """Directional chevron ('left', 'right', 'up')."""
    fg = _resolve_color(color)
    pm, p = _new_canvas(size)
    pen = QPen(fg, 1.8, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin)
    p.setPen(pen)
    p.setBrush(Qt.BrushStyle.NoBrush)
    s = size / 16.0
    path = QPainterPath()
    if direction == "left":
        path.moveTo(10.2 * s, 3.2 * s)
        path.lineTo(5.4 * s, 8.0 * s)
        path.lineTo(10.2 * s, 12.8 * s)
    elif direction == "right":
        path.moveTo(5.8 * s, 3.2 * s)
        path.lineTo(10.6 * s, 8.0 * s)
        path.lineTo(5.8 * s, 12.8 * s)
    else:
        path.moveTo(3.2 * s, 10.2 * s)
        path.lineTo(8.0 * s, 5.4 * s)
        path.lineTo(12.8 * s, 10.2 * s)
    p.drawPath(path)
    p.end()
    return QIcon(pm)


def make_home_icon(color: str | None = None, size: int = 16) -> QIcon:
    """Simple house silhouette."""
    fg = _resolve_color(color)
    pm, p = _new_canvas(size)
    pen = QPen(fg, 1.5, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin)
    p.setPen(pen)
    p.setBrush(Qt.BrushStyle.NoBrush)
    s = size / 16.0
    roof = QPainterPath()
    roof.moveTo(2.4 * s, 8.2 * s)
    roof.lineTo(8.0 * s, 2.8 * s)
    roof.lineTo(13.6 * s, 8.2 * s)
    p.drawPath(roof)
    body = QPainterPath()
    body.moveTo(4.2 * s, 7.6 * s)
    body.lineTo(4.2 * s, 13.4 * s)
    body.lineTo(11.8 * s, 13.4 * s)
    body.lineTo(11.8 * s, 7.6 * s)
    p.drawPath(body)
    p.end()
    return QIcon(pm)


def make_status_dot_icon(active: bool, size: int = 12) -> QIcon:
    """Small circular active/inactive status dot."""
    pm, p = _new_canvas(size)
    color = QColor("#a6e3a1") if active else QColor("#6c7086")
    p.setPen(Qt.PenStyle.NoPen)
    p.setBrush(color)
    pad = size * 0.2
    p.drawEllipse(QRectF(pad, pad, size - 2 * pad, size - 2 * pad))
    p.end()
    return QIcon(pm)


def make_eye_icon(visible: bool, color: str | None = None, size: int = 16) -> QIcon:
    """Eye / eye-off icon for password visibility toggles."""
    fg = _resolve_color(color)
    pm, p = _new_canvas(size)
    pen = QPen(fg, 1.4, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap, Qt.PenJoinStyle.RoundJoin)
    p.setPen(pen)
    p.setBrush(Qt.BrushStyle.NoBrush)
    s = size / 16.0
    eye = QPainterPath()
    eye.moveTo(1.8 * s, 8.0 * s)
    eye.quadTo(8.0 * s, 2.2 * s, 14.2 * s, 8.0 * s)
    eye.quadTo(8.0 * s, 13.8 * s, 1.8 * s, 8.0 * s)
    p.drawPath(eye)
    p.setBrush(fg)
    p.setPen(Qt.PenStyle.NoPen)
    p.drawEllipse(QRectF(6.3 * s, 6.3 * s, 3.4 * s, 3.4 * s))
    if not visible:
        p.setPen(QPen(fg, 1.6, Qt.PenStyle.SolidLine, Qt.PenCapStyle.RoundCap))
        p.drawLine(QPointF(2.8 * s, 13.2 * s), QPointF(13.2 * s, 2.8 * s))
    p.end()
    return QIcon(pm)
