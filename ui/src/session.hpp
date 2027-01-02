#pragma once

#include "blood.hpp"
#include "desktop.hpp"
#include "dock.hpp"
#include "ewmh.hpp"
#include "launcher.hpp"
#include "notifications.hpp"
#include "popups.hpp"
#include "switcher.hpp"
#include "theme.hpp"
#include "topbar.hpp"

#include <QFileSystemWatcher>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVector>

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
    void syncWorkspaces(int count, int current);
    void refreshNowPlaying();
    void reloadHubConfig();
    void refreshPowerProfile();
    void setPowerProfile(const QString& profile);
    void startFocusTimer(int seconds);
    void recordClipboard();
    void clearClipboardHistory();
    void handleHotkey(const QString& action);
    void takeScreenshot(int delayMs = 0);
    void captureScreenNow();
    QVector<ewmh::WindowInfo> orderedMruWindows() const;
    void togglePopup(GlassPopup* popup, QWidget* anchor);
    void lockSession();

    theme::Palette m_pal;
    ewmh::EwmhManager m_ewmh;
    blood::BloodClient m_blood;
    blood::StatusSnapshot m_lastStatus;
    QVector<quint64> m_mruOrder;
    QVector<ewmh::WindowInfo> m_cachedWindows;
    QSet<int> m_occupiedWorkspaces;
    int m_desktopCount = 1;
    int m_currentDesktop = 0;

    DesktopSurface* m_desktop = nullptr;
    TopBar* m_topBar = nullptr;
    DockBar* m_dock = nullptr;
    SpotlightLauncher* m_launcher = nullptr;
    WindowSwitcher* m_switcher = nullptr;
    CalendarPopup* m_calPopup = nullptr;
    VolumePopup* m_volPopup = nullptr;
    NetworkPopup* m_netPopup = nullptr;
    ControlCenterPopup* m_ctrlPopup = nullptr;
    ClipboardPopup* m_clipPopup = nullptr;
    NotificationDaemon* m_notifications = nullptr;
    QFileSystemWatcher m_mediaWatcher;
    QFileSystemWatcher m_hubWatcher;
    QString m_hubFile;
    QString m_mediaDir;
    QString m_mediaFile;
    QStringList m_clipHistory;
    bool m_ignoreClipChange = false;
    int m_focusRemaining = 0;
    QTimer m_focusTimer;
    QTimer m_statusTimer;
};

}  // namespace coustom::ui
