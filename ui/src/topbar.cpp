#include "topbar.hpp"
#include "icons.hpp"

#include <QApplication>
#include <QDateTime>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QTimer>

namespace coustom::ui {

TopBar::TopBar(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent)
    : QWidget(parent), m_ewmh(ewmh), m_pal(palette) {
    setObjectName("CoustomTopBar");
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_X11NetWmWindowTypeDock, true);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setFocusPolicy(Qt::NoFocus);
    setFixedHeight(m_pal.topBarHeight);

    if (QScreen* s = QApplication::primaryScreen()) {
        connect(s, &QScreen::geometryChanged, this, [this]() { reposition(); });
    }
    if (auto* app = qobject_cast<QApplication*>(QApplication::instance())) {
        connect(app, &QApplication::primaryScreenChanged, this, [this]() { reposition(); });
    }

    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(10, 2, 10, 2);
    row->setSpacing(6);

    const QString pillStyle = QStringLiteral(
        "QPushButton {"
        "  background: transparent;"
        "  color: %1;"
        "  border: none;"
        "  border-radius: 7px;"
        "  padding: 2px 8px;"
        "  font-size: %2pt;"
        "}"
        "QPushButton:hover {"
        "  background: rgba(125, 207, 255, 42);"
        "}")
        .arg(m_pal.fg)
        .arg(qMax(9, m_pal.fontSize - 1));

    // Left: Brand + divider + active window title
    auto* brandBtn = new QPushButton(" Coustom");
    brandBtn->setIcon(icons::brandMark(15));
    brandBtn->setIconSize(QSize(15, 15));
    brandBtn->setCursor(Qt::PointingHandCursor);
    brandBtn->setStyleSheet(pillStyle + " QPushButton { font-weight: 700; letter-spacing: 0.2px; }");
    connect(brandBtn, &QPushButton::clicked, this, &TopBar::launcherRequested);
    row->addWidget(brandBtn);

    auto* ldiv = new QFrame();
    ldiv->setFixedSize(1, 13);
    ldiv->setStyleSheet("background: rgba(255, 255, 255, 30); border: none;");
    row->addWidget(ldiv);

    m_titleLbl = new QLabel("Desktop");
    m_titleLbl->setStyleSheet(QStringLiteral("color: %1; font-size: %2pt; font-weight: 500; padding-left: 4px;")
                                  .arg(m_pal.fgMuted)
                                  .arg(qMax(9, m_pal.fontSize - 1)));
    row->addWidget(m_titleLbl);

    row->addStretch(1);

    // Center: crisp frosted clock pill
    m_clockBtn = new QPushButton();
    m_clockBtn->setCursor(Qt::PointingHandCursor);
    m_clockBtn->setStyleSheet(QStringLiteral(
        "QPushButton {"
        "  background: rgba(255, 255, 255, 14);"
        "  color: %1;"
        "  border: 1px solid rgba(255, 255, 255, 22);"
        "  border-radius: 10px;"
        "  padding: 2px 14px;"
        "  font-size: %2pt;"
        "  font-weight: 600;"
        "}"
        "QPushButton:hover {"
        "  background: rgba(125, 207, 255, 42);"
        "  border-color: rgba(125, 207, 255, 95);"
        "}")
        .arg(m_pal.fg)
        .arg(qMax(9, m_pal.fontSize - 1)));
    connect(m_clockBtn, &QPushButton::clicked, this, &TopBar::clockClicked);
    row->addWidget(m_clockBtn);

    row->addStretch(1);

    // Right: Grouped macOS Control Center status capsule
    auto* capsule = new QFrame();
    capsule->setStyleSheet(
        "QFrame {"
        "  background: rgba(255, 255, 255, 14);"
        "  border: 1px solid rgba(255, 255, 255, 22);"
        "  border-radius: 10px;"
        "}");
    auto* capRow = new QHBoxLayout(capsule);
    capRow->setContentsMargins(4, 0, 4, 0);
    capRow->setSpacing(1);

    m_batBtn = new QPushButton();
    m_batBtn->setEnabled(false);
    m_batBtn->setStyleSheet(pillStyle + " QPushButton:disabled { color: " + m_pal.fg + "; }");
    m_batBtn->hide();
    capRow->addWidget(m_batBtn);

    m_netBtn = new QPushButton("Offline");
    m_netBtn->setIcon(icons::wifi(QColor(m_pal.fg), false, true, 13));
    m_netBtn->setIconSize(QSize(13, 13));
    m_netBtn->setCursor(Qt::PointingHandCursor);
    m_netBtn->setStyleSheet(pillStyle);
    connect(m_netBtn, &QPushButton::clicked, this, &TopBar::networkClicked);
    capRow->addWidget(m_netBtn);

    m_volBtn = new QPushButton("--");
    m_volBtn->setIcon(icons::volume(QColor(m_pal.fg), 0, true, false, 13));
    m_volBtn->setIconSize(QSize(13, 13));
    m_volBtn->setCursor(Qt::PointingHandCursor);
    m_volBtn->setStyleSheet(pillStyle);
    connect(m_volBtn, &QPushButton::clicked, this, &TopBar::volumeClicked);
    capRow->addWidget(m_volBtn);

    row->addWidget(capsule);

