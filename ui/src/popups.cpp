#include "popups.hpp"
#include "design.hpp"
#include "icons.hpp"

#include <QApplication>
#include <QDate>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QPainter>
#include <QProcess>
#include <QScreen>
#include <QScrollArea>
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
    const bool comp = m_ewmh && m_ewmh->isComposited();
    const QRectF r = QRectF(rect()).adjusted(0.6, 0.6, -0.6, -0.6);
    design::paintGlassSurface(p, r, 16, comp,
                              QColor(m_pal.accent), QColor(m_pal.accentAlt), 2.1, 0);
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

    auto* div = new QFrame();
    div->setFixedHeight(1);
    div->setStyleSheet("background: rgba(255,255,255,18); border: none;");
    root->addWidget(div);

    auto* tRow = new QHBoxLayout();
    tRow->setSpacing(6);
    auto* tLbl = new QLabel("Focus");
    tLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 8.5pt; font-weight: 600;").arg(m_pal.fgMuted));
    tRow->addWidget(tLbl);

    const QString chipStyle = QStringLiteral(
        "QPushButton { background: rgba(255,255,255,14); color: %1; border: 1px solid rgba(255,255,255,22); border-radius: 7px; padding: 3px 8px; font-size: 8pt; font-weight: 600; }"
        "QPushButton:hover { background: rgba(125,207,255,44); }").arg(m_pal.fg);
    for (int mins : {5, 15, 25}) {
        auto* b = new QPushButton(QStringLiteral("%1m").arg(mins));
        b->setCursor(Qt::PointingHandCursor);
        b->setStyleSheet(chipStyle);
        connect(b, &QPushButton::clicked, this, [this, mins]() {
            hide();
            emit timerRequested(mins * 60);
        });
        tRow->addWidget(b);
    }
    tRow->addStretch(1);
    m_stopTimerBtn = new QPushButton("Stop");
    m_stopTimerBtn->setCursor(Qt::PointingHandCursor);
    m_stopTimerBtn->setStyleSheet(chipStyle);
    m_stopTimerBtn->hide();
    connect(m_stopTimerBtn, &QPushButton::clicked, this, [this]() {
        emit timerRequested(0);
    });
    tRow->addWidget(m_stopTimerBtn);
    root->addLayout(tRow);

    refreshDate();
}

void CalendarPopup::refreshDate() {
    m_dateLbl->setText(QDate::currentDate().toString("dddd, d MMMM yyyy"));
    m_calendar->setSelectedDate(QDate::currentDate());
}

