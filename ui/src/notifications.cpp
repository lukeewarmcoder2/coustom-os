#include "notifications.hpp"
#include "design.hpp"
#include "icons.hpp"

#include <QApplication>
#include <QDBusConnection>
#include <QDBusError>
#include <QDateTime>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>
#include <cstdio>

namespace coustom::ui {

namespace {
constexpr const char* kService = "org.freedesktop.Notifications";
constexpr const char* kPath    = "/org/freedesktop/Notifications";
constexpr const char* kIface   = "org.freedesktop.Notifications";

constexpr int kToastWidth   = 352;
constexpr int kMaxVisible   = 4;
constexpr int kToastGap     = 10;
constexpr int kEdgeMargin   = 12;
constexpr int kDefaultExpMs = 5000;
constexpr int kShadowPad    = 8;
constexpr int kOuterRadius  = 16;

int extractUrgency(const QVariantMap& hints) {
    if (!hints.contains("urgency")) return 1;
    const QVariant v = hints.value("urgency");
    if (v.canConvert<int>()) return qBound(0, v.toInt(), 2);
    const QByteArray b = v.toByteArray();
    if (!b.isEmpty()) return qBound(0, static_cast<int>(static_cast<unsigned char>(b[0])), 2);
    return 1;
}

QIcon makeCloseIcon(const QColor& fg, int size = 12) {
    QPixmap pm(size * 2, size * 2);
    pm.fill(Qt::transparent);
    pm.setDevicePixelRatio(2.0);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(fg, 1.5, Qt::SolidLine, Qt::RoundCap));
    constexpr qreal pad = 2.6;
    p.drawLine(QPointF(pad, pad), QPointF(size - pad, size - pad));
    p.drawLine(QPointF(size - pad, pad), QPointF(pad, size - pad));
    return QIcon(pm);
}
}  // namespace

ToastPopup::ToastPopup(const NotificationPayload& payload, ewmh::EwmhManager* ewmh,
                       const theme::Palette& palette, QWidget* parent)
    : QWidget(parent), m_id(payload.id), m_ewmh(ewmh), m_pal(palette) {
    setObjectName("CoustomToast");
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint
                   | Qt::Tool | Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::PointingHandCursor);

    const bool comp = m_ewmh && m_ewmh->isComposited();
    const int pad = comp ? kShadowPad : 0;
    setFixedWidth(kToastWidth + 2 * pad);

    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(pad + 18, pad + 11, pad + 12, pad + 14);
    row->setSpacing(10);

    auto* textCol = new QVBoxLayout();
    textCol->setSpacing(3);

    auto* head = new QHBoxLayout();
    head->setSpacing(6);
    m_appLbl = new QLabel();
    m_appLbl->setTextFormat(Qt::PlainText);
    m_appLbl->setStyleSheet("color: #8b95b8; font-size: 10px; font-weight: 700; letter-spacing: 0.7px; background: transparent;");
    head->addWidget(m_appLbl, 1);

    auto* closeBtn = new QPushButton();
    closeBtn->setFixedSize(20, 20);
    closeBtn->setIcon(makeCloseIcon(QColor(design::kFgMuted), 11));
    closeBtn->setIconSize(QSize(11, 11));
    closeBtn->setFocusPolicy(Qt::NoFocus);
    closeBtn->setCursor(Qt::PointingHandCursor);
    closeBtn->setToolTip("Dismiss");
    closeBtn->setStyleSheet(
        "QPushButton { background: transparent; border: none; border-radius: 6px; padding: 0; }"
        "QPushButton:hover { background: rgba(255,255,255,22); }");
    connect(closeBtn, &QPushButton::clicked, this, [this]() { dismiss(2); });
    head->addWidget(closeBtn);
    textCol->addLayout(head);

    m_sumLbl = new QLabel();
    m_sumLbl->setTextFormat(Qt::PlainText);
    m_sumLbl->setWordWrap(true);
    m_sumLbl->setStyleSheet("color: #e8ecf8; font-size: 13px; font-weight: 700; background: transparent;");
    textCol->addWidget(m_sumLbl);

    m_bodyLbl = new QLabel();
    m_bodyLbl->setTextFormat(Qt::PlainText);
    m_bodyLbl->setWordWrap(true);
    m_bodyLbl->setStyleSheet("color: #b4bdd8; font-size: 12px; background: transparent;");
    textCol->addWidget(m_bodyLbl);

    row->addLayout(textCol, 1);

    m_expireTimer.setSingleShot(true);
    connect(&m_expireTimer, &QTimer::timeout, this, [this]() { dismiss(1); });

    m_tickTimer.setInterval(50);
    connect(&m_tickTimer, &QTimer::timeout, this, [this]() {
        if (m_expireTotalMs <= 0) return;
        const qint64 elapsed = QDateTime::currentMSecsSinceEpoch() - m_expireStartMs;
        m_progress = qBound(0.0, 1.0 - static_cast<qreal>(elapsed) / m_expireTotalMs, 1.0);
        update();
    });

    updatePayload(payload);
}

