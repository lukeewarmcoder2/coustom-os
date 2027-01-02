#include "desktop.hpp"

#include <QActionGroup>
#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QLinearGradient>
#include <QMenu>
#include <QMouseEvent>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QRadialGradient>
#include <QScreen>
#include <cmath>
#include <cstdint>

namespace coustom::ui {

namespace {
void spawn(const QString& program, const QStringList& args = {}) {
    QProcess::startDetached(program, args);
}

// Deterministic hash PRNG so the starfield and ridges stay identical across repaints.
uint32_t nextRand(uint32_t& state) {
    state = state * 1664525u + 1013904223u;
    return state;
}

qreal randUnit(uint32_t& state) {
    return static_cast<qreal>(nextRand(state) >> 8) / static_cast<qreal>(1u << 24);
}

QPainterPath buildRidge(int width, int height, qreal baseFrac, qreal ampFrac,
                        uint32_t seed, int steps, qreal peakBias) {
    QPainterPath path;
    path.moveTo(0, height);
    QVector<QPointF> pts;
    pts.reserve(steps + 1);
    for (int i = 0; i <= steps; ++i) {
        const qreal t = static_cast<qreal>(i) / static_cast<qreal>(steps);
        const qreal x = t * width;
        // Layered trig harmonics + deterministic crags for natural alpine silhouette.
        const qreal macro = std::sin(t * 3.14159 * 1.85 + peakBias) * 0.52
                          + std::sin(t * 3.14159 * 4.1 + seed * 0.1) * 0.28;
        const qreal crag = (randUnit(seed) - 0.5) * 0.42;
        const qreal y = height * (baseFrac - (macro + crag) * ampFrac);
        pts.push_back(QPointF(x, y));
    }
    path.lineTo(pts.first());
    for (int i = 1; i < pts.size(); ++i) {
        const QPointF prev = pts[i - 1];
        const QPointF cur = pts[i];
        const QPointF mid((prev.x() + cur.x()) * 0.5, (prev.y() + cur.y()) * 0.5);
        path.quadTo(prev, mid);
    }
    path.lineTo(pts.last());
    path.lineTo(width, height);
    path.closeSubpath();
    return path;
}

QImage renderSmoothAurora(int outW, int outH) {
    // Compute a silky continuous aurora field at low res and upscale smoothly
    // so there are zero hard polygon edges or stepped vertical seams.
    const int w = 320;
    const int h = qMax(120, qRound(320.0 * outH / qMax(1, outW)));
    QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);

    auto curtain = [](double u, double v, double yBase, double tilt,
                      double phase, double freq, double heightScale) -> double {
        const double wave = yBase + tilt * (u - 0.5)
                          + 0.068 * std::sin(u * 4.4 + phase)
                          + 0.032 * std::cos(u * 7.1 - phase * 0.8);
        const double dy = wave - v;
        if (dy < -0.05 || dy > heightScale) return 0.0;
        // Soft Gaussian bottom edge fading gently upward into long silky rays.
        const double env = (dy < 0.0)
            ? std::exp(-(dy * dy) / (2.0 * 0.018 * 0.018))
            : std::exp(-dy / (heightScale * 0.34));
        const double hFade = std::sin(qBound(0.0, u, 1.0) * 3.14159265);
        const double shimmer = 0.62 + 0.38 * (0.5 + 0.5 * std::sin(u * freq + dy * 4.2 + phase * 1.7));
        const double fine = 0.80 + 0.20 * std::sin(u * (freq * 2.3) - phase * 0.9);
        return env * hFade * hFade * shimmer * fine;
    };

