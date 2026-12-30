#include "topbar.hpp"
#include "icons.hpp"

#include <QApplication>
#include <QDateTime>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QPainter>
#include <QLinearGradient>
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
        "  padding: 2px 9px;"
        "  font-size: %2pt;"
        "}"
        "QPushButton:hover {"
        "  background: rgba(125, 207, 255, 38);"
        "}")
        .arg(m_pal.fg)
        .arg(qMax(9, m_pal.fontSize - 1));

    // Left: Brand + Active window title
    auto* brandBtn = new QPushButton(" Coustom");
    brandBtn->setIcon(icons::brandMark(14));
    brandBtn->setIconSize(QSize(14, 14));
    brandBtn->setCursor(Qt::PointingHandCursor);
    brandBtn->setStyleSheet(pillStyle + " QPushButton { font-weight: 600; }");
    connect(brandBtn, &QPushButton::clicked, this, &TopBar::launcherRequested);
    row->addWidget(brandBtn);

    m_titleLbl = new QLabel("Desktop");
    m_titleLbl->setStyleSheet(QStringLiteral("color: %1; font-size: %2pt; padding-left: 6px;")
                                  .arg(m_pal.fgMuted)
                                  .arg(qMax(9, m_pal.fontSize - 1)));
    row->addWidget(m_titleLbl);

    row->addStretch(1);

    // Center: macOS-style crisp clock & date
    m_clockBtn = new QPushButton();
    m_clockBtn->setCursor(Qt::PointingHandCursor);
    m_clockBtn->setStyleSheet(pillStyle + " QPushButton { font-weight: 600; }");
    connect(m_clockBtn, &QPushButton::clicked, this, &TopBar::clockClicked);
    row->addWidget(m_clockBtn);

    row->addStretch(1);

    // Right: Tray pills + Spotlight search icon
    m_batBtn = new QPushButton();
    m_batBtn->setEnabled(false);
    m_batBtn->setStyleSheet(pillStyle + " QPushButton:disabled { color: " + m_pal.fg + "; }");
    m_batBtn->hide();
    row->addWidget(m_batBtn);

    m_netBtn = new QPushButton("Offline");
    m_netBtn->setIcon(icons::wifi(QColor(m_pal.fg), false, true, 14));
    m_netBtn->setIconSize(QSize(14, 14));
    m_netBtn->setCursor(Qt::PointingHandCursor);
    m_netBtn->setStyleSheet(pillStyle);
    connect(m_netBtn, &QPushButton::clicked, this, &TopBar::networkClicked);
    row->addWidget(m_netBtn);

    m_volBtn = new QPushButton("--");
    m_volBtn->setIcon(icons::volume(QColor(m_pal.fg), 0, true, false, 14));
    m_volBtn->setIconSize(QSize(14, 14));
    m_volBtn->setCursor(Qt::PointingHandCursor);
    m_volBtn->setStyleSheet(pillStyle);
    connect(m_volBtn, &QPushButton::clicked, this, &TopBar::volumeClicked);
    row->addWidget(m_volBtn);

    auto* searchBtn = new QPushButton();
    searchBtn->setIcon(icons::search(QColor(m_pal.fg), 14));
    searchBtn->setIconSize(QSize(14, 14));
    searchBtn->setToolTip("Search applications");
    searchBtn->setCursor(Qt::PointingHandCursor);
    searchBtn->setStyleSheet(pillStyle);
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
    p.fillRect(rect(), QColor(12, 15, 26, 208));
    // Subtle hairline bottom border with whisper of cyan-to-violet sheen.
    QLinearGradient line(0, 0, width(), 0);
    line.setColorAt(0.0, QColor(125, 207, 255, 55));
    line.setColorAt(0.5, QColor(255, 255, 255, 28));
    line.setColorAt(1.0, QColor(187, 154, 247, 55));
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
    m_clockBtn->setText(now.toString("ddd dd MMM  HH:mm"));
    m_clockBtn->setToolTip(now.toString("dddd, d MMMM yyyy"));
}

void TopBar::setActiveTitle(const QString& title) {
    const QString shown = title.trimmed().isEmpty() ? QStringLiteral("Desktop") : title.trimmed();
    m_titleLbl->setText(shown.length() > 36 ? shown.left(33) + "…" : shown);
}

void TopBar::updateStatus(const blood::StatusSnapshot& snap) {
    const QColor fg(m_pal.fg);
    // Network
    if (!snap.network.available) {
        m_netBtn->setIcon(icons::wifi(fg, false, false, 14));
        m_netBtn->setText("N/A");
    } else if (snap.network.connected && snap.network.connType == "ethernet") {
        m_netBtn->setIcon(icons::ethernet(fg, 14));
        m_netBtn->setText("LAN");
    } else if (snap.network.connected) {
        m_netBtn->setIcon(icons::wifi(fg, true, true, 14));
        m_netBtn->setText(snap.network.connection.isEmpty() ? "Online" : snap.network.connection.left(14));
    } else {
        m_netBtn->setIcon(icons::wifi(fg, false, true, 14));
        m_netBtn->setText("Offline");
    }
    m_netBtn->setToolTip(snap.network.detail);

    // Volume
    m_volBtn->setIcon(icons::volume(fg, snap.volume.percent, snap.volume.muted, snap.volume.available, 14));
    if (!snap.volume.available) {
        m_volBtn->setText("--");
    } else if (snap.volume.muted) {
        m_volBtn->setText("Muted");
    } else {
        m_volBtn->setText(QStringLiteral("%1%").arg(snap.volume.percent));
    }
    m_volBtn->setToolTip(snap.volume.available
                             ? QStringLiteral("Volume: %1% (%2)").arg(snap.volume.percent).arg(snap.volume.control)
                             : snap.volume.detail);

    // Battery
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
