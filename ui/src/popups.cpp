#include "popups.hpp"
#include "design.hpp"

#include <QApplication>
#include <QDate>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QPainter>
#include <QLinearGradient>
#include <QProcess>
#include <QScreen>
#include <QTimer>
#include <QVBoxLayout>

namespace coustom::ui {

GlassPopup::GlassPopup(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent)
    : QWidget(parent), m_ewmh(ewmh), m_pal(palette) {
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
    setAttribute(Qt::WA_TranslucentBackground, true);
}

void GlassPopup::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const bool comp = m_ewmh && m_ewmh->isComposited();
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    p.setBrush(QColor(17, 21, 34, comp ? 238 : 255));
    QLinearGradient border(0, 0, width(), height());
    border.setColorAt(0.0, QColor(125, 207, 255, comp ? 88 : 165));
    border.setColorAt(1.0, QColor(187, 154, 247, comp ? 88 : 165));
    p.setPen(QPen(border, comp ? 1.0 : 1.5));
    p.drawRoundedRect(r, 16, 16);
}

void GlassPopup::applySkipHints(bool sendMessage) {
    if (!m_ewmh || !m_ewmh->isValid()) return;
    const quint64 wid = static_cast<quint64>(winId());
    if (!wid) return;
    if (!sendMessage) QGuiApplication::sync();
    m_ewmh->addWmStates(wid, {"_NET_WM_STATE_SKIP_TASKBAR", "_NET_WM_STATE_SKIP_PAGER"}, sendMessage);
}

void GlassPopup::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    applySkipHints(false);
    QTimer::singleShot(0, this, [this]() { applySkipHints(true); });
}

void GlassPopup::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        hide();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void GlassPopup::showBelow(QWidget* anchor) {
    adjustSize();
    const QPoint br = anchor->mapToGlobal(anchor->rect().bottomRight());
    const QPoint center = anchor->mapToGlobal(anchor->rect().center());
    QScreen* scr = QApplication::screenAt(center);
    if (!scr) scr = QApplication::primaryScreen();
    int x = br.x() - width();
    int y = br.y() + 8;
    if (scr) {
        const QRect g = scr->geometry();
        x = qBound(g.x() + 8, x, g.x() + g.width() - width() - 8);
        y = qMax(g.y() + m_pal.topBarHeight + 6, y);
    }
    move(x, y);
    if (m_ewmh && m_ewmh->isComposited()) {
        clearMask();
    } else {
        setMask(design::roundedRectMask(QRect(0, 0, width(), height()), 16));
    }
    applySkipHints(false);
    show();
    raise();
    activateWindow();
}

CalendarPopup::CalendarPopup(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent)
    : GlassPopup(ewmh, palette, parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 14, 14, 14);
    root->setSpacing(10);

    m_dateLbl = new QLabel();
    m_dateLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 11pt; font-weight: 600;").arg(m_pal.fg));
    root->addWidget(m_dateLbl);

    m_calendar = new QCalendarWidget();
    m_calendar->setGridVisible(false);
    m_calendar->setVerticalHeaderFormat(QCalendarWidget::NoVerticalHeader);
    m_calendar->setStyleSheet(QStringLiteral(
        "QCalendarWidget QWidget { background: transparent; color: %1; alternate-background-color: transparent; }"
        "QCalendarWidget QAbstractItemView:enabled { color: %1; selection-background-color: %2; selection-color: #0c0e18; background: transparent; }"
        "QCalendarWidget QToolButton { color: %1; background: rgba(255,255,255,14); border-radius: 6px; padding: 4px 8px; }")
        .arg(m_pal.fg, m_pal.accent));
    root->addWidget(m_calendar);
    refreshDate();
}

void CalendarPopup::refreshDate() {
    m_dateLbl->setText(QDate::currentDate().toString("dddd, d MMMM yyyy"));
    m_calendar->setSelectedDate(QDate::currentDate());
}

VolumePopup::VolumePopup(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent)
    : GlassPopup(ewmh, palette, parent) {
    setFixedWidth(260);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    auto* head = new QHBoxLayout();
    auto* title = new QLabel("Audio");
    title->setStyleSheet(QStringLiteral("color: %1; font-weight: 600; font-size: 10pt;").arg(m_pal.fg));
    head->addWidget(title);
    head->addStretch(1);
    m_pctLbl = new QLabel("--");
    m_pctLbl->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(m_pal.accent));
    head->addWidget(m_pctLbl);
    root->addLayout(head);

    m_slider = new QSlider(Qt::Horizontal);
    m_slider->setRange(0, 100);
    m_slider->setStyleSheet(QStringLiteral(
        "QSlider::groove:horizontal { height: 6px; background: rgba(255,255,255,28); border-radius: 3px; }"
        "QSlider::sub-page:horizontal { background: %1; border-radius: 3px; }"
        "QSlider::handle:horizontal { width: 14px; height: 14px; margin: -4px 0; border-radius: 7px; background: #e4e8f7; }")
        .arg(m_pal.accent));
    connect(m_slider, &QSlider::valueChanged, this, [this](int val) {
        if (m_updating) return;
        m_pctLbl->setText(QStringLiteral("%1%").arg(val));
        emit volumeRequested(val, m_control);
    });
    root->addWidget(m_slider);

    auto* row = new QHBoxLayout();
    m_muteBtn = new QPushButton("Mute");
    m_muteBtn->setCursor(Qt::PointingHandCursor);
    m_muteBtn->setStyleSheet(QStringLiteral(
        "QPushButton { background: rgba(255,255,255,16); color: %1; border: 1px solid rgba(255,255,255,24); border-radius: 8px; padding: 5px 12px; }"
        "QPushButton:hover { background: rgba(125,207,255,44); }").arg(m_pal.fg));
    connect(m_muteBtn, &QPushButton::clicked, this, [this]() { emit muteRequested(m_control); });
    row->addWidget(m_muteBtn);
    row->addStretch(1);
    root->addLayout(row);

    m_detailLbl = new QLabel();
    m_detailLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 8pt;").arg(m_pal.fgMuted));
    root->addWidget(m_detailLbl);
}