    for (int y = 0; y < h; ++y) {
        const double v = static_cast<double>(y) / static_cast<double>(h);
        QRgb* row = reinterpret_cast<QRgb*>(img.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const double u = static_cast<double>(x) / static_cast<double>(w);
            // Primary emerald-cyan curtain drifting diagonally across the mountains.
            const double a1 = curtain(u, v, 0.52, -0.18, 0.65, 22.0, 0.38) * 0.58;
            // Secondary violet-magenta upper ribbon.
            const double a2 = curtain(u, v, 0.44, -0.12, 2.35, 18.0, 0.34) * 0.48;
            // Soft cyan accent veil lower right.
            const double a3 = curtain(u, v, 0.60, -0.09, 4.10, 26.0, 0.26) * 0.34;

            const double alpha = qBound(0.0, a1 + a2 + a3, 0.82);
            if (alpha <= 0.002) {
                row[x] = 0;
                continue;
            }
            const double r = (80.0 * a1 + 190.0 * a2 + 95.0 * a3);
            const double g = (225.0 * a1 + 135.0 * a2 + 205.0 * a3);
            const double b = (205.0 * a1 + 250.0 * a2 + 255.0 * a3);
            const int ir = qBound(0, qRound(r), 255);
            const int ig = qBound(0, qRound(g), 255);
            const int ib = qBound(0, qRound(b), 255);
            const int ia = qBound(0, qRound(alpha * 255.0), 255);
            row[x] = qRgba(ir, ig, ib, ia);
        }
    }
    return img;
}

}  // namespace

DesktopSurface::DesktopSurface(ewmh::EwmhManager* ewmh,
                               blood::BloodClient* blood,
                               const theme::Palette& palette,
                               std::function<void()> onDesktopClick,
                               std::function<void()> onLock,
                               QWidget* parent)
    : QWidget(parent),
      m_ewmh(ewmh),
      m_blood(blood),
      m_pal(palette),
      m_onClick(std::move(onDesktopClick)),
      m_onLock(std::move(onLock)) {
    setObjectName("CoustomDesktop");
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnBottomHint | Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_X11NetWmWindowTypeDesktop, true);
    setFocusPolicy(Qt::NoFocus);

    if (auto* app = qobject_cast<QApplication*>(QApplication::instance())) {
        connect(app, &QApplication::primaryScreenChanged, this, [this]() { fitToScreen(); });
    }
    if (QScreen* s = QApplication::primaryScreen()) {
        connect(s, &QScreen::geometryChanged, this, [this]() { fitToScreen(); });
    }

    m_reloadTimer.setSingleShot(true);
    m_reloadTimer.setInterval(120);
    connect(&m_reloadTimer, &QTimer::timeout, this, &DesktopSurface::reloadConfig);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this]() {
        syncWatchedPaths();
        m_reloadTimer.start();
    });
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this]() {
        syncWatchedPaths();
        m_reloadTimer.start();
    });

    m_clockTimer.setInterval(15000);
    connect(&m_clockTimer, &QTimer::timeout, this, [this]() { update(); });
    m_clockTimer.start();

    fitToScreen();
    syncWatchedPaths();
    reloadConfig();
}

void DesktopSurface::setSysInfo(const blood::SysInfo& info) {
    m_sysInfo = info;
    update();
}

void DesktopSurface::fitToScreen() {
    if (QScreen* s = QApplication::primaryScreen()) {
        setGeometry(s->geometry());
    } else {
        resize(1920, 1080);
    }
    m_cachedKey.clear();
    update();
    if (isVisible()) keepBehind();
}

void DesktopSurface::applyDesktopHints(bool sendMessage) {
    if (!m_ewmh || !m_ewmh->isValid()) return;
    const quint64 wid = static_cast<quint64>(winId());
    if (!wid) return;
    if (!sendMessage) QGuiApplication::sync();
    m_ewmh->setWindowType(wid, "_NET_WM_WINDOW_TYPE_DESKTOP");
    m_ewmh->setAllDesktops(wid, sendMessage);
    m_ewmh->addWmStates(wid, {
        "_NET_WM_STATE_BELOW",
        "_NET_WM_STATE_STICKY",
        "_NET_WM_STATE_SKIP_TASKBAR",
        "_NET_WM_STATE_SKIP_PAGER",
    }, sendMessage);
    m_ewmh->lowerWindow(wid);
}

