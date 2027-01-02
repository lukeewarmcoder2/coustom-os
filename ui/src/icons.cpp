#include "icons.hpp"

#include <QFileInfo>
#include <QFont>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QRadialGradient>

namespace coustom::icons {

namespace {

struct Canvas {
    QPixmap pm;
    QPainter p;

    explicit Canvas(int size) : pm(size * 2, size * 2) {
        pm.fill(Qt::transparent);
        pm.setDevicePixelRatio(2.0);
        p.begin(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    }

    QIcon finish() {
        p.end();
        return QIcon(pm);
    }
};

void drawSquircle(QPainter& p, int size, const QColor& top, const QColor& bot,
                  const QColor& rim = QColor(255, 255, 255, 55)) {
    const qreal s = size / 36.0;
    QRectF r(1.5 * s, 1.5 * s, 33.0 * s, 33.0 * s);
    QLinearGradient bg(0, 0, size, size);
    bg.setColorAt(0.0, top);
    bg.setColorAt(1.0, bot);
    p.setPen(Qt::NoPen);
    p.setBrush(bg);
    p.drawRoundedRect(r, 9.5 * s, 9.5 * s);

    // Subtle top specular sheen for physical glass feel.
    QLinearGradient sheen(0, r.top(), 0, r.top() + r.height() * 0.45);
    sheen.setColorAt(0.0, QColor(255, 255, 255, 58));
    sheen.setColorAt(1.0, QColor(255, 255, 255, 0));
    p.setBrush(sheen);
    p.drawRoundedRect(r.adjusted(0.8 * s, 0.8 * s, -0.8 * s, -r.height() * 0.52), 8.6 * s, 8.6 * s);

    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(rim, 0.9));
    p.drawRoundedRect(r, 9.5 * s, 9.5 * s);
}

QLinearGradient auroraGradient(qreal size) {
    QLinearGradient g(0, 0, size, size);
    g.setColorAt(0.0, QColor("#7dcfff"));
    g.setColorAt(0.55, QColor("#7aa2f7"));
    g.setColorAt(1.0, QColor("#bb9af7"));
    return g;
}

}  // namespace

QIcon brandMark(int size) {
    Canvas c(size);
    const qreal s = size / 16.0;
    c.p.setPen(Qt::NoPen);
    c.p.setBrush(auroraGradient(size));
    QPainterPath wing;
    wing.moveTo(8.0 * s, 1.4 * s);
    wing.lineTo(14.2 * s, 7.8 * s);
    wing.lineTo(8.0 * s, 14.6 * s);
    wing.lineTo(1.8 * s, 7.8 * s);
    wing.closeSubpath();
    c.p.drawPath(wing);

    c.p.setBrush(QColor("#0a0d16"));
    QPainterPath inner;
    inner.moveTo(8.0 * s, 4.9 * s);
    inner.lineTo(10.8 * s, 7.9 * s);
    inner.lineTo(8.0 * s, 10.9 * s);
    inner.lineTo(5.2 * s, 7.9 * s);
    inner.closeSubpath();
    c.p.drawPath(inner);

    c.p.setBrush(QColor("#7dcfff"));
    c.p.drawEllipse(QRectF(7.0 * s, 6.9 * s, 2.0 * s, 2.0 * s));
    return c.finish();
}

QIcon launcherGrid(const QColor& fg, int size) {
    Canvas c(size);
    const qreal s = size / 24.0;
    c.p.setPen(Qt::NoPen);
    const qreal dot = 4.0 * s;
    const qreal start = 4.0 * s;
    const qreal step = 6.0 * s;
    for (int r = 0; r < 3; ++r) {
        for (int col = 0; col < 3; ++col) {
            if (r == 0 && col == 0) c.p.setBrush(QColor("#7dcfff"));
            else if (r == 1 && col == 1) c.p.setBrush(QColor("#bb9af7"));
            else if (r == 2 && col == 2) c.p.setBrush(QColor("#73daca"));
            else if (r == 0 && col == 2) c.p.setBrush(QColor("#7aa2f7"));
            else c.p.setBrush(fg);
            c.p.drawRoundedRect(QRectF(start + col * step, start + r * step, dot, dot), 1.3 * s, 1.3 * s);
        }
    }
    return c.finish();
}

QIcon search(const QColor& fg, int size) {
    Canvas c(size);
    const qreal s = size / 16.0;
    c.p.setPen(QPen(fg, 1.5, Qt::SolidLine, Qt::RoundCap));
    c.p.setBrush(Qt::NoBrush);
    c.p.drawEllipse(QRectF(2.5 * s, 2.5 * s, 7.8 * s, 7.8 * s));
    c.p.drawLine(QPointF(9.3 * s, 9.3 * s), QPointF(13.5 * s, 13.5 * s));
    return c.finish();
}

QIcon wifi(const QColor& fg, bool connected, bool available, int size) {
    Canvas c(size);
    const qreal s = size / 16.0;
    const QColor col = !available ? QColor("#667091") : (connected ? fg : QColor("#8e98b8"));
    c.p.setPen(QPen(col, 1.45, Qt::SolidLine, Qt::RoundCap));
    c.p.setBrush(Qt::NoBrush);
    c.p.drawArc(QRectF(1.8 * s, 3.2 * s, 12.4 * s, 12.4 * s), 42 * 16, 96 * 16);
    c.p.drawArc(QRectF(4.2 * s, 5.8 * s, 7.6 * s, 7.6 * s), 42 * 16, 96 * 16);
    c.p.setPen(Qt::NoPen);
    c.p.setBrush(col);
    c.p.drawEllipse(QRectF(6.8 * s, 10.6 * s, 2.4 * s, 2.4 * s));
    if (!connected && available) {
        c.p.setPen(QPen(QColor("#f7768e"), 1.5, Qt::SolidLine, Qt::RoundCap));
        c.p.drawLine(QPointF(3.0 * s, 13.0 * s), QPointF(13.0 * s, 3.0 * s));
    }
    return c.finish();
}

QIcon ethernet(const QColor& fg, int size) {
    Canvas c(size);
    const qreal s = size / 16.0;
    c.p.setPen(QPen(fg, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    c.p.setBrush(Qt::NoBrush);
    c.p.drawRoundedRect(QRectF(2.8 * s, 2.8 * s, 10.4 * s, 7.6 * s), 1.8 * s, 1.8 * s);
    c.p.drawLine(QPointF(5.5 * s, 5.2 * s), QPointF(5.5 * s, 7.5 * s));
    c.p.drawLine(QPointF(8.0 * s, 5.2 * s), QPointF(8.0 * s, 7.5 * s));
    c.p.drawLine(QPointF(10.5 * s, 5.2 * s), QPointF(10.5 * s, 7.5 * s));
    c.p.drawLine(QPointF(8.0 * s, 10.4 * s), QPointF(8.0 * s, 13.2 * s));
    c.p.drawLine(QPointF(4.2 * s, 13.2 * s), QPointF(11.8 * s, 13.2 * s));
    return c.finish();
}

QIcon volume(const QColor& fg, int percent, bool muted, bool available, int size) {
    Canvas c(size);
    const qreal s = size / 16.0;
    const QColor base = available ? fg : QColor("#667091");
    QPainterPath cone;
    cone.moveTo(2.0 * s, 6.0 * s);
    cone.lineTo(5.0 * s, 6.0 * s);
    cone.lineTo(8.5 * s, 3.0 * s);
    cone.lineTo(8.5 * s, 13.0 * s);
    cone.lineTo(5.0 * s, 10.0 * s);
    cone.lineTo(2.0 * s, 10.0 * s);
    cone.closeSubpath();
    c.p.setPen(Qt::NoPen);
    c.p.setBrush(base);
    c.p.drawPath(cone);

    if (!available || muted) {
        c.p.setPen(QPen(available ? QColor("#f7768e") : QColor("#667091"), 1.5, Qt::SolidLine, Qt::RoundCap));
        c.p.drawLine(QPointF(10.5 * s, 6.0 * s), QPointF(13.8 * s, 10.0 * s));
        c.p.drawLine(QPointF(13.8 * s, 6.0 * s), QPointF(10.5 * s, 10.0 * s));
    } else {
        c.p.setPen(QPen(base, 1.35, Qt::SolidLine, Qt::RoundCap));
        c.p.setBrush(Qt::NoBrush);
        if (percent >= 1) {
            c.p.drawArc(QRectF(7.6 * s, 5.2 * s, 4.4 * s, 5.6 * s), -50 * 16, 100 * 16);
        }
        if (percent > 50) {
            c.p.drawArc(QRectF(6.8 * s, 3.0 * s, 7.8 * s, 10.0 * s), -50 * 16, 100 * 16);
        }
    }
    return c.finish();
}

QIcon battery(const QColor& fg, int percent, bool charging, int size) {
    Canvas c(size);
    const qreal s = size / 16.0;
    c.p.setPen(QPen(fg, 1.25));
    c.p.setBrush(Qt::NoBrush);
    c.p.drawRoundedRect(QRectF(1.8 * s, 4.4 * s, 10.8 * s, 7.2 * s), 1.6 * s, 1.6 * s);
    c.p.setPen(Qt::NoPen);
    c.p.setBrush(fg);
    c.p.drawRoundedRect(QRectF(13.2 * s, 6.3 * s, 1.4 * s, 3.4 * s), 0.7 * s, 0.7 * s);
    const qreal frac = qBound(0, percent, 100) / 100.0;
    QColor fill = charging ? QColor("#73daca") : (percent <= 20 ? QColor("#f7768e") : fg);
    c.p.setBrush(fill);
    c.p.drawRoundedRect(QRectF(3.2 * s, 5.8 * s, 8.0 * s * frac, 4.4 * s), 0.9 * s, 0.9 * s);
    return c.finish();
}

QIcon brightness(const QColor& fg, int size) {
    Canvas c(size);
    const qreal s = size / 16.0;
    c.p.setPen(QPen(fg, 1.35, Qt::SolidLine, Qt::RoundCap));
    c.p.setBrush(Qt::NoBrush);
    c.p.drawEllipse(QRectF(5.2 * s, 5.2 * s, 5.6 * s, 5.6 * s));
    for (int i = 0; i < 8; ++i) {
        c.p.save();
        c.p.translate(8.0 * s, 8.0 * s);
        c.p.rotate(i * 45.0);
        c.p.drawLine(QPointF(0, -6.2 * s), QPointF(0, -4.6 * s));
        c.p.restore();
    }
    return c.finish();
}

QIcon camera(const QColor& fg, int size) {
    Canvas c(size);
    const qreal s = size / 16.0;
    c.p.setPen(QPen(fg, 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    c.p.setBrush(Qt::NoBrush);
    c.p.drawRoundedRect(QRectF(1.8 * s, 4.4 * s, 12.4 * s, 8.6 * s), 1.8 * s, 1.8 * s);
    c.p.drawLine(QPointF(5.4 * s, 4.4 * s), QPointF(6.5 * s, 2.8 * s));
    c.p.drawLine(QPointF(6.5 * s, 2.8 * s), QPointF(9.5 * s, 2.8 * s));
    c.p.drawLine(QPointF(9.5 * s, 2.8 * s), QPointF(10.6 * s, 4.4 * s));
    c.p.drawEllipse(QRectF(5.8 * s, 6.5 * s, 4.4 * s, 4.4 * s));
    return c.finish();
}

QIcon sliders(const QColor& fg, int size) {
    Canvas c(size);
    const qreal s = size / 16.0;
    c.p.setPen(QPen(fg, 1.35, Qt::SolidLine, Qt::RoundCap));
    c.p.drawLine(QPointF(2.2 * s, 5.2 * s), QPointF(13.8 * s, 5.2 * s));
    c.p.drawLine(QPointF(2.2 * s, 10.8 * s), QPointF(13.8 * s, 10.8 * s));
    c.p.setPen(Qt::NoPen);
    c.p.setBrush(fg);
    c.p.drawEllipse(QPointF(10.2 * s, 5.2 * s), 2.1 * s, 2.1 * s);
    c.p.drawEllipse(QPointF(5.8 * s, 10.8 * s), 2.1 * s, 2.1 * s);
    return c.finish();
}

QIcon terminal(int size) {
    Canvas c(size);
    const qreal s = size / 36.0;
    drawSquircle(c.p, size, QColor("#252b42"), QColor("#0d101c"), QColor(125, 207, 255, 110));
    // Window control micro-dots (subtle handcrafted detail).
    c.p.setPen(Qt::NoPen);
    c.p.setBrush(QColor("#f7768e"));
    c.p.drawEllipse(QRectF(6.5 * s, 6.6 * s, 2.2 * s, 2.2 * s));
    c.p.setBrush(QColor("#e0af68"));
    c.p.drawEllipse(QRectF(10.0 * s, 6.6 * s, 2.2 * s, 2.2 * s));
    c.p.setBrush(QColor("#73daca"));
    c.p.drawEllipse(QRectF(13.5 * s, 6.6 * s, 2.2 * s, 2.2 * s));

    c.p.setPen(QPen(QColor("#7dcfff"), 2.4 * s, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    c.p.setBrush(Qt::NoBrush);
    QPainterPath chev;
    chev.moveTo(9.0 * s, 14.5 * s);
    chev.lineTo(15.2 * s, 19.5 * s);
    chev.lineTo(9.0 * s, 24.5 * s);
    c.p.drawPath(chev);
    c.p.setPen(QPen(QColor("#bb9af7"), 2.4 * s, Qt::SolidLine, Qt::RoundCap));
    c.p.drawLine(QPointF(17.5 * s, 24.5 * s), QPointF(26.0 * s, 24.5 * s));
    return c.finish();
}

QIcon files(int size) {
    Canvas c(size);
    const qreal s = size / 36.0;
    drawSquircle(c.p, size, QColor("#2a4f96"), QColor("#182c58"), QColor(125, 207, 255, 95));
    // Back folder tab
    c.p.setPen(Qt::NoPen);
    c.p.setBrush(QColor("#5b8def"));
    c.p.drawRoundedRect(QRectF(6.2 * s, 8.2 * s, 10.2 * s, 5.2 * s), 2.2 * s, 2.2 * s);
    c.p.drawRoundedRect(QRectF(6.2 * s, 10.4 * s, 23.6 * s, 16.8 * s), 3.6 * s, 3.6 * s);
    // Paper sheet peeking out
    c.p.setBrush(QColor("#e8eefc"));
    c.p.drawRoundedRect(QRectF(8.6 * s, 11.4 * s, 18.8 * s, 4.5 * s), 1.4 * s, 1.4 * s);
    // Front luminous flap
    QLinearGradient flap(0, 14.0 * s, size, 28.0 * s);
    flap.setColorAt(0.0, QColor("#89ddff"));
    flap.setColorAt(1.0, QColor("#5d9bff"));
    c.p.setBrush(flap);
    c.p.drawRoundedRect(QRectF(6.2 * s, 14.0 * s, 23.6 * s, 13.6 * s), 3.6 * s, 3.6 * s);
    // Soft embossed handle bar
    c.p.setBrush(QColor(12, 24, 52, 75));
    c.p.drawRoundedRect(QRectF(14.0 * s, 19.6 * s, 8.0 * s, 2.0 * s), 1.0 * s, 1.0 * s);
    return c.finish();
}

QIcon browser(int size) {
    Canvas c(size);
    const qreal s = size / 36.0;
    drawSquircle(c.p, size, QColor("#18a5b8"), QColor("#3f51b5"), QColor(125, 207, 255, 115));
    // Compass outer ring
    c.p.setPen(QPen(QColor(255, 255, 255, 210), 1.5 * s));
    c.p.setBrush(QColor(255, 255, 255, 24));
    c.p.drawEllipse(QRectF(7.2 * s, 7.2 * s, 21.6 * s, 21.6 * s));
    // North needle (coral/magenta)
    QPainterPath north;
    north.moveTo(23.2 * s, 12.8 * s);
    north.lineTo(19.6 * s, 19.6 * s);
    north.lineTo(16.4 * s, 16.4 * s);
    north.closeSubpath();
    c.p.setPen(Qt::NoPen);
    c.p.setBrush(QColor("#ff7a93"));
    c.p.drawPath(north);
    // South needle (crisp white)
    QPainterPath south;
    south.moveTo(12.8 * s, 23.2 * s);
    south.lineTo(16.4 * s, 16.4 * s);
    south.lineTo(19.6 * s, 19.6 * s);
    south.closeSubpath();
    c.p.setBrush(QColor("#f1f5ff"));
    c.p.drawPath(south);
    c.p.setBrush(QColor("#0c0e18"));
    c.p.drawEllipse(QRectF(17.1 * s, 17.1 * s, 1.8 * s, 1.8 * s));
    return c.finish();
}

QIcon editor(int size) {
    Canvas c(size);
    const qreal s = size / 36.0;
    drawSquircle(c.p, size, QColor("#2c344f"), QColor("#181d2e"), QColor(158, 206, 106, 95));
    // Document sheet
    c.p.setPen(Qt::NoPen);
    c.p.setBrush(QColor("#eef1fa"));
    c.p.drawRoundedRect(QRectF(8.4 * s, 6.4 * s, 19.2 * s, 23.2 * s), 3.0 * s, 3.0 * s);
    // Text lines
    c.p.setBrush(QColor("#7aa2f7"));
    c.p.drawRoundedRect(QRectF(11.4 * s, 10.6 * s, 10.0 * s, 1.8 * s), 0.9 * s, 0.9 * s);
    c.p.setBrush(QColor("#9aa3c2"));
    c.p.drawRoundedRect(QRectF(11.4 * s, 14.8 * s, 13.0 * s, 1.6 * s), 0.8 * s, 0.8 * s);
    c.p.drawRoundedRect(QRectF(11.4 * s, 18.6 * s, 11.4 * s, 1.6 * s), 0.8 * s, 0.8 * s);
    c.p.drawRoundedRect(QRectF(11.4 * s, 22.4 * s, 8.2 * s, 1.6 * s), 0.8 * s, 0.8 * s);
    // Pencil accent diagonal
    c.p.save();
    c.p.translate(24.0 * s, 21.5 * s);
    c.p.rotate(-42.0);
    c.p.setBrush(QColor("#73daca"));
    c.p.drawRoundedRect(QRectF(-2.2 * s, -7.2 * s, 4.4 * s, 12.0 * s), 1.4 * s, 1.4 * s);
    c.p.setBrush(QColor("#e0af68"));
    QPainterPath tip;
    tip.moveTo(-2.2 * s, 4.6 * s);
    tip.lineTo(2.2 * s, 4.6 * s);
    tip.lineTo(0, 8.0 * s);
    tip.closeSubpath();
    c.p.drawPath(tip);
    c.p.restore();
    return c.finish();
}

QIcon settings(int size) {
    Canvas c(size);
    const qreal s = size / 36.0;
    drawSquircle(c.p, size, QColor("#39405e"), QColor("#1b1f31"), QColor(187, 154, 247, 90));
    // Two macOS-style layered gear rings
    c.p.setPen(QPen(QColor("#c7d0f0"), 2.6 * s, Qt::SolidLine, Qt::RoundCap));
    c.p.setBrush(Qt::NoBrush);
    for (int i = 0; i < 8; ++i) {
        c.p.save();
        c.p.translate(18.0 * s, 18.0 * s);
        c.p.rotate(i * 45.0);
        c.p.drawLine(QPointF(0, -11.4 * s), QPointF(0, -8.5 * s));
        c.p.restore();
    }
    c.p.setPen(QPen(QColor("#e4e8f7"), 2.6 * s));
    c.p.drawEllipse(QRectF(10.6 * s, 10.6 * s, 14.8 * s, 14.8 * s));
    c.p.setPen(Qt::NoPen);
    c.p.setBrush(auroraGradient(size));
    c.p.drawEllipse(QRectF(14.5 * s, 14.5 * s, 7.0 * s, 7.0 * s));
    return c.finish();
}

QIcon code(int size) {
    Canvas c(size);
    const qreal s = size / 36.0;
    drawSquircle(c.p, size, QColor("#6e44c2"), QColor("#2a1d4f"), QColor(187, 154, 247, 115));
    c.p.setPen(QPen(QColor("#e4e8f7"), 2.3 * s, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    c.p.setBrush(Qt::NoBrush);
    QPainterPath l;
    l.moveTo(13.2 * s, 12.2 * s);
    l.lineTo(7.8 * s, 18.0 * s);
    l.lineTo(13.2 * s, 23.8 * s);
    c.p.drawPath(l);
    QPainterPath r;
    r.moveTo(22.8 * s, 12.2 * s);
    r.lineTo(28.2 * s, 18.0 * s);
    r.lineTo(22.8 * s, 23.8 * s);
    c.p.drawPath(r);
    c.p.setPen(QPen(QColor("#7dcfff"), 2.2 * s, Qt::SolidLine, Qt::RoundCap));
    c.p.drawLine(QPointF(20.0 * s, 10.6 * s), QPointF(16.0 * s, 25.4 * s));
    return c.finish();
}

QIcon monitor(int size) {
    Canvas c(size);
    const qreal s = size / 36.0;
    drawSquircle(c.p, size, QColor("#183c47"), QColor("#0d1f29"), QColor(115, 218, 202, 115));
    // Subtle grid lines
    c.p.setPen(QPen(QColor(115, 218, 202, 42), 0.9 * s));
    c.p.drawLine(QPointF(7 * s, 18 * s), QPointF(29 * s, 18 * s));
    c.p.drawLine(QPointF(18 * s, 8 * s), QPointF(18 * s, 28 * s));
    // Pulse wave
    QPainterPath pulse;
    pulse.moveTo(6.5 * s, 20.0 * s);
    pulse.lineTo(11.8 * s, 20.0 * s);
    pulse.lineTo(14.8 * s, 11.4 * s);
    pulse.lineTo(18.6 * s, 24.8 * s);
    pulse.lineTo(22.0 * s, 15.6 * s);
    pulse.lineTo(24.4 * s, 20.0 * s);
    pulse.lineTo(29.5 * s, 20.0 * s);
    c.p.setPen(QPen(QColor("#73daca"), 2.3 * s, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    c.p.setBrush(Qt::NoBrush);
    c.p.drawPath(pulse);
    return c.finish();
}

QIcon music(int size) {
    Canvas c(size);
    const qreal s = size / 36.0;
    drawSquircle(c.p, size, QColor("#f7768e"), QColor("#9d4edd"), QColor(255, 200, 215, 110));
    c.p.setPen(Qt::NoPen);
    c.p.setBrush(QColor("#ffffff"));
    c.p.drawEllipse(QRectF(9.0 * s, 21.0 * s, 6.2 * s, 5.2 * s));
    c.p.drawEllipse(QRectF(20.0 * s, 19.0 * s, 6.2 * s, 5.2 * s));
    c.p.drawRect(QRectF(13.6 * s, 11.2 * s, 2.0 * s, 12.2 * s));
    c.p.drawRect(QRectF(24.6 * s, 9.2 * s, 2.0 * s, 12.2 * s));
    QPainterPath beam;
    beam.moveTo(13.6 * s, 11.2 * s);
    beam.lineTo(26.6 * s, 8.6 * s);
    beam.lineTo(26.6 * s, 12.0 * s);
    beam.lineTo(13.6 * s, 14.6 * s);
    beam.closeSubpath();
    c.p.drawPath(beam);
    return c.finish();
}

QIcon notes(int size) {
    Canvas c(size);
    const qreal s = size / 36.0;
    drawSquircle(c.p, size, QColor("#e8c170"), QColor("#d98b3a"), QColor(255, 240, 200, 120));
    c.p.setPen(Qt::NoPen);
    c.p.setBrush(QColor("#fffdf7"));
    c.p.drawRoundedRect(QRectF(8.2 * s, 7.6 * s, 19.6 * s, 20.8 * s), 3.2 * s, 3.2 * s);
    c.p.setBrush(QColor(180, 130, 50, 110));
    c.p.drawRoundedRect(QRectF(11.4 * s, 12.2 * s, 13.2 * s, 1.8 * s), 0.9 * s, 0.9 * s);
    c.p.drawRoundedRect(QRectF(11.4 * s, 16.8 * s, 11.0 * s, 1.8 * s), 0.9 * s, 0.9 * s);
    c.p.drawRoundedRect(QRectF(11.4 * s, 21.4 * s, 8.5 * s, 1.8 * s), 0.9 * s, 0.9 * s);
    return c.finish();
}

QIcon calculator(int size) {
    Canvas c(size);
    const qreal s = size / 36.0;
    drawSquircle(c.p, size, QColor("#2a314a"), QColor("#151929"), QColor(125, 207, 255, 95));
    // Display strip
    c.p.setPen(Qt::NoPen);
    c.p.setBrush(QColor("#0d1120"));
    c.p.drawRoundedRect(QRectF(7.6 * s, 7.2 * s, 20.8 * s, 6.2 * s), 2.0 * s, 2.0 * s);
    c.p.setBrush(QColor("#7dcfff"));
    c.p.drawRoundedRect(QRectF(19.0 * s, 9.4 * s, 7.0 * s, 1.8 * s), 0.9 * s, 0.9 * s);
    // 3x3 tactile keypad grid (exact spacing u = 6.2s, btn = 5.0s)
    for (int r = 0; r < 3; ++r) {
        for (int col = 0; col < 3; ++col) {
            const qreal bx = 7.8 * s + col * 7.2 * s;
            const qreal by = 15.6 * s + r * 4.8 * s;
            if (col == 2 && r == 2) c.p.setBrush(QColor("#bb9af7"));
            else if (col == 2) c.p.setBrush(QColor("#7dcfff"));
            else c.p.setBrush(QColor(228, 232, 247, 175));
            c.p.drawRoundedRect(QRectF(bx, by, 5.6 * s, 3.6 * s), 1.3 * s, 1.3 * s);
        }
    }
    return c.finish();
}

QIcon sysinfo(int size) {
    Canvas c(size);
    const qreal s = size / 36.0;
    drawSquircle(c.p, size, QColor("#2980b9"), QColor("#182c58"), QColor(125, 207, 255, 115));
    c.p.setPen(QPen(QColor("#ffffff"), 2.0 * s));
    c.p.setBrush(Qt::NoBrush);
    c.p.drawEllipse(QRectF(8.2 * s, 8.2 * s, 19.6 * s, 19.6 * s));
    c.p.setPen(Qt::NoPen);
    c.p.setBrush(QColor("#7dcfff"));
    c.p.drawEllipse(QRectF(16.4 * s, 12.4 * s, 3.2 * s, 3.2 * s));
    c.p.setBrush(QColor("#ffffff"));
    c.p.drawRoundedRect(QRectF(16.6 * s, 17.4 * s, 2.8 * s, 7.6 * s), 1.3 * s, 1.3 * s);
    return c.finish();
}

QIcon installer(int size) {
    Canvas c(size);
    const qreal s = size / 36.0;
    drawSquircle(c.p, size, QColor("#2ac3de"), QColor("#7353d9"), QColor(255, 255, 255, 95));
    // Disk drive tray
    c.p.setPen(Qt::NoPen);
    c.p.setBrush(QColor(255, 255, 255, 225));
    c.p.drawRoundedRect(QRectF(7.6 * s, 21.4 * s, 20.8 * s, 6.4 * s), 2.4 * s, 2.4 * s);
    c.p.setBrush(QColor("#73daca"));
    c.p.drawEllipse(QRectF(23.6 * s, 23.6 * s, 2.2 * s, 2.2 * s));
    // Down arrow
    c.p.setPen(QPen(QColor("#ffffff"), 2.5 * s, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    c.p.drawLine(QPointF(18.0 * s, 7.8 * s), QPointF(18.0 * s, 17.8 * s));
    QPainterPath arrow;
    arrow.moveTo(13.0 * s, 13.6 * s);
    arrow.lineTo(18.0 * s, 18.4 * s);
    arrow.lineTo(23.0 * s, 13.6 * s);
    c.p.drawPath(arrow);
    return c.finish();
}

QIcon lock(const QColor& fg, int size) {
    Canvas c(size);
    const qreal s = size / 16.0;
    c.p.setPen(QPen(fg, 1.45, Qt::SolidLine, Qt::RoundCap));
    c.p.setBrush(Qt::NoBrush);
    QPainterPath sh;
    sh.moveTo(5.2 * s, 7.2 * s);
    sh.lineTo(5.2 * s, 5.0 * s);
    sh.arcTo(QRectF(5.2 * s, 2.2 * s, 5.6 * s, 5.6 * s), 180, -180);
    sh.lineTo(10.8 * s, 7.2 * s);
    c.p.drawPath(sh);
    c.p.setPen(Qt::NoPen);
    c.p.setBrush(fg);
    c.p.drawRoundedRect(QRectF(3.3 * s, 7.2 * s, 9.4 * s, 6.6 * s), 1.6 * s, 1.6 * s);
    return c.finish();
}

QIcon sleep(const QColor& fg, int size) {
    Canvas c(size);
    const qreal s = size / 16.0;
    QPainterPath outer;
    outer.addEllipse(QRectF(2.5 * s, 2.5 * s, 11.0 * s, 11.0 * s));
    QPainterPath cut;
    cut.addEllipse(QRectF(6.2 * s, 1.4 * s, 9.6 * s, 9.6 * s));
    c.p.setPen(Qt::NoPen);
    c.p.setBrush(fg);
    c.p.drawPath(outer.subtracted(cut));
    return c.finish();
}

QIcon logout(const QColor& fg, int size) {
    Canvas c(size);
    const qreal s = size / 16.0;
    c.p.setPen(QPen(fg, 1.45, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    c.p.setBrush(Qt::NoBrush);
    QPainterPath frame;
    frame.moveTo(8.0 * s, 2.5 * s);
    frame.lineTo(3.2 * s, 2.5 * s);
    frame.lineTo(3.2 * s, 13.5 * s);
    frame.lineTo(8.0 * s, 13.5 * s);
    c.p.drawPath(frame);
    c.p.drawLine(QPointF(6.5 * s, 8.0 * s), QPointF(13.2 * s, 8.0 * s));
    QPainterPath arrow;
    arrow.moveTo(10.6 * s, 5.4 * s);
    arrow.lineTo(13.4 * s, 8.0 * s);
    arrow.lineTo(10.6 * s, 10.6 * s);
    c.p.drawPath(arrow);
    return c.finish();
}

QIcon restart(const QColor& fg, int size) {
    Canvas c(size);
    const qreal s = size / 16.0;
    c.p.setPen(QPen(fg, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    c.p.setBrush(Qt::NoBrush);
    c.p.drawArc(QRectF(2.8 * s, 2.8 * s, 10.4 * s, 10.4 * s), 45 * 16, 295 * 16);
    QPainterPath head;
    head.moveTo(10.0 * s, 1.9 * s);
    head.lineTo(12.2 * s, 4.4 * s);
    head.lineTo(9.0 * s, 4.8 * s);
    c.p.drawPath(head);
    return c.finish();
}

QIcon power(const QColor& fg, int size) {
    Canvas c(size);
    const qreal s = size / 16.0;
    c.p.setPen(QPen(fg, 1.5, Qt::SolidLine, Qt::RoundCap));
    c.p.setBrush(Qt::NoBrush);
    c.p.drawArc(QRectF(2.8 * s, 3.3 * s, 10.4 * s, 10.4 * s), 125 * 16, 290 * 16);
    c.p.drawLine(QPointF(8.0 * s, 2.2 * s), QPointF(8.0 * s, 7.6 * s));
    return c.finish();
}

QIcon appIcon(const QString& name, const QString& iconName, const QString& category, int size) {
    // 1. Prefer bespoke unified Coustom squircle icons first so every built-in app
    //    shares identical superellipse geometry, specular sheen, and rim lighting.
    const QString low = name.toLower();
    if (low.contains("calc")) return calculator(size);
    if (low.contains("term") || low.contains("shell") || low.contains("console") || low.contains("alacritty")) {
        return terminal(size);
    }
    if (low.contains("file") || low.contains("dolphin") || low.contains("thunar") || low.contains("nautilus")) {
        return files(size);
    }
    if (low.contains("falkon") || low.contains("firefox") || low.contains("chrom") || low.contains("browser") || low.contains("web")) {
        return browser(size);
    }
    if (low.contains("mousepad") || low.contains("edit") || low.contains("text") || low.contains("kate") || low.contains("gedit")) {
        return editor(size);
    }
    if (low.contains("setting") || low.contains("pref") || low.contains("control")) {
        return settings(size);
    }
    if (low.contains("install")) {
        return installer(size);
    }
    if (low.contains("blood") || low.contains("code") || low.contains("ide") || low.contains("dev") || low.contains("vim")) {
        return code(size);
    }
    if (low.contains("monitor") || low.contains("htop") || low.contains("top") || low.contains("task")) {
        return monitor(size);
    }
    if (low.contains("music") || low.contains("audio") || low.contains("mpv") || low.contains("vlc") || low.contains("media")) {
        return music(size);
    }
    if (low.contains("note") || low.contains("write")) {
        return notes(size);
    }
    if (low.contains("info") || low.contains("about") || low.contains("sys")) {
        return sysinfo(size);
    }

    // 2. For third-party apps, fall back to real freedesktop theme icons.
    if (!iconName.isEmpty()) {
        if (QFileInfo::exists(iconName)) {
            QIcon fileIcon(iconName);
            if (!fileIcon.isNull()) return fileIcon;
        }
        const QIcon themed = QIcon::fromTheme(iconName);
        if (!themed.isNull()) return themed;
    }

    const QString cat = category.toLower();
    if (cat.contains("network")) return browser(size);
    if (cat.contains("development")) return code(size);
    if (cat.contains("audio") || cat.contains("video")) return music(size);
    if (cat.contains("office")) return notes(size);
    if (cat.contains("settings")) return settings(size);
    if (cat.contains("utility")) return editor(size);
    if (cat.contains("system")) return monitor(size);

    // 3. Fallback tasteful squircle monogram (only when nothing else matches).
    Canvas c(size);
    drawSquircle(c.p, size, QColor("#5d84e8"), QColor("#7b5cc9"), QColor(255, 255, 255, 65));
    const QString ch = name.trimmed().isEmpty() ? "?" : name.trimmed().left(1).toUpper();
    QFont f = c.p.font();
    f.setBold(true);
    f.setPixelSize(qRound(size * 0.44));
    c.p.setFont(f);
    c.p.setPen(QColor("#f5f7ff"));
    c.p.drawText(QRectF(0, 0, size, size), Qt::AlignCenter, ch);
    return c.finish();
}

}  // namespace coustom::icons