QColor ToastPopup::urgencyColor() const {
    if (m_urgency == 0) return QColor(design::kFgMuted);
    if (m_urgency == 2) return QColor(design::kDanger);
    return QColor(design::kAccent);
}

void ToastPopup::updatePayload(const NotificationPayload& payload) {
    m_urgency = payload.urgency;
    m_appLbl->setText((payload.appName.trimmed().isEmpty() ? QStringLiteral("NOTIFICATION")
                                                           : payload.appName.trimmed().toUpper()));
    m_sumLbl->setText(payload.summary);
    const QString cleanBody = payload.body.trimmed();
    m_bodyLbl->setVisible(!cleanBody.isEmpty());
    m_bodyLbl->setText(cleanBody);
    adjustSize();
    const bool comp = m_ewmh && m_ewmh->isComposited();
    if (comp) clearMask();
    else setMask(design::roundedRectMask(QRect(0, 0, width(), height()), kOuterRadius));
    startExpiry(payload.expireMs);
    update();
}

void ToastPopup::startExpiry(int expireMs) {
    m_expireTimer.stop();
    m_tickTimer.stop();
    m_expireTotalMs = expireMs;
    if (expireMs == 0) {
        m_progress = 1.0;
        return;
    }
    m_expireStartMs = QDateTime::currentMSecsSinceEpoch();
    m_progress = 1.0;
    m_expireTimer.start(qMax(100, expireMs));
    m_tickTimer.start();
}

void ToastPopup::dismiss(quint32 reason) {
    if (m_closed) return;
    m_closed = true;
    m_expireTimer.stop();
    m_tickTimer.stop();
    hide();
    emit closed(m_id, reason);
}

void ToastPopup::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const bool comp = m_ewmh && m_ewmh->isComposited();
    const QRectF card = comp
        ? QRectF(rect()).adjusted(kShadowPad, kShadowPad, -kShadowPad, -kShadowPad)
        : QRectF(rect()).adjusted(0.6, 0.6, -0.6, -0.6);

    if (comp) {
        for (int i = 3; i >= 1; --i) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(2, 4, 10, 18 + (3 - i) * 14));
            p.drawRoundedRect(card.adjusted(-i * 1.5, -i * 0.6 + 1.8, i * 1.5, i * 1.8),
                              kOuterRadius + i, kOuterRadius + i);
        }
    }

    QPainterPath clip;
    clip.addRoundedRect(card, kOuterRadius, kOuterRadius);
    p.save();
    p.setClipPath(clip);

    QLinearGradient bg(0, card.top(), 0, card.bottom());
    bg.setColorAt(0.0, QColor(28, 35, 58, comp ? 236 : 255));
    bg.setColorAt(1.0, QColor(17, 21, 36, comp ? 242 : 255));
    p.fillRect(card, bg);

    // Left urgency stripe
    const QColor uc = urgencyColor();
    QLinearGradient stripe(0, card.top(), 0, card.bottom());
    stripe.setColorAt(0.0, uc);
    stripe.setColorAt(1.0, m_urgency == 1 ? QColor(design::kAccentAlt) : uc.darker(120));
    p.fillRect(QRectF(card.left(), card.top(), 4.5, card.height()), stripe);

    // Bottom smooth expiry bar
    if (m_expireTotalMs > 0 && m_progress > 0.0) {
        const qreal bw = (card.width() - 4.5) * m_progress;
        p.fillRect(QRectF(card.left() + 4.5, card.bottom() - 2.5, bw, 2.5), uc);
    }
    p.restore();

    // Rim + top specular sheen
    QLinearGradient rim(card.left(), card.top(), card.right(), card.bottom());
    rim.setColorAt(0.0, QColor(uc.red(), uc.green(), uc.blue(), 140));
    rim.setColorAt(0.5, QColor(255, 255, 255, 38));
    rim.setColorAt(1.0, QColor(192, 163, 249, 100));
    p.setPen(QPen(rim, comp ? 1.0 : 1.4));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(card, kOuterRadius, kOuterRadius);

    p.setPen(QPen(QColor(255, 255, 255, 48), 1.0));
    p.drawLine(QPointF(card.left() + kOuterRadius, card.top() + 1.0),
               QPointF(card.right() - kOuterRadius, card.top() + 1.0));
}