void DesktopSurface::keepBehind() {
    lower();
    if (m_ewmh && m_ewmh->isValid()) {
        m_ewmh->lowerWindow(static_cast<quint64>(winId()));
    }
}

void DesktopSurface::show() {
    applyDesktopHints(false);
    QWidget::show();
}

void DesktopSurface::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    applyDesktopHints(false);
    QTimer::singleShot(0, this, [this]() { applyDesktopHints(true); });
    QTimer::singleShot(100, this, [this]() { keepBehind(); });
}

void DesktopSurface::syncWatchedPaths() {
    if (!m_blood) return;
    const QString cfgPath = m_blood->configPath();
    const QString dirPath = QFileInfo(cfgPath).absolutePath();
    if (QFileInfo(dirPath).isDir() && !m_watcher.directories().contains(dirPath)) {
        m_watcher.addPath(dirPath);
    }
    if (QFileInfo(cfgPath).isFile() && !m_watcher.files().contains(cfgPath)) {
        m_watcher.addPath(cfgPath);
    }
}

void DesktopSurface::reloadConfig() {
    if (!m_blood) return;
    const auto cfg = m_blood->loadConfig();
    m_wpPath = cfg.wallpaper.trimmed();
    m_wpMode = cfg.wallpaperMode.isEmpty() ? "fill" : cfg.wallpaperMode;
    m_pal.bgDeep = cfg.desktopBg;
    loadWallpaper();
    m_cachedKey.clear();
    update();
}

void DesktopSurface::loadWallpaper() {
    if (m_wpPath.isEmpty() || !QFileInfo::exists(m_wpPath)) {
        m_wpRaw = QPixmap();
        return;
    }
    QPixmap pm(m_wpPath);
    m_wpRaw = pm.isNull() ? QPixmap() : pm;
}