void VolumePopup::updateStatus(const blood::VolumeStatus& status) {
    m_updating = true;
    m_control = status.control.isEmpty() ? "Master" : status.control;
    m_slider->setEnabled(status.available);
    m_muteBtn->setEnabled(status.available);
    if (!status.available) {
        m_pctLbl->setText("--");
        m_muteBtn->setText("Unavailable");
        m_detailLbl->setText(status.detail);
    } else {
        m_slider->setValue(status.percent);
        m_pctLbl->setText(status.muted ? "Muted" : QStringLiteral("%1%").arg(status.percent));
        m_muteBtn->setText(status.muted ? "Unmute" : "Mute");
        m_detailLbl->setText(QStringLiteral("Control: %1").arg(m_control));
    }
    m_updating = false;
}

NetworkPopup::NetworkPopup(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent)
    : GlassPopup(ewmh, palette, parent) {
    setFixedWidth(270);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(8);

    auto* title = new QLabel("Network");
    title->setStyleSheet(QStringLiteral("color: %1; font-weight: 600; font-size: 10pt;").arg(m_pal.fg));
    root->addWidget(title);

    m_stateLbl = new QLabel("Checking…");
    m_stateLbl->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(m_pal.ok));
    root->addWidget(m_stateLbl);

    m_detailLbl = new QLabel();
    m_detailLbl->setWordWrap(true);
    m_detailLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 9pt;").arg(m_pal.fgMuted));
    root->addWidget(m_detailLbl);

    auto* btnRow = new QHBoxLayout();
    const QString bStyle = QStringLiteral(
        "QPushButton { background: rgba(255,255,255,16); color: %1; border: 1px solid rgba(255,255,255,24); border-radius: 8px; padding: 5px 12px; }"
        "QPushButton:hover { background: rgba(125,207,255,44); }").arg(m_pal.fg);

    m_wifiBtn = new QPushButton("Wi-Fi");
    m_wifiBtn->setCursor(Qt::PointingHandCursor);
    m_wifiBtn->setStyleSheet(bStyle);
    m_wifiBtn->hide();
    connect(m_wifiBtn, &QPushButton::clicked, this, [this]() {
        emit wifiToggleRequested(!m_wifiEnabled);
    });
    btnRow->addWidget(m_wifiBtn);

    auto* settingsBtn = new QPushButton("Settings…");
    settingsBtn->setCursor(Qt::PointingHandCursor);
    settingsBtn->setStyleSheet(bStyle);
    connect(settingsBtn, &QPushButton::clicked, this, [this]() {
        hide();
        if (QFileInfo::exists("/usr/local/bin/coustom-settings"))
            QProcess::startDetached("/usr/local/bin/coustom-settings", {"--tab", "network"});
        else
            QProcess::startDetached("python3", {"/opt/coustom-os/de/settings.py", "--tab", "network"});
    });
    btnRow->addWidget(settingsBtn);
    btnRow->addStretch(1);
    root->addLayout(btnRow);
}

void NetworkPopup::updateStatus(const blood::NetworkStatus& status) {
    m_wifiEnabled = status.wifiEnabled;
    if (!status.available) {
        m_stateLbl->setText("Unavailable");
        m_stateLbl->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(m_pal.fgMuted));
        m_detailLbl->setText(status.detail);
        m_wifiBtn->hide();
        return;
    }
    if (status.connected) {
        m_stateLbl->setText(status.connType == "ethernet" ? "Connected (LAN)" : "Connected");
        m_stateLbl->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(m_pal.ok));
    } else {
        m_stateLbl->setText("Disconnected");
        m_stateLbl->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(m_pal.warn));
    }
    m_detailLbl->setText(status.detail);
    if (status.wifiAvailable) {
        m_wifiBtn->setText(status.wifiEnabled ? "Turn Wi-Fi Off" : "Turn Wi-Fi On");
        m_wifiBtn->show();
    } else {
        m_wifiBtn->hide();
    }
}

}  // namespace coustom::ui
