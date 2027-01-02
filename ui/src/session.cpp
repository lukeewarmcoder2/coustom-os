#include "session.hpp"

#include <QApplication>
#include <QClipboard>
#include <QCursor>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPixmap>
#include <QProcess>
#include <QScreen>
#include <QStandardPaths>
#include <csignal>
#include <unistd.h>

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
    m_switcher = new WindowSwitcher(&m_ewmh, m_pal);
    m_calPopup = new CalendarPopup(&m_ewmh, m_pal);
    m_volPopup = new VolumePopup(&m_ewmh, m_pal);
    m_netPopup = new NetworkPopup(&m_ewmh, m_pal);
    m_ctrlPopup = new ControlCenterPopup(&m_ewmh, m_pal);
    m_clipPopup = new ClipboardPopup(&m_ewmh, m_pal);

    m_desktop = new DesktopSurface(
        &m_ewmh, &m_blood, m_pal,
        [this]() { closePopups(); },
        [this]() { lockSession(); });

    // Event-driven X11 window list, workspaces, and global hotkeys (zero polling!).
    connect(&m_ewmh, &ewmh::EwmhManager::windowsChanged, this, &ShellSession::syncWindows);
    connect(&m_ewmh, &ewmh::EwmhManager::desktopsChanged, this, &ShellSession::syncWorkspaces);
    connect(&m_ewmh, &ewmh::EwmhManager::hotkeyPressed, this, &ShellSession::handleHotkey);
    connect(m_topBar, &TopBar::workspaceSelected, &m_ewmh, &ewmh::EwmhManager::switchDesktop);
    connect(m_dock, &DockBar::windowActivated, &m_ewmh, &ewmh::EwmhManager::activateWindow);
    connect(m_switcher, &WindowSwitcher::windowChosen, &m_ewmh, &ewmh::EwmhManager::activateWindow);

    // Launcher wiring
    auto toggleLauncher = [this]() {
        if (!m_launcher->isVisible()) {
            m_switcher->cancel();
            m_calPopup->hide();
            m_volPopup->hide();
            m_netPopup->hide();
            m_ctrlPopup->hide();
            m_clipPopup->hide();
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
        const bool opening = !m_netPopup->isVisible();
        togglePopup(m_netPopup, m_topBar->networkButton());
        if (opening) {
            m_netPopup->setActionFeedback(true, {});
            m_netPopup->setScanning(true);
            m_blood.scanWifi();
        }
    });
    connect(m_topBar, &TopBar::controlCenterClicked, this, [this]() {
        m_ctrlPopup->updateStatus(m_lastStatus);
        refreshPowerProfile();
        togglePopup(m_ctrlPopup, m_topBar->controlButton());
    });
    connect(m_topBar, &TopBar::clipboardClicked, this, [this]() {
        m_clipPopup->setItems(m_clipHistory);
        togglePopup(m_clipPopup, m_topBar->clipboardButton());
    });
    connect(m_calPopup, &CalendarPopup::timerRequested, this, &ShellSession::startFocusTimer);
    connect(m_clipPopup, &ClipboardPopup::itemChosen, this, [this](const QString& text) {
        m_ignoreClipChange = true;
        if (auto* cb = QApplication::clipboard()) cb->setText(text);
        m_ignoreClipChange = false;
    });
    connect(m_clipPopup, &ClipboardPopup::clearRequested, this, &ShellSession::clearClipboardHistory);

    if (auto* cb = QApplication::clipboard()) {
        connect(cb, &QClipboard::dataChanged, this, &ShellSession::recordClipboard);
    }

    m_focusTimer.setInterval(1000);
    connect(&m_focusTimer, &QTimer::timeout, this, [this]() {
        if (m_focusRemaining <= 1) {
            m_focusRemaining = 0;
            m_focusTimer.stop();
            m_topBar->setTimerRemaining(0);
            m_calPopup->setTimerActive(false);
            if (m_notifications && m_notifications->manager()) {
                m_notifications->manager()->notify(
                    "Coustom OS", 0, "alarm", "Focus timer complete",
                    "Take a short breather.", {}, 5000);
            }
            return;
        }
        --m_focusRemaining;
        m_topBar->setTimerRemaining(m_focusRemaining);
    });

    // Blood JSON backend updates
    connect(&m_blood, &blood::BloodClient::statusUpdated, this, [this](const blood::StatusSnapshot& snap) {
        m_lastStatus = snap;
        m_topBar->updateStatus(snap);
        m_volPopup->updateStatus(snap.volume);
        m_netPopup->updateStatus(snap.network);
        m_ctrlPopup->updateStatus(snap);
    });
    connect(&m_blood, &blood::BloodClient::volumeChanged, this, [this](const blood::VolumeStatus& v) {
        m_lastStatus.volume = v;
        m_topBar->updateStatus(m_lastStatus);
        m_volPopup->updateStatus(v);
        m_ctrlPopup->updateStatus(m_lastStatus);
    });
    connect(&m_blood, &blood::BloodClient::brightnessChanged, this, [this](const blood::BrightnessStatus& br) {
        m_lastStatus.brightness = br;
        m_ctrlPopup->updateStatus(m_lastStatus);
    });
    connect(&m_blood, &blood::BloodClient::networkChanged, this, [this](const blood::NetworkStatus& n) {
        m_lastStatus.network = n;
        m_topBar->updateStatus(m_lastStatus);
        m_netPopup->updateStatus(n);
        m_ctrlPopup->updateStatus(m_lastStatus);
    });
    connect(&m_blood, &blood::BloodClient::wifiListLoaded, m_netPopup, &NetworkPopup::updateWifiList);
    connect(&m_blood, &blood::BloodClient::wifiActionFinished, this, [this](bool ok, const QString& msg) {
        m_netPopup->setActionFeedback(ok, msg);
        if (ok) {
            m_blood.scanWifi();
        }
    });
    connect(&m_blood, &blood::BloodClient::appsLoaded, m_launcher, &SpotlightLauncher::setApps);

    // Popup controls -> Blood coustom-status actions
    connect(m_volPopup, &VolumePopup::volumeRequested, &m_blood, &blood::BloodClient::setVolume);
    connect(m_volPopup, &VolumePopup::muteRequested, &m_blood, &blood::BloodClient::toggleMute);
    connect(m_netPopup, &NetworkPopup::wifiToggleRequested, &m_blood, &blood::BloodClient::setWifiEnabled);
    connect(m_netPopup, &NetworkPopup::wifiScanRequested, &m_blood, &blood::BloodClient::scanWifi);
    connect(m_netPopup, &NetworkPopup::wifiConnectRequested, &m_blood, &blood::BloodClient::connectWifi);
    connect(m_netPopup, &NetworkPopup::disconnectRequested, &m_blood, &blood::BloodClient::disconnectConnection);

    connect(m_ctrlPopup, &ControlCenterPopup::volumeRequested, &m_blood, &blood::BloodClient::setVolume);
    connect(m_ctrlPopup, &ControlCenterPopup::muteRequested, &m_blood, &blood::BloodClient::toggleMute);
    connect(m_ctrlPopup, &ControlCenterPopup::brightnessRequested, &m_blood, &blood::BloodClient::setBrightness);
    connect(m_ctrlPopup, &ControlCenterPopup::wifiToggleRequested, &m_blood, &blood::BloodClient::setWifiEnabled);
    connect(m_ctrlPopup, &ControlCenterPopup::powerProfileRequested, this, &ShellSession::setPowerProfile);
    connect(m_ctrlPopup, &ControlCenterPopup::screenshotRequested, this, &ShellSession::takeScreenshot);
    connect(m_ctrlPopup, &ControlCenterPopup::lockRequested, this, &ShellSession::lockSession);

    // Export compositor state so child native Qt6 apps enable translucent glass panes cleanly.
    if (m_ewmh.isComposited()) qputenv("COUSTOM_COMPOSITED", "1");
    else qunsetenv("COUSTOM_COMPOSITED");

    // Show surfaces in strict stacking order
    m_desktop->show();
    m_topBar->show();
    m_dock->show();
    m_desktop->lower();

    // Start integrated D-Bus notification daemon (org.freedesktop.Notifications)
    m_notifications = new NotificationDaemon(&m_ewmh, m_pal, this);
    m_notifications->start();
    if (m_notifications->manager()) {
        connect(m_notifications->manager(), &NotificationManager::notificationArrived,
                m_topBar, &TopBar::flashNotification);
    }

    // Watch private local coustom-music status file (zero network/polling)
    QString rtBase = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (rtBase.isEmpty()) rtBase = QDir::tempPath();
    m_mediaDir = QStringLiteral("%1/coustom-music-%2").arg(rtBase).arg(static_cast<qulonglong>(::getuid()));
    QDir().mkpath(m_mediaDir);
    m_mediaFile = m_mediaDir + "/now-playing.json";
    m_mediaWatcher.addPath(m_mediaDir);
    if (QFileInfo::exists(m_mediaFile)) m_mediaWatcher.addPath(m_mediaFile);
    connect(&m_mediaWatcher, &QFileSystemWatcher::directoryChanged, this, &ShellSession::refreshNowPlaying);
    connect(&m_mediaWatcher, &QFileSystemWatcher::fileChanged, this, &ShellSession::refreshNowPlaying);
    refreshNowPlaying();

    // Watch Infinity Hub config (~/.config/coustom-os/hub.json) for live updates.
    m_hubFile = hub::configPath();
    const QString hubDir = QFileInfo(m_hubFile).absolutePath();
    QDir().mkpath(hubDir);
    m_hubWatcher.addPath(hubDir);
    if (QFileInfo::exists(m_hubFile)) m_hubWatcher.addPath(m_hubFile);
    connect(&m_hubWatcher, &QFileSystemWatcher::directoryChanged, this, &ShellSession::reloadHubConfig);
    connect(&m_hubWatcher, &QFileSystemWatcher::fileChanged, this, &ShellSession::reloadHubConfig);
    reloadHubConfig();
    refreshPowerProfile();

    // Register global X11 hotkeys and hydrate windows/workspaces
    m_ewmh.registerDefaultHotkeys();
    m_desktopCount = m_ewmh.desktopCount();
    m_currentDesktop = m_ewmh.currentDesktop();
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
    m_cachedWindows = m_ewmh.windows(w1, w2);

    // Maintain MRU order in O(n) while dropping closed windows.
    QSet<quint64> alive;
    alive.reserve(m_cachedWindows.size());
    quint64 activeId = 0;
    QSet<int> occupied;
    for (const auto& info : m_cachedWindows) {
        alive.insert(info.id);
        if (info.active) activeId = info.id;
        if (info.desktop >= 0) occupied.insert(info.desktop);
    }

    QVector<quint64> nextMru;
    nextMru.reserve(m_cachedWindows.size());
    if (activeId) nextMru.push_back(activeId);
    for (quint64 id : m_mruOrder) {
        if (id != activeId && alive.contains(id)) nextMru.push_back(id);
    }
    QSet<quint64> placed(nextMru.begin(), nextMru.end());
    for (const auto& info : m_cachedWindows) {
        if (!placed.contains(info.id)) nextMru.push_back(info.id);
    }
    m_mruOrder = std::move(nextMru);
    m_occupiedWorkspaces = std::move(occupied);

    if (m_dock) m_dock->setWindows(m_cachedWindows);
    if (m_topBar) {
        m_topBar->setActiveTitle(m_ewmh.activeTitle(w1, w2));
        m_topBar->updateWorkspaces(m_desktopCount, m_currentDesktop, m_occupiedWorkspaces);
    }
}

