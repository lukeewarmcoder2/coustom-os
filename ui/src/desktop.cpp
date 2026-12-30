#include "desktop.hpp"

#include <QActionGroup>
#include <QApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLinearGradient>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QRadialGradient>
#include <QScreen>

namespace coustom::ui {

namespace {
void spawn(const QString& program, const QStringList& args = {}) {
    QProcess::startDetached(program, args);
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

    fitToScreen();
    syncWatchedPaths();
    reloadConfig();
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
            const int x = qMax(0, (scaled.width() - width()) / 2);
            const int y = qMax(0, (scaled.height() - height()) / 2);
            p.drawPixmap(0, 0, scaled, x, y, width(), height());
        }
    } else {
        // Default bespoke Garuda × macOS aurora obsidian backdrop.
        QLinearGradient base(0, 0, width(), height());
        base.setColorAt(0.0, QColor("#090b14"));
        base.setColorAt(0.48, QColor("#10152a"));
        base.setColorAt(1.0, QColor("#0c0d18"));
        p.fillRect(rect(), base);

        // Soft cyan glow (Garuda accent whisper) — upper right.
        QRadialGradient cyan(width() * 0.78, height() * 0.24, width() * 0.48);
        cyan.setColorAt(0.0, QColor(42, 195, 222, 82));
        cyan.setColorAt(0.45, QColor(122, 162, 247, 34));
        cyan.setColorAt(1.0, QColor(12, 14, 24, 0));
        p.fillRect(rect(), cyan);

        // Soft violet nebula glow — lower left.
        QRadialGradient violet(width() * 0.22, height() * 0.74, width() * 0.50);
        violet.setColorAt(0.0, QColor(187, 154, 247, 74));
        violet.setColorAt(0.48, QColor(115, 110, 210, 28));
        violet.setColorAt(1.0, QColor(12, 14, 24, 0));
        p.fillRect(rect(), violet);

        // Subtle warm magenta horizon ribbon.
        QRadialGradient magenta(width() * 0.52, height() * 0.88, width() * 0.36);
        magenta.setColorAt(0.0, QColor(247, 118, 142, 34));
        magenta.setColorAt(1.0, QColor(12, 14, 24, 0));
        p.fillRect(rect(), magenta);

        // Subtle flowing glass wave silhouettes (macOS-style clean depth).
        QPainterPath wave1;
        wave1.moveTo(0, height() * 0.68);
        wave1.cubicTo(width() * 0.28, height() * 0.54, width() * 0.68, height() * 0.82, width(), height() * 0.62);
        wave1.lineTo(width(), height());
        wave1.lineTo(0, height());
        wave1.closeSubpath();
        QLinearGradient wg1(0, height() * 0.55, width(), height());
        wg1.setColorAt(0.0, QColor(125, 207, 255, 20));
        wg1.setColorAt(1.0, QColor(187, 154, 247, 16));
        p.setPen(Qt::NoPen);
        p.setBrush(wg1);
        p.drawPath(wave1);

        QPainterPath wave2;
        wave2.moveTo(0, height() * 0.80);
        wave2.cubicTo(width() * 0.34, height() * 0.68, width() * 0.62, height() * 0.92, width(), height() * 0.74);
        wave2.lineTo(width(), height());
        wave2.lineTo(0, height());
        wave2.closeSubpath();
        QLinearGradient wg2(0, height() * 0.70, width(), height());
        wg2.setColorAt(0.0, QColor(18, 22, 36, 95));
        wg2.setColorAt(1.0, QColor(9, 11, 20, 140));
        p.setBrush(wg2);
        p.drawPath(wave2);
    }
    p.end();

    m_cached = pm;
    m_cachedSize = size();
    m_cachedKey = key;
}

void DesktopSurface::paintEvent(QPaintEvent*) {
    ensureProceduralBackdrop();
    QPainter p(this);
    if (!m_cached.isNull()) {
        p.drawPixmap(0, 0, m_cached);
    } else {
        p.fillRect(rect(), QColor(m_pal.bgDeep));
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

    connect(menu.addAction("Open Terminal"), &QAction::triggered, this, []() {
        spawn("lxterminal");
    });
    connect(menu.addAction("Open Files"), &QAction::triggered, this, []() {
        spawn("python3", {"/opt/coustom-os/de/filemanager.py"});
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
        {"fill", "Fill (crop)"},
        {"fit", "Fit"},
        {"stretch", "Stretch"},
        {"center", "Center"},
        {"tile", "Tile"},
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
        spawn("python3", {"/opt/coustom-os/de/settings.py", "--tab", "display"});
    });
    connect(menu.addAction("Appearance Settings…"), &QAction::triggered, this, []() {
        spawn("python3", {"/opt/coustom-os/de/settings.py", "--tab", "appearance"});
    });

    if (m_onLock) {
        menu.addSeparator();
        connect(menu.addAction("Lock Screen"), &QAction::triggered, this, [this]() {
            m_onLock();
        });
    }

    menu.exec(globalPos);
    keepBehind();
}

}  // namespace coustom::ui