void CalendarPopup::setTimerActive(bool active) {
    if (m_stopTimerBtn) m_stopTimerBtn->setVisible(active);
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
    setFixedWidth(308);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 14, 14, 14);
    root->setSpacing(8);

    auto* head = new QHBoxLayout();
    auto* title = new QLabel("Network");
    title->setStyleSheet(QStringLiteral("color: %1; font-weight: 600; font-size: 10pt;").arg(m_pal.fg));
    head->addWidget(title);
    head->addStretch(1);

    const QString bStyle = QStringLiteral(
        "QPushButton { background: rgba(255,255,255,16); color: %1; border: 1px solid rgba(255,255,255,24); border-radius: 8px; padding: 4px 10px; font-size: 8.5pt; }"
        "QPushButton:hover { background: rgba(125,207,255,44); }"
        "QPushButton:disabled { color: %2; background: rgba(255,255,255,8); }")
        .arg(m_pal.fg, m_pal.fgDim);

    m_scanBtn = new QPushButton("Scan");
    m_scanBtn->setCursor(Qt::PointingHandCursor);
    m_scanBtn->setStyleSheet(bStyle);
    connect(m_scanBtn, &QPushButton::clicked, this, [this]() {
        setScanning(true);
        emit wifiScanRequested();
    });
    head->addWidget(m_scanBtn);
    root->addLayout(head);

    m_stateLbl = new QLabel("Checking…");
    m_stateLbl->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(m_pal.ok));
    root->addWidget(m_stateLbl);

    m_detailLbl = new QLabel();
    m_detailLbl->setWordWrap(true);
    m_detailLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 8.5pt;").arg(m_pal.fgMuted));
    root->addWidget(m_detailLbl);

    auto* scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setMaximumHeight(184);
    scroll->setStyleSheet("QScrollArea { background: transparent; } QScrollBar:vertical { width: 5px; background: transparent; } QScrollBar::handle:vertical { background: rgba(255,255,255,48); border-radius: 2px; }");

    m_listHost = new QWidget();
    m_listHost->setStyleSheet("background: transparent;");
    m_listLayout = new QVBoxLayout(m_listHost);
    m_listLayout->setContentsMargins(0, 0, 2, 0);
    m_listLayout->setSpacing(4);
    scroll->setWidget(m_listHost);
    root->addWidget(scroll);

    // Inline password prompt for secured Wi-Fi networks (never stored or logged).
    m_pwRow = new QWidget();
    m_pwRow->setStyleSheet("background: rgba(255,255,255,10); border: 1px solid rgba(125,207,255,55); border-radius: 10px;");
    auto* pwCol = new QVBoxLayout(m_pwRow);
    pwCol->setContentsMargins(8, 7, 8, 7);
    pwCol->setSpacing(6);
    m_pwTargetLbl = new QLabel();
    m_pwTargetLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 8.5pt; font-weight: 600; background: transparent; border: none;").arg(m_pal.fg));
    pwCol->addWidget(m_pwTargetLbl);

    auto* pwInputRow = new QHBoxLayout();
    pwInputRow->setSpacing(6);
    m_pwEdit = new QLineEdit();
    m_pwEdit->setEchoMode(QLineEdit::Password);
    m_pwEdit->setPlaceholderText("Wi-Fi password");
    m_pwEdit->setStyleSheet(QStringLiteral(
        "QLineEdit { background: rgba(12,14,24,200); color: %1; border: 1px solid rgba(255,255,255,28); border-radius: 7px; padding: 4px 8px; font-size: 8.5pt; }").arg(m_pal.fg));
    pwInputRow->addWidget(m_pwEdit, 1);

    auto submitPw = [this]() {
        const QString ssid = m_pendingSsid;
        const QString pw = m_pwEdit->text();
        m_pwEdit->clear();
        closePasswordPrompt();
        if (!ssid.isEmpty()) {
            setActionFeedback(true, QStringLiteral("Connecting to %1…").arg(ssid));
            emit wifiConnectRequested(ssid, pw);
        }
    };
    connect(m_pwEdit, &QLineEdit::returnPressed, this, submitPw);

    auto* joinBtn = new QPushButton("Join");
    joinBtn->setCursor(Qt::PointingHandCursor);
    joinBtn->setStyleSheet(bStyle);
    connect(joinBtn, &QPushButton::clicked, this, submitPw);
    pwInputRow->addWidget(joinBtn);

    auto* cancelBtn = new QPushButton("×");
    cancelBtn->setFixedWidth(26);
    cancelBtn->setCursor(Qt::PointingHandCursor);
    cancelBtn->setStyleSheet(bStyle);
    connect(cancelBtn, &QPushButton::clicked, this, &NetworkPopup::closePasswordPrompt);
    pwInputRow->addWidget(cancelBtn);
    pwCol->addLayout(pwInputRow);
    m_pwRow->hide();
    root->addWidget(m_pwRow);

    m_feedbackLbl = new QLabel();
    m_feedbackLbl->setWordWrap(true);
    m_feedbackLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 8pt;").arg(m_pal.fgMuted));
    m_feedbackLbl->hide();
    root->addWidget(m_feedbackLbl);

    auto* btnRow = new QHBoxLayout();
    btnRow->setSpacing(6);
    m_wifiBtn = new QPushButton("Wi-Fi");
    m_wifiBtn->setCursor(Qt::PointingHandCursor);
    m_wifiBtn->setStyleSheet(bStyle);
    m_wifiBtn->hide();
    connect(m_wifiBtn, &QPushButton::clicked, this, [this]() {
        emit wifiToggleRequested(!m_wifiEnabled);
    });
    btnRow->addWidget(m_wifiBtn);

    m_discBtn = new QPushButton("Disconnect");
    m_discBtn->setCursor(Qt::PointingHandCursor);
    m_discBtn->setStyleSheet(bStyle);
    m_discBtn->hide();
    connect(m_discBtn, &QPushButton::clicked, this, [this]() {
        if (!m_activeConn.isEmpty()) emit disconnectRequested(m_activeConn);
    });
    btnRow->addWidget(m_discBtn);

    btnRow->addStretch(1);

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
    root->addLayout(btnRow);
}

