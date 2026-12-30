#include "icons.hpp"

#include <QFont>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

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
    }

    QIcon finish() {
        p.end();
        return QIcon(pm);
    }
};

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
    // Sleek Garuda-inspired wing/diamond emblem inside a soft ring.
    c.p.setPen(Qt::NoPen);
    c.p.setBrush(auroraGradient(size));
    QPainterPath diamond;
    diamond.moveTo(8.0 * s, 1.5 * s);
    diamond.lineTo(14.0 * s, 8.0 * s);
    diamond.lineTo(8.0 * s, 14.5 * s);
    diamond.lineTo(2.0 * s, 8.0 * s);
    diamond.closeSubpath();
    c.p.drawPath(diamond);

    c.p.setBrush(QColor("#0c0e18"));
    c.p.drawEllipse(QRectF(5.5 * s, 5.5 * s, 5.0 * s, 5.0 * s));
    return c.finish();
}

QIcon launcherGrid(const QColor& fg, int size) {
    Canvas c(size);
    const qreal s = size / 24.0;
    c.p.setPen(Qt::NoPen);
    const qreal dot = 3.6 * s;
    const qreal start = 4.6 * s;
    const qreal step = 5.6 * s;
    for (int r = 0; r < 3; ++r) {
        for (int col = 0; col < 3; ++col) {
            if ((r == 0 && col == 0) || (r == 2 && col == 2)) {
                c.p.setBrush(QColor("#7dcfff"));
            } else if (r == 1 && col == 1) {
                c.p.setBrush(QColor("#bb9af7"));
            } else {
                c.p.setBrush(fg);
            }
            c.p.drawEllipse(QRectF(start + col * step, start + r * step, dot, dot));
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

QIcon terminal(int size) {
    Canvas c(size);
    const qreal s = size / 28.0;
    QLinearGradient bg(0, 0, size, size);
    bg.setColorAt(0.0, QColor("#1f2438"));
    bg.setColorAt(1.0, QColor("#111422"));
    c.p.setPen(QPen(QColor(125, 207, 255, 110), 1.2));
    c.p.setBrush(bg);
    c.p.drawRoundedRect(QRectF(2.0 * s, 2.0 * s, 24.0 * s, 24.0 * s), 7.0 * s, 7.0 * s);

    c.p.setPen(QPen(QColor("#7dcfff"), 2.0 * s, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    c.p.setBrush(Qt::NoBrush);
    QPainterPath chev;
    chev.moveTo(8.0 * s, 10.0 * s);
    chev.lineTo(13.0 * s, 14.0 * s);
    chev.lineTo(8.0 * s, 18.0 * s);
    c.p.drawPath(chev);
    c.p.setPen(QPen(QColor("#bb9af7"), 2.0 * s, Qt::SolidLine, Qt::RoundCap));
    c.p.drawLine(QPointF(14.5 * s, 18.0 * s), QPointF(20.0 * s, 18.0 * s));
    return c.finish();
}

QIcon files(int size) {
    Canvas c(size);
    const qreal s = size / 28.0;
    c.p.setPen(Qt::NoPen);
    c.p.setBrush(QColor("#5b8def"));
    QPainterPath back;
    back.addRoundedRect(QRectF(2.5 * s, 5.5 * s, 23.0 * s, 18.0 * s), 4.0 * s, 4.0 * s);
    c.p.drawPath(back);
    c.p.drawRoundedRect(QRectF(2.5 * s, 3.8 * s, 10.5 * s, 5.0 * s), 2.5 * s, 2.5 * s);

    QLinearGradient frontGrad(0, 9.0 * s, size, 24.0 * s);
    frontGrad.setColorAt(0.0, QColor("#7dcfff"));
    frontGrad.setColorAt(1.0, QColor("#7aa2f7"));
    c.p.setBrush(frontGrad);
    c.p.drawRoundedRect(QRectF(2.5 * s, 9.2 * s, 23.0 * s, 14.5 * s), 4.0 * s, 4.0 * s);
    return c.finish();
}

QIcon settings(int size) {
    Canvas c(size);
    const qreal s = size / 28.0;
    QLinearGradient bg(0, 0, size, size);
    bg.setColorAt(0.0, QColor("#2a2f4a"));
    bg.setColorAt(1.0, QColor("#191d30"));
    c.p.setPen(QPen(QColor(255, 255, 255, 40), 1.0));
    c.p.setBrush(bg);
    c.p.drawRoundedRect(QRectF(2.0 * s, 2.0 * s, 24.0 * s, 24.0 * s), 7.0 * s, 7.0 * s);

    c.p.setPen(QPen(QColor("#e4e8f7"), 2.0 * s));
    c.p.setBrush(Qt::NoBrush);
    c.p.drawEllipse(QRectF(9.0 * s, 9.0 * s, 10.0 * s, 10.0 * s));
    c.p.setPen(QPen(QColor("#bb9af7"), 2.4 * s, Qt::SolidLine, Qt::RoundCap));
    for (int i = 0; i < 8; ++i) {
        c.p.save();
        c.p.translate(14.0 * s, 14.0 * s);
        c.p.rotate(i * 45.0);
        c.p.drawLine(QPointF(0, -8.5 * s), QPointF(0, -6.5 * s));
        c.p.restore();
    }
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

QIcon appBadge(const QString& name, const QString& category, int size) {
    Canvas c(size);
    const qreal s = size / 34.0;
    QColor c1("#7aa2f7"), c2("#bb9af7");
    if (category.contains("System", Qt::CaseInsensitive) || category.contains("Settings", Qt::CaseInsensitive)) {
        c1 = QColor("#7dcfff");
        c2 = QColor("#2ac3de");
    } else if (category.contains("Network", Qt::CaseInsensitive)) {
        c1 = QColor("#73daca");
        c2 = QColor("#7aa2f7");
    } else if (category.contains("Development", Qt::CaseInsensitive)) {
        c1 = QColor("#bb9af7");
        c2 = QColor("#f7768e");
    } else if (category.contains("Audio", Qt::CaseInsensitive) || category.contains("Video", Qt::CaseInsensitive)) {
        c1 = QColor("#ff9e64");
        c2 = QColor("#f7768e");
    } else if (category.contains("Utility", Qt::CaseInsensitive) || category.contains("Office", Qt::CaseInsensitive)) {
        c1 = QColor("#9ece6a");
        c2 = QColor("#73daca");
    }
    QLinearGradient g(0, 0, size, size);
    g.setColorAt(0.0, c1);
    g.setColorAt(1.0, c2);
    c.p.setPen(QPen(QColor(255, 255, 255, 42), 1.0));
    c.p.setBrush(g);
    c.p.drawRoundedRect(QRectF(1.5 * s, 1.5 * s, 31.0 * s, 31.0 * s), 9.0 * s, 9.0 * s);

    const QString ch = name.trimmed().isEmpty() ? "?" : name.trimmed().left(1).toUpper();
    QFont f = c.p.font();
    f.setBold(true);
    f.setPixelSize(qRound(16.0 * s));
    c.p.setFont(f);
    c.p.setPen(QColor("#0c0e18"));
    c.p.drawText(QRectF(0, 0, size, size), Qt::AlignCenter, ch);
    return c.finish();
}

}  // namespace coustom::icons