void DesktopSurface::ensureProceduralBackdrop() {
    const QString key = QStringLiteral("%1|%2|%3x%4").arg(m_wpPath, m_wpMode).arg(width()).arg(height());
    if (key == m_cachedKey && !m_cached.isNull()) return;
    if (width() <= 0 || height() <= 0) return;

    const qreal dpr = devicePixelRatioF();
    const int tw = qMax(1, qRound(width() * dpr));
    const int th = qMax(1, qRound(height() * dpr));
    QPixmap pm(tw, th);
    pm.setDevicePixelRatio(dpr);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    if (!m_wpRaw.isNull()) {
        p.fillRect(rect(), QColor(m_pal.bgDeep));
        if (m_wpMode == "tile") {
            p.drawTiledPixmap(rect(), m_wpRaw);
        } else if (m_wpMode == "stretch") {
            p.drawPixmap(rect(), m_wpRaw);
        } else if (m_wpMode == "fit" || m_wpMode == "center") {
            const QPixmap scaled = (m_wpMode == "fit")
                ? m_wpRaw.scaled(size(), Qt::KeepAspectRatio, Qt::SmoothTransformation)
                : m_wpRaw;
            p.drawPixmap((width() - scaled.width()) / 2, (height() - scaled.height()) / 2, scaled);
        } else {
            const QPixmap scaled = m_wpRaw.scaled(size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            p.drawPixmap(0, 0, scaled, qMax(0, (scaled.width() - width()) / 2),
                         qMax(0, (scaled.height() - height()) / 2), width(), height());
        }
    } else {
        // 1. Deep polar twilight sky
        QLinearGradient sky(0, 0, 0, height());
        sky.setColorAt(0.0, QColor("#05070e"));
        sky.setColorAt(0.32, QColor("#0a1021"));
        sky.setColorAt(0.62, QColor("#121a35"));
        sky.setColorAt(0.84, QColor("#1b2140"));
        sky.setColorAt(1.0, QColor("#0b0d17"));
        p.fillRect(rect(), sky);

        // 2. Crisp starfield (upper 65% of sky, warm & cool tints)
        uint32_t rng = 0xC057042u;
        p.setPen(Qt::NoPen);
        for (int i = 0; i < 160; ++i) {
            const qreal sx = randUnit(rng) * width();
            const qreal sy = randUnit(rng) * randUnit(rng) * height() * 0.68;
            const qreal r = 0.55 + randUnit(rng) * 1.15;
            const qreal alpha = 0.25 + randUnit(rng) * 0.65;
            QColor star = (i % 7 == 0) ? QColor("#ffe8cc")
                        : (i % 5 == 0) ? QColor("#cde7ff")
                                       : QColor("#e8ecff");
            star.setAlphaF(alpha);
            if (r > 1.35) {
                QRadialGradient halo(sx, sy, r * 4.0);
                QColor hc = star;
                hc.setAlphaF(alpha * 0.35);
                halo.setColorAt(0.0, hc);
                hc.setAlphaF(0.0);
                halo.setColorAt(1.0, hc);
                p.setBrush(halo);
                p.drawEllipse(QPointF(sx, sy), r * 4.0, r * 4.0);
            }
            p.setBrush(star);
            p.drawEllipse(QPointF(sx, sy), r, r);
        }

        // 3. Soft horizon atmospheric bloom (behind ridges)
        QRadialGradient bloom(width() * 0.64, height() * 0.64, width() * 0.52);
        bloom.setColorAt(0.0, QColor(42, 195, 222, 68));
        bloom.setColorAt(0.42, QColor(122, 102, 210, 34));
        bloom.setColorAt(1.0, QColor(12, 14, 24, 0));
        p.fillRect(rect(), bloom);

        // 4. Silky continuous aurora borealis light field (zero polygon seams)
        const QImage aurora = renderSmoothAurora(width(), height());
        p.drawImage(rect(), aurora);

        // 5. Three layered alpine mountain silhouettes with subtle aurora rim light
        const QPainterPath farRidge = buildRidge(width(), height(), 0.69, 0.11, 101u, 18, 0.4);
        QLinearGradient farGrad(0, height() * 0.56, 0, height());
        farGrad.setColorAt(0.0, QColor("#18213f"));
        farGrad.setColorAt(1.0, QColor("#0d1122"));
        p.setBrush(farGrad);
        p.setPen(QPen(QColor(125, 207, 255, 36), 1.0));
        p.drawPath(farRidge);

        const QPainterPath midRidge = buildRidge(width(), height(), 0.76, 0.10, 207u, 22, 1.8);
        QLinearGradient midGrad(0, height() * 0.64, 0, height());
        midGrad.setColorAt(0.0, QColor("#12172c"));
        midGrad.setColorAt(1.0, QColor("#090c17"));
        p.setBrush(midGrad);
        p.setPen(QPen(QColor(187, 154, 247, 30), 1.0));
        p.drawPath(midRidge);

        const QPainterPath nearRidge = buildRidge(width(), height(), 0.85, 0.075, 319u, 20, 3.1);
        QLinearGradient nearGrad(0, height() * 0.76, 0, height());
        nearGrad.setColorAt(0.0, QColor("#0c0f1d"));
        nearGrad.setColorAt(1.0, QColor("#060810"));
        p.setBrush(nearGrad);
        p.setPen(QPen(QColor(115, 218, 202, 22), 0.9));
        p.drawPath(nearRidge);

        // 6. Soft mist band hugging the valley between far and near ridges
        QLinearGradient mist(0, height() * 0.68, 0, height() * 0.88);
        mist.setColorAt(0.0, QColor(125, 207, 255, 0));
        mist.setColorAt(0.5, QColor(125, 207, 255, 22));
        mist.setColorAt(1.0, QColor(12, 14, 24, 0));
        p.fillRect(0, qRound(height() * 0.68), width(), qRound(height() * 0.20), mist);

        // 7. Gentle vignette so bars and floating dock pop naturally
        QRadialGradient vig(width() * 0.5, height() * 0.45, width() * 0.72);
        vig.setColorAt(0.0, QColor(0, 0, 0, 0));
        vig.setColorAt(1.0, QColor(4, 6, 12, 120));
        p.fillRect(rect(), vig);

        // 8. Whisper-fine film grain to prevent gradient banding
        for (int i = 0; i < 1800; ++i) {
            const int gx = static_cast<int>(randUnit(rng) * width());
            const int gy = static_cast<int>(randUnit(rng) * height());
            p.setPen(QColor(255, 255, 255, (i % 2 == 0) ? 7 : 4));
            p.drawPoint(gx, gy);
        }
    }
    p.end();

    m_cached = pm;
    m_cachedKey = key;
}

void DesktopSurface::drawAmbientClock(QPainter& p) {
    // Tasteful editorial clock & live Blood telemetry tucked cleanly on the upper-left sky.
    const QDateTime now = QDateTime::currentDateTime();
    const qreal x = 44;
    const qreal y = m_pal.topBarHeight + 48;

    p.setRenderHint(QPainter::TextAntialiasing, true);

    QFont timeFont(m_pal.fontFamily);
    timeFont.setPixelSize(68);
    timeFont.setWeight(QFont::Light);
    timeFont.setLetterSpacing(QFont::AbsoluteSpacing, -1.5);
    p.setFont(timeFont);
    p.setPen(QColor(235, 240, 255, 222));
    p.drawText(QPointF(x, y + 54), now.toString("HH:mm"));

    QFont dateFont(m_pal.fontFamily);
    dateFont.setPixelSize(15);
    dateFont.setWeight(QFont::Medium);
    dateFont.setLetterSpacing(QFont::AbsoluteSpacing, 0.4);
    p.setFont(dateFont);
    p.setPen(QColor(186, 198, 232, 200));
    p.drawText(QPointF(x + 3, y + 80), now.toString("dddd  ·  d MMMM yyyy"));

    // Subtle live system pill backed by Blood coustom-info
    QString telemetry = QStringLiteral("Coustom OS  ·  Aurora");
    if (m_sysInfo.memTotalMib > 0) {
        const QString kshort = m_sysInfo.kernel.section('-', 0, 0);
        telemetry = QStringLiteral("%1 / %2 MiB  ·  Linux %3")
                        .arg(m_sysInfo.memUsedMib)
                        .arg(m_sysInfo.memTotalMib)
                        .arg(kshort.isEmpty() ? m_sysInfo.kernel : kshort);
    }
    QFont pillFont(m_pal.fontFamily);
    pillFont.setPixelSize(11);
    pillFont.setWeight(QFont::Medium);
    p.setFont(pillFont);
    const QFontMetrics fm(pillFont);
    const int pw = fm.horizontalAdvance(telemetry) + 28;
    const QRectF pillRect(x + 2, y + 96, pw, 24);
    p.setBrush(QColor(14, 18, 32, 145));
    p.setPen(QPen(QColor(255, 255, 255, 28), 1.0));
    p.drawRoundedRect(pillRect, 12, 12);

    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#73daca"));
    p.drawEllipse(QPointF(pillRect.left() + 12, pillRect.center().y()), 3.0, 3.0);

    p.setPen(QColor(210, 220, 248, 215));
    p.drawText(pillRect.adjusted(20, 0, -8, 0), Qt::AlignVCenter | Qt::AlignLeft, telemetry);
}

void DesktopSurface::paintEvent(QPaintEvent*) {
    ensureProceduralBackdrop();
    QPainter p(this);
    if (!m_cached.isNull()) {
        p.drawPixmap(0, 0, m_cached);
    } else {
        p.fillRect(rect(), QColor(m_pal.bgDeep));
    }
    if (m_wpRaw.isNull()) {
        drawAmbientClock(p);
    }
}

void DesktopSurface::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    m_cachedKey.clear();
}