void NetworkPopup::openPasswordPrompt(const QString& ssid) {
    m_pendingSsid = ssid;
    m_pwTargetLbl->setText(QStringLiteral("Connect to %1").arg(ssid));
    m_pwEdit->clear();
    m_pwRow->show();
    m_pwEdit->setFocus();
    adjustSize();
}

void NetworkPopup::closePasswordPrompt() {
    m_pendingSsid.clear();
    m_pwEdit->clear();
    m_pwRow->hide();
    adjustSize();
}

void NetworkPopup::setScanning(bool scanning) {
    m_scanBtn->setEnabled(!scanning);
    m_scanBtn->setText(scanning ? "Scanning…" : "Scan");
}

void NetworkPopup::setActionFeedback(bool ok, const QString& message) {
    if (message.isEmpty()) {
        m_feedbackLbl->hide();
        return;
    }
    m_feedbackLbl->setText(message);
    m_feedbackLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 8pt;")
                                     .arg(ok ? m_pal.ok : m_pal.danger));
    m_feedbackLbl->show();
    adjustSize();
}

void NetworkPopup::updateStatus(const blood::NetworkStatus& status) {
    m_wifiEnabled = status.wifiEnabled;
    m_activeConn = status.connected ? status.connection : QString();
    if (!status.available) {
        m_stateLbl->setText("Unavailable");
        m_stateLbl->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(m_pal.fgMuted));
        m_detailLbl->setText(status.detail);
        m_wifiBtn->hide();
        m_discBtn->hide();
        m_scanBtn->setEnabled(false);
        return;
    }
    if (status.connected) {
        m_stateLbl->setText(status.connType == "ethernet" ? "Connected (LAN)" : "Connected");
        m_stateLbl->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(m_pal.ok));
        m_discBtn->setVisible(!m_activeConn.isEmpty());
    } else {
        m_stateLbl->setText("Disconnected");
        m_stateLbl->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(m_pal.warn));
        m_discBtn->hide();
    }
    m_detailLbl->setText(status.detail);
    if (status.wifiAvailable) {
        m_wifiBtn->setText(status.wifiEnabled ? "Wi-Fi Off" : "Wi-Fi On");
        m_wifiBtn->show();
        m_scanBtn->setEnabled(status.wifiEnabled);
    } else {
        m_wifiBtn->hide();
        m_scanBtn->setEnabled(false);
    }
}