void ShellSession::syncWorkspaces(int count, int current) {
    m_desktopCount = count;
    m_currentDesktop = current;
    // Preserve invariant on every transition d_k -> d_{k+1}:
    // desk(w) = 0xFFFFFFFF and z(desktop) < z(windows) < z(topbar), z(dock).
    auto ensurePinned = [this](QWidget* w, bool raiseIt) {
        if (!w) return;
        const quint64 wid = static_cast<quint64>(w->winId());
        if (!wid) return;
        if (!m_ewmh.isOnAllDesktops(wid)) m_ewmh.setAllDesktops(wid, true);
        if (raiseIt) {
            w->raise();
            m_ewmh.raiseWindow(wid);
        } else {
            w->lower();
            m_ewmh.lowerWindow(wid);
        }
    };
    ensurePinned(m_desktop, false);
    ensurePinned(m_topBar, true);
    ensurePinned(m_dock, true);
    if (m_launcher && m_launcher->isVisible()) m_launcher->raise();
    if (m_switcher && m_switcher->isVisible()) m_switcher->raise();

    if (m_topBar) {
        m_topBar->updateWorkspaces(m_desktopCount, m_currentDesktop, m_occupiedWorkspaces);
    }
}

QVector<ewmh::WindowInfo> ShellSession::orderedMruWindows() const {
    QHash<quint64, ewmh::WindowInfo> byId;
    byId.reserve(m_cachedWindows.size());
    for (const auto& info : m_cachedWindows) {
        byId.insert(info.id, info);
    }
    QVector<ewmh::WindowInfo> out;
    out.reserve(m_mruOrder.size());
    for (quint64 id : m_mruOrder) {
        const auto it = byId.constFind(id);
        if (it != byId.constEnd()) out.push_back(it.value());
    }
    return out;
}