void DesktopSurface::mousePressEvent(QMouseEvent* event) {
    if (m_onClick) m_onClick();
    keepBehind();
    if (event->button() == Qt::RightButton) {
        showContextMenu(event->globalPosition().toPoint());
    }
    event->accept();
}

void DesktopSurface::showContextMenu(const QPoint& globalPos) {
    QMenu menu(this);
    menu.setStyleSheet(theme::menuStyle(m_pal));

    connect(menu.addAction("Open Terminal"), &QAction::triggered, this, []() { spawn("lxterminal"); });
    connect(menu.addAction("Open Files"), &QAction::triggered, this, []() {
        if (QFileInfo::exists("/usr/local/bin/coustom-files")) spawn("/usr/local/bin/coustom-files");
        else spawn("python3", {"/opt/coustom-os/de/filemanager.py"});
    });
    connect(menu.addAction("Refresh Desktop"), &QAction::triggered, this, &DesktopSurface::reloadConfig);

    menu.addSeparator();

    connect(menu.addAction("Change Wallpaper…"), &QAction::triggered, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(
            nullptr, "Choose Wallpaper", QDir::homePath(),
            "Images (*.png *.jpg *.jpeg *.bmp *.webp *.svg)");
        if (!path.isEmpty() && m_blood) {
            m_blood->setConfigValue("wallpaper", path);
            m_wpPath = path;
            loadWallpaper();
            m_cachedKey.clear();
            update();
        }
    });

    QMenu* modeMenu = menu.addMenu("Wallpaper Mode");
    modeMenu->setStyleSheet(theme::menuStyle(m_pal));
    auto* grp = new QActionGroup(modeMenu);
    grp->setExclusive(true);
    const QList<QPair<QString, QString>> modes = {
        {"fill", "Fill (crop)"}, {"fit", "Fit"}, {"stretch", "Stretch"},
        {"center", "Center"}, {"tile", "Tile"},
    };
    for (const auto& [id, label] : modes) {
        QAction* act = modeMenu->addAction(label);
        act->setCheckable(true);
        act->setChecked(id == m_wpMode);
        grp->addAction(act);
        connect(act, &QAction::triggered, this, [this, id]() {
            m_wpMode = id;
            if (m_blood) m_blood->setConfigValue("wallpaper_mode", id);
            m_cachedKey.clear();
            update();
        });
    }

    QAction* clearAct = menu.addAction("Use Aurora Default");
    clearAct->setEnabled(!m_wpPath.isEmpty());
    connect(clearAct, &QAction::triggered, this, [this]() {
        m_wpPath.clear();
        if (m_blood) m_blood->setConfigValue("wallpaper", "");
        loadWallpaper();
        m_cachedKey.clear();
        update();
    });

    menu.addSeparator();
    connect(menu.addAction("Display Settings…"), &QAction::triggered, this, []() {
        if (QFileInfo::exists("/usr/local/bin/coustom-settings")) spawn("/usr/local/bin/coustom-settings", {"--tab", "display"});
        else spawn("python3", {"/opt/coustom-os/de/settings.py", "--tab", "display"});
    });
    connect(menu.addAction("Appearance Settings…"), &QAction::triggered, this, []() {
        if (QFileInfo::exists("/usr/local/bin/coustom-settings")) spawn("/usr/local/bin/coustom-settings", {"--tab", "appearance"});
        else spawn("python3", {"/opt/coustom-os/de/settings.py", "--tab", "appearance"});
    });
    connect(menu.addAction("System Monitor"), &QAction::triggered, this, []() {
        if (QFileInfo::exists("/usr/local/bin/coustom-monitor")) spawn("/usr/local/bin/coustom-monitor");
    });

    if (m_onLock) {
        menu.addSeparator();
        connect(menu.addAction("Lock Screen"), &QAction::triggered, this, [this]() { m_onLock(); });
    }

    menu.exec(globalPos);
    keepBehind();
}

}  // namespace coustom::ui