void NetworkPopup::updateWifiList(const QVector<blood::WifiNetwork>& networks) {
    setScanning(false);
    while (QLayoutItem* item = m_listLayout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    if (networks.isEmpty()) {
        auto* empty = new QLabel(m_wifiEnabled ? "No Wi-Fi networks found." : "Wi-Fi is turned off.");
        empty->setStyleSheet(QStringLiteral("color: %1; font-size: 8.5pt; padding: 6px 2px;").arg(m_pal.fgDim));
        m_listLayout->addWidget(empty);
        adjustSize();
        return;
    }
    for (const blood::WifiNetwork& net : networks) {
        auto* rowBtn = new QPushButton();
        rowBtn->setCursor(Qt::PointingHandCursor);
        rowBtn->setStyleSheet(net.inUse
            ? QStringLiteral(
                "QPushButton { background: rgba(115,218,202,34); color: %1; border: 1px solid rgba(115,218,202,110); border-radius: 9px; padding: 6px 8px; text-align: left; }")
                .arg(m_pal.fg)
            : QStringLiteral(
                "QPushButton { background: rgba(255,255,255,10); color: %1; border: 1px solid rgba(255,255,255,14); border-radius: 9px; padding: 6px 8px; text-align: left; }"
                "QPushButton:hover { background: rgba(125,207,255,34); border-color: rgba(125,207,255,95); }")
                .arg(m_pal.fg));
        auto* rowLay = new QHBoxLayout(rowBtn);
        rowLay->setContentsMargins(6, 2, 6, 2);
        rowLay->setSpacing(6);

        auto* ico = new QLabel();
        ico->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        ico->setPixmap(icons::wifi(net.inUse ? QColor(m_pal.ok) : QColor(m_pal.fg), true, true, 13).pixmap(13, 13));
        rowLay->addWidget(ico);

        const QString display = net.ssid.length() > 22 ? net.ssid.left(20) + "…" : net.ssid;
        auto* nameLbl = new QLabel(display);
        nameLbl->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        nameLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 8.5pt; font-weight: %2; background: transparent; border: none;")
                                   .arg(m_pal.fg, net.inUse ? "700" : "500"));
        rowLay->addWidget(nameLbl, 1);

        const QString meta = net.inUse
            ? QStringLiteral("Active · %1%").arg(net.signal)
            : (net.security.isEmpty() ? QStringLiteral("Open · %1%").arg(net.signal)
                                      : QStringLiteral("Lock · %1%").arg(net.signal));
        auto* metaLbl = new QLabel(meta);
        metaLbl->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        metaLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 7.5pt; background: transparent; border: none;")
                                   .arg(net.inUse ? m_pal.ok : m_pal.fgDim));
        rowLay->addWidget(metaLbl);

        connect(rowBtn, &QPushButton::clicked, this, [this, net]() {
            if (net.inUse) return;
            if (net.security.isEmpty()) {
                closePasswordPrompt();
                setActionFeedback(true, QStringLiteral("Connecting to %1…").arg(net.ssid));
                emit wifiConnectRequested(net.ssid, {});
            } else {
                openPasswordPrompt(net.ssid);
            }
        });
        m_listLayout->addWidget(rowBtn);
    }
    adjustSize();
}