void ShellSession::handleHotkey(const QString& action) {
    if (action == "launcher") {
        if (!m_launcher->isVisible()) {
            closePopups();
            m_blood.refreshApps();
        }
        m_launcher->toggleCentered();
    } else if (action == "switch-next" || action == "switch-prev") {
        if (!m_switcher->isVisible()) {
            closePopups();
        }
        m_switcher->step(orderedMruWindows(), action == "switch-next" ? 1 : -1);
    } else if (action == "lock") {
        lockSession();
    } else if (action == "ws-prev") {
        m_ewmh.switchDesktop(m_ewmh.currentDesktop() - 1);
    } else if (action == "ws-next") {
        m_ewmh.switchDesktop(m_ewmh.currentDesktop() + 1);
    } else if (action == "screenshot") {
        takeScreenshot();
    }
}

void ShellSession::takeScreenshot(int delayMs) {
    if (delayMs > 0) {
        QTimer::singleShot(delayMs, this, &ShellSession::captureScreenNow);
    } else {
        captureScreenNow();
    }
}

void ShellSession::captureScreenNow() {
    QScreen* scr = QApplication::screenAt(QCursor::pos());
    if (!scr) scr = QApplication::primaryScreen();
    if (!scr) return;

    const QPixmap shot = scr->grabWindow(0);
    if (shot.isNull()) {
        if (m_notifications && m_notifications->manager()) {
            m_notifications->manager()->notify(
                "Coustom OS", 0, "dialog-error", "Screenshot failed",
                "Could not capture the screen.", {}, 4000);
        }
        return;
    }

    QString baseDir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (baseDir.isEmpty()) baseDir = QDir::homePath() + "/Pictures";
    const QString dirPath = baseDir + "/Screenshots";
    QDir().mkpath(dirPath);

    const QString fileName = QStringLiteral("screenshot-%1.png")
                                 .arg(QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss"));
    const QString fullPath = dirPath + "/" + fileName;
    const bool saved = shot.save(fullPath, "PNG");
    if (m_notifications && m_notifications->manager()) {
        m_notifications->manager()->notify(
            "Coustom OS", 0, saved ? "camera-photo" : "dialog-error",
            saved ? "Screenshot saved" : "Screenshot failed",
            saved ? fileName : QStringLiteral("Could not write %1").arg(fullPath),
            {}, 4000);
    }
}

void ShellSession::closePopups() {
    if (m_launcher) m_launcher->hide();
    if (m_switcher) m_switcher->cancel();
    if (m_calPopup) m_calPopup->hide();
    if (m_volPopup) m_volPopup->hide();
    if (m_netPopup) m_netPopup->hide();
    if (m_ctrlPopup) m_ctrlPopup->hide();
    if (m_clipPopup) m_clipPopup->hide();
}

void ShellSession::refreshNowPlaying() {
    if (QFileInfo::exists(m_mediaFile) && !m_mediaWatcher.files().contains(m_mediaFile)) {
        m_mediaWatcher.addPath(m_mediaFile);
    }
    QFile f(m_mediaFile);
    if (!f.open(QIODevice::ReadOnly)) {
        m_topBar->setMediaState(false, {});
        return;
    }
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    const bool playing = o["playing"].toBool(false);
    const qint64 pid = static_cast<qint64>(o["pid"].toDouble(0));
    if (!playing || (pid > 0 && ::kill(static_cast<pid_t>(pid), 0) != 0)) {
        m_topBar->setMediaState(false, {});
        return;
    }
    const QString title = o["title"].toString().trimmed();
    const QString artist = o["artist"].toString().trimmed();
    const QString label = artist.isEmpty() ? title : QStringLiteral("%1 · %2").arg(title, artist);
    m_topBar->setMediaState(!label.isEmpty(), label);
}

void ShellSession::reloadHubConfig() {
    if (QFileInfo::exists(m_hubFile) && !m_hubWatcher.files().contains(m_hubFile)) {
        m_hubWatcher.addPath(m_hubFile);
    }
    if (m_topBar) m_topBar->applyHubConfig(hub::load());
}

void ShellSession::refreshPowerProfile() {
    if (!m_ctrlPopup) return;
    const QString ppctl = QStandardPaths::findExecutable("powerprofilesctl");
    if (!ppctl.isEmpty()) {
        QProcess p;
        p.start(ppctl, {"get"});
        if (p.waitForFinished(1200) && p.exitCode() == 0) {
            m_ctrlPopup->setPowerProfileState(QString::fromUtf8(p.readAllStandardOutput()).trimmed(), true);
            return;
        }
    }
    QFile gov("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor");
    if (gov.open(QIODevice::ReadOnly)) {
        const QString cur = QString::fromUtf8(gov.readAll()).trimmed();
        const QString mapped = (cur == "powersave") ? "power-saver"
                             : (cur == "performance" ? "performance" : "balanced");
        m_ctrlPopup->setPowerProfileState(mapped, true);
        return;
    }
    m_ctrlPopup->setPowerProfileState({}, false);
}

void ShellSession::setPowerProfile(const QString& profile) {
    const QString ppctl = QStandardPaths::findExecutable("powerprofilesctl");
    if (!ppctl.isEmpty()) {
        QProcess::startDetached(ppctl, {"set", profile});
        QTimer::singleShot(300, this, &ShellSession::refreshPowerProfile);
        return;
    }
    const QByteArray gov = (profile == "power-saver") ? QByteArray("powersave\n")
                         : (profile == "performance" ? QByteArray("performance\n") : QByteArray("schedutil\n"));
    QDir cpuDir("/sys/devices/system/cpu");
    for (const QString& cpu : cpuDir.entryList({"cpu[0-9]*"}, QDir::Dirs)) {
        QFile f(cpuDir.filePath(cpu + "/cpufreq/scaling_governor"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(gov);
            f.close();
        }
    }
    refreshPowerProfile();
}

void ShellSession::startFocusTimer(int seconds) {
    if (seconds <= 0) {
        m_focusRemaining = 0;
        m_focusTimer.stop();
        m_topBar->setTimerRemaining(0);
        m_calPopup->setTimerActive(false);
        return;
    }
    m_focusRemaining = seconds;
    m_topBar->setTimerRemaining(m_focusRemaining);
    m_calPopup->setTimerActive(true);
    m_focusTimer.start();
}

void ShellSession::recordClipboard() {
    if (m_ignoreClipChange) return;
    auto* cb = QApplication::clipboard();
    if (!cb) return;
    const QString text = cb->text();
    if (text.trimmed().isEmpty() || text.size() > 4096) return;
    m_clipHistory.removeAll(text);
    m_clipHistory.prepend(text);
    while (m_clipHistory.size() > 20) m_clipHistory.removeLast();
    if (m_topBar) m_topBar->setClipboardCount(static_cast<int>(m_clipHistory.size()));
    if (m_clipPopup && m_clipPopup->isVisible()) m_clipPopup->setItems(m_clipHistory);
}

void ShellSession::clearClipboardHistory() {
    m_clipHistory.clear();
    if (m_topBar) m_topBar->setClipboardCount(0);
    if (m_clipPopup) m_clipPopup->setItems(m_clipHistory);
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
    clearClipboardHistory();
    closePopups();
    if (QFileInfo::exists("/usr/local/bin/coustom-lock")) {
        QProcess::startDetached("/usr/local/bin/coustom-lock", {});
    } else {
        QProcess::startDetached("python3", {"/opt/coustom-os/de/lockscreen.py"});
    }
}

}  // namespace coustom::ui