    auto* searchBtn = new QPushButton();
    searchBtn->setIcon(icons::search(QColor(m_pal.accent), 14));
    searchBtn->setIconSize(QSize(14, 14));
    searchBtn->setToolTip("Search applications");
    searchBtn->setCursor(Qt::PointingHandCursor);
    searchBtn->setStyleSheet(
        "QPushButton { background: rgba(125,207,255,22); border: 1px solid rgba(125,207,255,58); border-radius: 10px; padding: 2px 8px; }"
        "QPushButton:hover { background: rgba(125,207,255,54); }");
    connect(searchBtn, &QPushButton::clicked, this, &TopBar::launcherRequested);
    row->addWidget(searchBtn);

    updateClock();
    m_clockTimer.setInterval(10000);
    connect(&m_clockTimer, &QTimer::timeout, this, &TopBar::updateClock);
    m_clockTimer.start();
    reposition();
}

void TopBar::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    QLinearGradient bg(0, 0, 0, height());
    bg.setColorAt(0.0, QColor(14, 18, 32, 218));
    bg.setColorAt(1.0, QColor(10, 13, 24, 206));
    p.fillRect(rect(), bg);

    // Subtle specular cyan-violet sheen line along bottom edge.
    QLinearGradient line(0, 0, width(), 0);
    line.setColorAt(0.0, QColor(125, 207, 255, 78));
    line.setColorAt(0.45, QColor(255, 255, 255, 28));
    line.setColorAt(1.0, QColor(187, 154, 247, 78));
    p.fillRect(0, height() - 1, width(), 1, line);
}

void TopBar::applyDockHints(bool sendMessage) {
    if (!m_ewmh || !m_ewmh->isValid()) return;
    const quint64 wid = static_cast<quint64>(winId());
    if (!wid) return;
    if (!sendMessage) QGuiApplication::sync();
    m_ewmh->setWindowType(wid, "_NET_WM_WINDOW_TYPE_DOCK");
    m_ewmh->addWmStates(wid, {
        "_NET_WM_STATE_ABOVE",
        "_NET_WM_STATE_STICKY",
        "_NET_WM_STATE_SKIP_TASKBAR",
        "_NET_WM_STATE_SKIP_PAGER",
    }, sendMessage);
}

void TopBar::reposition() {
    if (QScreen* s = QApplication::primaryScreen()) {
        const QRect g = s->geometry();
        setGeometry(g.x(), g.y(), g.width(), m_pal.topBarHeight);
        if (m_ewmh && m_ewmh->isValid() && winId()) {
            applyDockHints(true);
            m_ewmh->setStrut(static_cast<quint64>(winId()), m_pal.topBarHeight, 0, g.x(), g.width());
        }
    }
    raise();
}

void TopBar::show() {
    applyDockHints(false);
    QWidget::show();
}

void TopBar::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    applyDockHints(false);
    QTimer::singleShot(0, this, [this]() { applyDockHints(true); });
    QTimer::singleShot(40, this, [this]() { reposition(); });
}

void TopBar::updateClock() {
    const QDateTime now = QDateTime::currentDateTime();
    m_clockBtn->setText(now.toString("ddd d MMM  ·  HH:mm"));
    m_clockBtn->setToolTip(now.toString("dddd, d MMMM yyyy"));
}

void TopBar::setActiveTitle(const QString& title) {
    const QString shown = title.trimmed().isEmpty() ? QStringLiteral("Desktop") : title.trimmed();
    m_titleLbl->setText(shown.length() > 36 ? shown.left(33) + "…" : shown);
}

void TopBar::updateStatus(const blood::StatusSnapshot& snap) {
    const QColor fg(m_pal.fg);
    if (!snap.network.available) {
        m_netBtn->setIcon(icons::wifi(fg, false, false, 13));
        m_netBtn->setText("N/A");
    } else if (snap.network.connected && snap.network.connType == "ethernet") {
        m_netBtn->setIcon(icons::ethernet(fg, 13));
        m_netBtn->setText("LAN");
    } else if (snap.network.connected) {
        m_netBtn->setIcon(icons::wifi(QColor("#73daca"), true, true, 13));
        m_netBtn->setText(snap.network.connection.isEmpty() ? "Online" : snap.network.connection.left(14));
    } else {
        m_netBtn->setIcon(icons::wifi(fg, false, true, 13));
        m_netBtn->setText("Offline");
    }
    m_netBtn->setToolTip(snap.network.detail);

    m_volBtn->setIcon(icons::volume(fg, snap.volume.percent, snap.volume.muted, snap.volume.available, 13));
    if (!snap.volume.available) m_volBtn->setText("--");
    else if (snap.volume.muted) m_volBtn->setText("Muted");
    else m_volBtn->setText(QStringLiteral("%1%").arg(snap.volume.percent));
    m_volBtn->setToolTip(snap.volume.available
                             ? QStringLiteral("Volume: %1% (%2)").arg(snap.volume.percent).arg(snap.volume.control)
                             : snap.volume.detail);

    if (snap.battery.present) {
        m_batBtn->setIcon(icons::battery(fg, snap.battery.percent, snap.battery.charging, 15));
        m_batBtn->setText(QStringLiteral("%1%").arg(snap.battery.percent));
        m_batBtn->setToolTip(QStringLiteral("Battery: %1% (%2)").arg(snap.battery.percent).arg(snap.battery.status));
        m_batBtn->show();
    } else {
        m_batBtn->hide();
    }
}

}  // namespace coustom::ui