ControlCenterPopup::ControlCenterPopup(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent)
    : GlassPopup(ewmh, palette, parent) {
    setFixedWidth(292);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 14, 14, 14);
    root->setSpacing(10);

    auto* title = new QLabel("Control Center");
    title->setStyleSheet(QStringLiteral("color: %1; font-weight: 700; font-size: 10pt;").arg(m_pal.fg));
    root->addWidget(title);

    const QString tileStyle = QStringLiteral(
        "QPushButton { background: rgba(255,255,255,14); color: %1; border: 1px solid rgba(255,255,255,22); border-radius: 10px; padding: 8px 6px; font-size: 8.5pt; font-weight: 600; }"
        "QPushButton:hover { background: rgba(125,207,255,40); border-color: rgba(125,207,255,95); }"
        "QPushButton:disabled { color: %2; background: rgba(255,255,255,6); }")
        .arg(m_pal.fg, m_pal.fgDim);

    auto* tiles = new QGridLayout();
    tiles->setSpacing(8);

    m_wifiTile = new QPushButton(" Wi-Fi");
    m_wifiTile->setIcon(icons::wifi(QColor(m_pal.fg), false, true, 13));
    m_wifiTile->setIconSize(QSize(13, 13));
    m_wifiTile->setCursor(Qt::PointingHandCursor);
    m_wifiTile->setStyleSheet(tileStyle);
    connect(m_wifiTile, &QPushButton::clicked, this, [this]() {
        emit wifiToggleRequested(!m_wifiEnabled);
    });
    tiles->addWidget(m_wifiTile, 0, 0);

    m_muteTile = new QPushButton(" Mute");
    m_muteTile->setIcon(icons::volume(QColor(m_pal.fg), 50, false, true, 13));
    m_muteTile->setIconSize(QSize(13, 13));
    m_muteTile->setCursor(Qt::PointingHandCursor);
    m_muteTile->setStyleSheet(tileStyle);
    connect(m_muteTile, &QPushButton::clicked, this, [this]() { emit muteRequested(m_control); });
    tiles->addWidget(m_muteTile, 0, 1);

    auto* shotTile = new QPushButton(" Shot");
    shotTile->setIcon(icons::camera(QColor(m_pal.fg), 13));
    shotTile->setIconSize(QSize(13, 13));
    shotTile->setCursor(Qt::PointingHandCursor);
    shotTile->setStyleSheet(tileStyle);
    connect(shotTile, &QPushButton::clicked, this, [this]() {
        hide();
        emit screenshotRequested(220);
    });
    tiles->addWidget(shotTile, 1, 0);

    auto* delayShotTile = new QPushButton(" 3s Shot");
    delayShotTile->setIcon(icons::camera(QColor(m_pal.accent), 13));
    delayShotTile->setIconSize(QSize(13, 13));
    delayShotTile->setCursor(Qt::PointingHandCursor);
    delayShotTile->setStyleSheet(tileStyle);
    connect(delayShotTile, &QPushButton::clicked, this, [this]() {
        hide();
        emit screenshotRequested(3000);
    });
    tiles->addWidget(delayShotTile, 1, 1);

    auto* lockTile = new QPushButton(" Lock");
    lockTile->setIcon(icons::lock(QColor(m_pal.fg), 13));
    lockTile->setIconSize(QSize(13, 13));
    lockTile->setCursor(Qt::PointingHandCursor);
    lockTile->setStyleSheet(tileStyle);
    connect(lockTile, &QPushButton::clicked, this, [this]() {
        hide();
        emit lockRequested();
    });
    tiles->addWidget(lockTile, 2, 0);

    auto* cfgTile = new QPushButton(" Settings");
    cfgTile->setIcon(icons::settings(13));
    cfgTile->setIconSize(QSize(13, 13));
    cfgTile->setCursor(Qt::PointingHandCursor);
    cfgTile->setStyleSheet(tileStyle);
    connect(cfgTile, &QPushButton::clicked, this, [this]() {
        hide();
        if (QFileInfo::exists("/usr/local/bin/coustom-settings"))
            QProcess::startDetached("/usr/local/bin/coustom-settings", {});
        else
            QProcess::startDetached("python3", {"/opt/coustom-os/de/settings.py"});
    });
    tiles->addWidget(cfgTile, 2, 1);
    root->addLayout(tiles);

    const QString sliderStyle = QStringLiteral(
        "QSlider::groove:horizontal { height: 6px; background: rgba(255,255,255,26); border-radius: 3px; }"
        "QSlider::sub-page:horizontal { background: %1; border-radius: 3px; }"
        "QSlider::handle:horizontal { width: 14px; height: 14px; margin: -4px 0; border-radius: 7px; background: #e4e8f7; }")
        .arg(m_pal.accent);

    // Display brightness
    auto* brHead = new QHBoxLayout();
    auto* brLbl = new QLabel("Display");
    brLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 8.5pt; font-weight: 600;").arg(m_pal.fgMuted));
    brHead->addWidget(brLbl);
    brHead->addStretch(1);
    m_brPctLbl = new QLabel("--");
    m_brPctLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 8.5pt; font-weight: 600;").arg(m_pal.accent));
    brHead->addWidget(m_brPctLbl);
    root->addLayout(brHead);

    m_brSlider = new QSlider(Qt::Horizontal);
    m_brSlider->setRange(1, 100);
    m_brSlider->setStyleSheet(sliderStyle);
    connect(m_brSlider, &QSlider::valueChanged, this, [this](int val) {
        if (m_updating) return;
        m_brPctLbl->setText(QStringLiteral("%1%").arg(val));
        emit brightnessRequested(val);
    });
    root->addWidget(m_brSlider);

    m_brDetailLbl = new QLabel();
    m_brDetailLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 7.5pt;").arg(m_pal.fgDim));
    m_brDetailLbl->hide();
    root->addWidget(m_brDetailLbl);

    // Audio volume
    auto* volHead = new QHBoxLayout();
    auto* volLbl = new QLabel("Sound");
    volLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 8.5pt; font-weight: 600;").arg(m_pal.fgMuted));
    volHead->addWidget(volLbl);
    volHead->addStretch(1);
    m_volPctLbl = new QLabel("--");
    m_volPctLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 8.5pt; font-weight: 600;").arg(m_pal.accent));
    volHead->addWidget(m_volPctLbl);
    root->addLayout(volHead);

    m_volSlider = new QSlider(Qt::Horizontal);
    m_volSlider->setRange(0, 100);
    m_volSlider->setStyleSheet(sliderStyle);
    connect(m_volSlider, &QSlider::valueChanged, this, [this](int val) {
        if (m_updating) return;
        m_volPctLbl->setText(QStringLiteral("%1%").arg(val));
        emit volumeRequested(val, m_control);
    });
    root->addWidget(m_volSlider);

    // Smart Power Profile (Infinity X style: Saver / Balanced / Performance)
    auto* pLbl = new QLabel("Power Profile");
    pLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 8.5pt; font-weight: 600;").arg(m_pal.fgMuted));
    root->addWidget(pLbl);

    auto* pRow = new QHBoxLayout();
    pRow->setSpacing(6);
    struct ProfSpec { const char* key; const char* label; };
    for (const ProfSpec& sp : {ProfSpec{"power-saver", "Saver"}, {"balanced", "Balanced"}, {"performance", "Perf"}}) {
        auto* btn = new QPushButton(sp.label);
        btn->setCheckable(true);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setStyleSheet(QStringLiteral(
            "QPushButton { background: rgba(255,255,255,10); color: %1; border: 1px solid rgba(255,255,255,18); border-radius: 8px; padding: 5px 6px; font-size: 8pt; font-weight: 600; }"
            "QPushButton:checked { background: rgba(125,207,255,48); color: #e8ecf8; border-color: rgba(125,207,255,140); }"
            "QPushButton:hover { background: rgba(125,207,255,26); }"
            "QPushButton:disabled { color: %2; background: rgba(255,255,255,5); }")
            .arg(m_pal.fgMuted, m_pal.fgDim));
        const QString key = QString::fromLatin1(sp.key);
        connect(btn, &QPushButton::clicked, this, [this, key]() {
            emit powerProfileRequested(key);
        });
        pRow->addWidget(btn, 1);
        m_profileBtns.push_back({btn, key});
    }
    root->addLayout(pRow);

    m_profileNoteLbl = new QLabel();
    m_profileNoteLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 7.5pt;").arg(m_pal.fgDim));
    m_profileNoteLbl->hide();
    root->addWidget(m_profileNoteLbl);
}