void ToastPopup::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        dismiss(2);
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void ToastPopup::applyHints(bool sendMessage) {
    if (!m_ewmh || !m_ewmh->isValid()) return;
    const quint64 wid = static_cast<quint64>(winId());
    if (!wid) return;
    if (!sendMessage) QGuiApplication::sync();
    m_ewmh->setWindowType(wid, "_NET_WM_WINDOW_TYPE_NOTIFICATION");
    m_ewmh->addWmStates(wid, {"_NET_WM_STATE_SKIP_TASKBAR", "_NET_WM_STATE_SKIP_PAGER"}, sendMessage);
}

void ToastPopup::showNoFocus() {
    applyHints(false);
    show();
}

void ToastPopup::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    applyHints(false);
    QTimer::singleShot(0, this, [this]() { applyHints(true); });
}

// ---------------------------------------------------------------------------
// NotificationManager
// ---------------------------------------------------------------------------
NotificationManager::NotificationManager(ewmh::EwmhManager* ewmh, const theme::Palette& palette,
                                         QObject* parent)
    : QObject(parent), m_ewmh(ewmh), m_pal(palette) {}

quint32 NotificationManager::notify(const QString& appName, quint32 replacesId,
                                    const QString& appIcon, const QString& summary,
                                    const QString& body, const QVariantMap& hints,
                                    int expireTimeout) {
    const int expireMs = (expireTimeout < 0) ? kDefaultExpMs : expireTimeout;
    const int urgency = extractUrgency(hints);
    if (!summary.trimmed().isEmpty()) {
        emit notificationArrived(summary.trimmed());
    }

    if (replacesId > 0) {
        for (auto* t : m_visible) {
            if (t->id() == replacesId) {
                t->updatePayload({replacesId, appName, appIcon, summary, body, urgency, expireMs});
                relayout();
                return replacesId;
            }
        }
        for (auto& q : m_pending) {
            if (q.id == replacesId) {
                q = {replacesId, appName, appIcon, summary, body, urgency, expireMs};
                return replacesId;
            }
        }
    }

    const quint32 id = replacesId > 0 ? replacesId : m_nextId++;
    if (m_nextId == 0) m_nextId = 1;
    NotificationPayload p{id, appName, appIcon, summary, body, urgency, expireMs};
    if (m_visible.size() >= kMaxVisible) {
        m_pending.enqueue(p);
        return id;
    }
    showPayload(p);
    return id;
}

void NotificationManager::showPayload(const NotificationPayload& payload) {
    auto* toast = new ToastPopup(payload, m_ewmh, m_pal);
    connect(toast, &ToastPopup::closed, this, &NotificationManager::onToastClosed);
    m_visible.push_back(toast);
    relayout();
    toast->showNoFocus();
}

