#include "session.hpp"

#include <QFileInfo>
#include <QProcess>

namespace coustom::ui {

ShellSession::ShellSession(QObject* parent) : QObject(parent) {
    const auto cfg = m_blood.loadConfig();
    if (!cfg.desktopBg.isEmpty()) m_pal.bgDeep = cfg.desktopBg;
    if (!cfg.accent.isEmpty()) m_pal.accent = cfg.accent;
    m_pal.fontFamily = cfg.fontFamily;
    m_pal.fontSize = cfg.fontSize;
}

void ShellSession::start() {
    m_topBar = new TopBar(&m_ewmh, m_pal);
    m_dock = new DockBar(&m_ewmh, m_pal);
    m_launcher = new SpotlightLauncher(&m_ewmh, m_pal);
    m_calPopup = new CalendarPopup(&m_ewmh, m_pal);
    m_volPopup = new VolumePopup(&m_ewmh, m_pal);
    m_netPopup = new NetworkPopup(&m_ewmh, m_pal);

    m_desktop = new DesktopSurface(
        &m_ewmh, &m_blood, m_pal,
        [this]() { closePopups(); },
        [this]() { lockSession(); });

    // Event-driven X11 window list updates (zero polling!).
    connect(&m_ewmh, &ewmh::EwmhManager::windowsChanged, this, &ShellSession::syncWindows);
    connect(m_dock, &DockBar::windowActivated, &m_ewmh, &ewmh::EwmhManager::activateWindow);

    // Launcher wiring
    auto toggleLauncher = [this]() {
        if (!m_launcher->isVisible()) {
            m_calPopup->hide();
            m_volPopup->hide();
            m_netPopup->hide();
            m_blood.refreshApps();
        }
        m_launcher->toggleCentered();
    };
    connect(m_topBar, &TopBar::launcherRequested, this, toggleLauncher);
    connect(m_dock, &DockBar::launcherClicked, this, toggleLauncher);
    connect(m_launcher, &SpotlightLauncher::lockRequested, this, &ShellSession::lockSession);
    connect(m_dock, &DockBar::lockClicked, this, &ShellSession::lockSession);
    connect(&m_blood, &blood::BloodClient::sysInfoUpdated, this, [this](const blood::SysInfo& info) {
        if (m_desktop) m_desktop->setSysInfo(info);
        if (m_launcher) m_launcher->setSysInfo(info);
    });

    // Tray popups
    connect(m_topBar, &TopBar::clockClicked, this, [this]() {
        m_calPopup->refreshDate();
        togglePopup(m_calPopup, m_topBar->clockButton());
    });
    connect(m_topBar, &TopBar::volumeClicked, this, [this]() {
        togglePopup(m_volPopup, m_topBar->volumeButton());
    });
    connect(m_topBar, &TopBar::networkClicked, this, [this]() {
        togglePopup(m_netPopup, m_topBar->networkButton());
    });

    // Blood JSON backend updates
    connect(&m_blood, &blood::BloodClient::statusUpdated, this, [this](const blood::StatusSnapshot& snap) {
        m_lastStatus = snap;
        m_topBar->updateStatus(snap);
        m_volPopup->updateStatus(snap.volume);
        m_netPopup->updateStatus(snap.network);
    });
    connect(&m_blood, &blood::BloodClient::volumeChanged, this, [this](const blood::VolumeStatus& v) {
        m_lastStatus.volume = v;
        m_topBar->updateStatus(m_lastStatus);
        m_volPopup->updateStatus(v);
    });
    connect(&m_blood, &blood::BloodClient::networkChanged, this, [this](const blood::NetworkStatus& n) {
        m_lastStatus.network = n;
        m_topBar->updateStatus(m_lastStatus);
        m_netPopup->updateStatus(n);
    });
    connect(&m_blood, &blood::BloodClient::appsLoaded, m_launcher, &SpotlightLauncher::setApps);

    // Popup controls -> Blood coustom-status actions
    connect(m_volPopup, &VolumePopup::volumeRequested, &m_blood, &blood::BloodClient::setVolume);
    connect(m_volPopup, &VolumePopup::muteRequested, &m_blood, &blood::BloodClient::toggleMute);
    connect(m_netPopup, &NetworkPopup::wifiToggleRequested, &m_blood, &blood::BloodClient::setWifiEnabled);

    // Show surfaces in strict stacking order
    m_desktop->show();
    m_topBar->show();
    m_dock->show();
    m_desktop->lower();

    // Start integrated D-Bus notification daemon (org.freedesktop.Notifications)
    m_notifications = new NotificationDaemon(&m_ewmh, m_pal, this);
    m_notifications->start();

    // Initial async Blood hydration + light 10s single-spawn parallel status refresh
    syncWindows();
    m_blood.refreshApps();
    m_blood.refreshStatus();
    m_blood.refreshSysInfo();
    m_statusTimer.setInterval(10000);
    connect(&m_statusTimer, &QTimer::timeout, &m_blood, &blood::BloodClient::refreshStatus);
    m_statusTimer.start();
}

void ShellSession::syncWindows() {
    const quint64 w1 = m_topBar ? static_cast<quint64>(m_topBar->winId()) : 0;
    const quint64 w2 = m_dock ? static_cast<quint64>(m_dock->winId()) : 0;
    if (m_dock) m_dock->setWindows(m_ewmh.windows(w1, w2));
    if (m_topBar) m_topBar->setActiveTitle(m_ewmh.activeTitle(w1, w2));
}

void ShellSession::closePopups() {
    if (m_launcher) m_launcher->hide();
    if (m_calPopup) m_calPopup->hide();
    if (m_volPopup) m_volPopup->hide();
    if (m_netPopup) m_netPopup->hide();
}

void ShellSession::togglePopup(GlassPopup* popup, QWidget* anchor) {
    if (popup->isVisible()) {
        popup->hide();
        return;
    }
    closePopups();
    popup->showBelow(anchor);
}

void ShellSession::lockSession() {
    closePopups();
    if (QFileInfo::exists("/usr/local/bin/coustom-lock")) {
        QProcess::startDetached("/usr/local/bin/coustom-lock", {});
    } else {
        QProcess::startDetached("python3", {"/opt/coustom-os/de/lockscreen.py"});
    }
}

}  // namespace coustom::ui