void ControlCenterPopup::setPowerProfileState(const QString& active, bool available) {
    for (const auto& [btn, key] : m_profileBtns) {
        btn->setEnabled(available);
        btn->setChecked(available && key == active);
    }
    if (m_profileNoteLbl) {
        m_profileNoteLbl->setText(available ? QString() : QStringLiteral("Unavailable (no cpufreq/power-profiles-daemon)"));
        m_profileNoteLbl->setVisible(!available);
    }
}

void ControlCenterPopup::updateStatus(const blood::StatusSnapshot& snap) {
    m_updating = true;
    m_control = snap.volume.control.isEmpty() ? QStringLiteral("Master") : snap.volume.control;
    m_wifiEnabled = snap.network.wifiEnabled;

    m_wifiTile->setEnabled(snap.network.available && snap.network.wifiAvailable);
    m_wifiTile->setIcon(icons::wifi(
        snap.network.wifiEnabled ? QColor(m_pal.ok) : QColor(m_pal.fg),
        snap.network.connected,
        snap.network.wifiAvailable,
        13));
    m_wifiTile->setText(snap.network.wifiEnabled ? " Wi-Fi On" : " Wi-Fi Off");

    m_muteTile->setEnabled(snap.volume.available);
    m_muteTile->setIcon(icons::volume(
        snap.volume.muted ? QColor(m_pal.danger) : QColor(m_pal.fg),
        snap.volume.percent,
        snap.volume.muted,
        snap.volume.available,
        13));
    m_muteTile->setText(snap.volume.muted ? " Unmute" : " Mute");

    m_volSlider->setEnabled(snap.volume.available);
    if (snap.volume.available) {
        m_volSlider->setValue(snap.volume.percent);
        m_volPctLbl->setText(snap.volume.muted ? "Muted" : QStringLiteral("%1%").arg(snap.volume.percent));
    } else {
        m_volPctLbl->setText("--");
    }

    m_brSlider->setEnabled(snap.brightness.available);
    if (snap.brightness.available) {
        m_brSlider->setValue(qBound(1, snap.brightness.percent, 100));
        m_brPctLbl->setText(QStringLiteral("%1%").arg(snap.brightness.percent));
        m_brDetailLbl->hide();
    } else {
        m_brPctLbl->setText("--");
        m_brDetailLbl->setText(snap.brightness.detail.isEmpty() ? "No backlight control" : snap.brightness.detail);
        m_brDetailLbl->show();
    }
    m_updating = false;
}

