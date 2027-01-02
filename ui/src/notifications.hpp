#pragma once

#include "ewmh.hpp"
#include "theme.hpp"

#include <QDBusMessage>
#include <QObject>
#include <QQueue>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>
#include <QVector>
#include <QWidget>

class QLabel;

namespace coustom::ui {

struct NotificationPayload {
    quint32 id = 0;
    QString appName;
    QString appIcon;
    QString summary;
    QString body;
    int urgency = 1;       // 0=low, 1=normal, 2=critical
    int expireMs = 5000;   // 0 = persistent
};

// Handcrafted Midnight Glass toast popup (non-focus-stealing, compositor-aware mask,
// urgency glow stripe, and draining expiry progress bar).
class ToastPopup : public QWidget {
    Q_OBJECT
public:
    ToastPopup(const NotificationPayload& payload, ewmh::EwmhManager* ewmh,
               const theme::Palette& palette, QWidget* parent = nullptr);

    quint32 id() const { return m_id; }
    void updatePayload(const NotificationPayload& payload);
    void dismiss(quint32 reason);
    void showNoFocus();

signals:
    void closed(quint32 id, quint32 reason);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void applyHints(bool sendMessage);
    void startExpiry(int expireMs);
    QColor urgencyColor() const;

    quint32 m_id = 0;
    int m_urgency = 1;
    bool m_closed = false;
    ewmh::EwmhManager* m_ewmh = nullptr;
    theme::Palette m_pal;

    QLabel* m_appLbl = nullptr;
    QLabel* m_sumLbl = nullptr;
    QLabel* m_bodyLbl = nullptr;
    QTimer m_expireTimer;
    QTimer m_tickTimer;
    qint64 m_expireStartMs = 0;
    int m_expireTotalMs = 0;
    qreal m_progress = 1.0;
};

// Manages stacking, replacement, queueing, and screen-edge placement (top-right below top bar).
class NotificationManager : public QObject {
    Q_OBJECT
public:
    NotificationManager(ewmh::EwmhManager* ewmh, const theme::Palette& palette,
                        QObject* parent = nullptr);

    quint32 notify(const QString& appName, quint32 replacesId, const QString& appIcon,
                   const QString& summary, const QString& body,
                   const QVariantMap& hints, int expireTimeout);
    bool closeNotification(quint32 id, quint32 reason = 3);
    void closeAll();

    QVector<ToastPopup*> visibleToasts() const { return m_visible; }

signals:
    void notificationClosed(quint32 id, quint32 reason);
    void notificationArrived(const QString& summary);

private:
    void showPayload(const NotificationPayload& payload);
    void onToastClosed(quint32 id, quint32 reason);
    void relayout();

    ewmh::EwmhManager* m_ewmh = nullptr;
    theme::Palette m_pal;
    quint32 m_nextId = 1;
    QVector<ToastPopup*> m_visible;
    QQueue<NotificationPayload> m_pending;
};

// D-Bus service exposing org.freedesktop.Notifications (spec 1.2) on the session bus.
class NotificationDaemon : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")
    Q_CLASSINFO("D-Bus Introspection",
        "<node>\n"
        "  <interface name=\"org.freedesktop.Notifications\">\n"
        "    <method name=\"GetCapabilities\">\n"
        "      <arg direction=\"out\" name=\"capabilities\" type=\"as\"/>\n"
        "    </method>\n"
        "    <method name=\"GetServerInformation\">\n"
        "      <arg direction=\"out\" name=\"name\" type=\"s\"/>\n"
        "      <arg direction=\"out\" name=\"vendor\" type=\"s\"/>\n"
        "      <arg direction=\"out\" name=\"version\" type=\"s\"/>\n"
        "      <arg direction=\"out\" name=\"spec_version\" type=\"s\"/>\n"
        "    </method>\n"
        "    <method name=\"Notify\">\n"
        "      <arg direction=\"in\" name=\"app_name\" type=\"s\"/>\n"
        "      <arg direction=\"in\" name=\"replaces_id\" type=\"u\"/>\n"
        "      <arg direction=\"in\" name=\"app_icon\" type=\"s\"/>\n"
        "      <arg direction=\"in\" name=\"summary\" type=\"s\"/>\n"
        "      <arg direction=\"in\" name=\"body\" type=\"s\"/>\n"
        "      <arg direction=\"in\" name=\"actions\" type=\"as\"/>\n"
        "      <arg direction=\"in\" name=\"hints\" type=\"a{sv}\"/>\n"
        "      <arg direction=\"in\" name=\"expire_timeout\" type=\"i\"/>\n"
        "      <arg direction=\"out\" name=\"id\" type=\"u\"/>\n"
        "    </method>\n"
        "    <method name=\"CloseNotification\">\n"
        "      <arg direction=\"in\" name=\"id\" type=\"u\"/>\n"
        "    </method>\n"
        "    <signal name=\"NotificationClosed\">\n"
        "      <arg name=\"id\" type=\"u\"/>\n"
        "      <arg name=\"reason\" type=\"u\"/>\n"
        "    </signal>\n"
        "  </interface>\n"
        "</node>\n")
public:
    NotificationDaemon(ewmh::EwmhManager* ewmh, const theme::Palette& palette,
                       QObject* parent = nullptr);
    ~NotificationDaemon() override;

    bool start();
    void stop();
    NotificationManager* manager() const { return m_manager; }

public slots:
    QStringList GetCapabilities() const;
    QString GetServerInformation(const QDBusMessage& msg);
    quint32 Notify(const QString& appName, quint32 replacesId, const QString& appIcon,
                   const QString& summary, const QString& body,
                   const QStringList& actions, const QVariantMap& hints, int expireTimeout);
    void CloseNotification(quint32 id);

signals:
    void NotificationClosed(quint32 id, quint32 reason);

private:
    NotificationManager* m_manager = nullptr;
    bool m_registered = false;
};

}  // namespace coustom::ui
