#pragma once

#include "blood.hpp"
#include "desktop.hpp"
#include "dock.hpp"
#include "ewmh.hpp"
#include "launcher.hpp"
#include "notifications.hpp"
#include "popups.hpp"
#include "theme.hpp"
#include "topbar.hpp"

#include <QObject>
#include <QTimer>

namespace coustom::ui {

class ShellSession : public QObject {
    Q_OBJECT
public:
    explicit ShellSession(QObject* parent = nullptr);
    void start();
    void closePopups();

    DesktopSurface* desktop() const { return m_desktop; }
    TopBar* topBar() const { return m_topBar; }
    DockBar* dock() const { return m_dock; }
    SpotlightLauncher* launcher() const { return m_launcher; }

private:
    void syncWindows();
    void togglePopup(GlassPopup* popup, QWidget* anchor);
    void lockSession();

    theme::Palette m_pal;
    ewmh::EwmhManager m_ewmh;
    blood::BloodClient m_blood;
    blood::StatusSnapshot m_lastStatus;

    DesktopSurface* m_desktop = nullptr;
    TopBar* m_topBar = nullptr;
    DockBar* m_dock = nullptr;
    SpotlightLauncher* m_launcher = nullptr;
    CalendarPopup* m_calPopup = nullptr;
    VolumePopup* m_volPopup = nullptr;
    NetworkPopup* m_netPopup = nullptr;
    NotificationDaemon* m_notifications = nullptr;
    QTimer m_statusTimer;
};

}  // namespace coustom::ui