void NotificationManager::onToastClosed(quint32 id, quint32 reason) {
    for (int i = 0; i < m_visible.size(); ++i) {
        if (m_visible[i]->id() == id) {
            m_visible[i]->deleteLater();
            m_visible.removeAt(i);
            break;
        }
    }
    emit notificationClosed(id, reason);
    while (!m_pending.isEmpty() && m_visible.size() < kMaxVisible) {
        showPayload(m_pending.dequeue());
    }
    relayout();
}

bool NotificationManager::closeNotification(quint32 id, quint32 reason) {
    for (auto* t : m_visible) {
        if (t->id() == id) { t->dismiss(reason); return true; }
    }
    for (int i = 0; i < m_pending.size(); ++i) {
        if (m_pending[i].id == id) {
            m_pending.removeAt(i);
            emit notificationClosed(id, reason);
            return true;
        }
    }
    return false;
}

void NotificationManager::closeAll() {
    while (!m_pending.isEmpty()) {
        emit notificationClosed(m_pending.dequeue().id, 4);
    }
    const auto copy = m_visible;
    for (auto* t : copy) t->dismiss(4);
}

void NotificationManager::relayout() {
    QScreen* scr = QApplication::primaryScreen();
    if (!scr) return;
    const QRect g = scr->geometry();
    // macOS Notification Center style: top-right cleanly below the 28px top bar.
    int y = g.y() + m_pal.topBarHeight + kEdgeMargin;
    for (auto* t : m_visible) {
        t->adjustSize();
        const int x = g.x() + g.width() - t->width() - kEdgeMargin;
        t->move(x, y);
        y += t->height() + kToastGap;
    }
}

// ---------------------------------------------------------------------------
// NotificationDaemon (D-Bus service)
// ---------------------------------------------------------------------------
NotificationDaemon::NotificationDaemon(ewmh::EwmhManager* ewmh, const theme::Palette& palette,
                                       QObject* parent)
    : QObject(parent), m_manager(new NotificationManager(ewmh, palette, this)) {
    connect(m_manager, &NotificationManager::notificationClosed,
            this, &NotificationDaemon::NotificationClosed);
}

NotificationDaemon::~NotificationDaemon() {
    stop();
}

bool NotificationDaemon::start() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        std::fprintf(stderr, "[notifications] No D-Bus session bus; notifications disabled.\n");
        return false;
    }
    if (!bus.registerService(kService)) {
        std::fprintf(stderr, "[notifications] Failed to register %s: %s\n",
                     kService, qPrintable(bus.lastError().message()));
        return false;
    }
    const bool ok = bus.registerObject(
        kPath, kIface, this,
        QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals);
    if (!ok) {
        std::fprintf(stderr, "[notifications] Failed to register %s: %s\n",
                     kPath, qPrintable(bus.lastError().message()));
        bus.unregisterService(kService);
        return false;
    }
    m_registered = true;
    return true;
}

void NotificationDaemon::stop() {
    if (m_registered) {
        QDBusConnection bus = QDBusConnection::sessionBus();
        bus.unregisterObject(kPath);
        bus.unregisterService(kService);
        m_registered = false;
    }
    m_manager->closeAll();
}

QStringList NotificationDaemon::GetCapabilities() const {
    return {"body"};
}

QString NotificationDaemon::GetServerInformation(const QDBusMessage& msg) {
    msg.setDelayedReply(true);
    QDBusMessage reply = msg.createReply(
        QVariantList{"Coustom OS", "Coustom OS", "0.2.0", "1.2"});
    QDBusConnection::sessionBus().send(reply);
    return {};
}

quint32 NotificationDaemon::Notify(const QString& appName, quint32 replacesId,
                                   const QString& appIcon, const QString& summary,
                                   const QString& body, const QStringList&,
                                   const QVariantMap& hints, int expireTimeout) {
    return m_manager->notify(appName, replacesId, appIcon, summary, body, hints, expireTimeout);
}

void NotificationDaemon::CloseNotification(quint32 id) {
    m_manager->closeNotification(id, 3);
}

}  // namespace coustom::ui