ClipboardPopup::ClipboardPopup(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent)
    : GlassPopup(ewmh, palette, parent) {
    setFixedWidth(308);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 14, 14, 14);
    root->setSpacing(8);

    auto* head = new QHBoxLayout();
    auto* title = new QLabel("Clipboard");
    title->setStyleSheet(QStringLiteral("color: %1; font-weight: 700; font-size: 10pt;").arg(m_pal.fg));
    head->addWidget(title);
    head->addStretch(1);

    auto* clearBtn = new QPushButton("Clear");
    clearBtn->setCursor(Qt::PointingHandCursor);
    clearBtn->setStyleSheet(QStringLiteral(
        "QPushButton { background: rgba(247,118,142,26); color: %1; border: 1px solid rgba(247,118,142,95); border-radius: 7px; padding: 3px 9px; font-size: 8pt; font-weight: 600; }"
        "QPushButton:hover { background: rgba(247,118,142,54); }").arg(m_pal.danger));
    connect(clearBtn, &QPushButton::clicked, this, [this]() { emit clearRequested(); });
    head->addWidget(clearBtn);
    root->addLayout(head);

    auto* note = new QLabel("In-memory only · automatically wiped on lock");
    note->setStyleSheet(QStringLiteral("color: %1; font-size: 7.5pt;").arg(m_pal.fgDim));
    root->addWidget(note);

    auto* scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setMaximumHeight(220);
    scroll->setStyleSheet("QScrollArea { background: transparent; } QScrollBar:vertical { width: 5px; background: transparent; } QScrollBar::handle:vertical { background: rgba(255,255,255,48); border-radius: 2px; }");

    auto* host = new QWidget();
    host->setStyleSheet("background: transparent;");
    m_listLayout = new QVBoxLayout(host);
    m_listLayout->setContentsMargins(0, 0, 2, 0);
    m_listLayout->setSpacing(4);
    scroll->setWidget(host);
    root->addWidget(scroll);
}

void ClipboardPopup::setItems(const QStringList& items) {
    while (QLayoutItem* item = m_listLayout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    if (items.isEmpty()) {
        auto* empty = new QLabel("Clipboard history is empty.");
        empty->setStyleSheet(QStringLiteral("color: %1; font-size: 8.5pt; padding: 10px 2px;").arg(m_pal.fgDim));
        m_listLayout->addWidget(empty);
        adjustSize();
        return;
    }
    for (const QString& text : items) {
        QString preview = text.simplified();
        if (preview.length() > 44) preview = preview.left(41) + "…";
        auto* btn = new QPushButton(preview);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setToolTip(text.left(240));
        btn->setStyleSheet(QStringLiteral(
            "QPushButton { background: rgba(255,255,255,10); color: %1; border: 1px solid rgba(255,255,255,14); border-radius: 8px; padding: 7px 9px; text-align: left; font-size: 8.5pt; }"
            "QPushButton:hover { background: rgba(125,207,255,34); border-color: rgba(125,207,255,95); }").arg(m_pal.fg));
        connect(btn, &QPushButton::clicked, this, [this, text]() {
            hide();
            emit itemChosen(text);
        });
        m_listLayout->addWidget(btn);
    }
    adjustSize();
}

}  // namespace coustom::ui
