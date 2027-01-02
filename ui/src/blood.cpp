#include "blood.hpp"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QMutexLocker>
#include <QProcess>
#include <QStandardPaths>
#include <algorithm>
#include <functional>

namespace coustom::blood {

namespace {

VolumeStatus parseVolume(const QJsonObject& obj) {
    VolumeStatus v;
    v.available = obj.value("available").toBool(false);
    v.percent = qBound(0, obj.value("percent").toInt(0), 100);
    v.muted = obj.value("muted").toBool(false);
    v.control = obj.value("control").toString("Master");
    v.detail = obj.value("detail").toString();
    return v;
}

NetworkStatus parseNetwork(const QJsonObject& obj) {
    NetworkStatus n;
    n.available = obj.value("available").toBool(false);
    n.connected = obj.value("connected").toBool(false);
    n.connType = obj.value("conn_type").toString();
    n.device = obj.value("device").toString();
    n.connection = obj.value("connection").toString();
    n.wifiAvailable = obj.value("wifi_available").toBool(false);
    n.wifiEnabled = obj.value("wifi_enabled").toBool(false);
    n.detail = obj.value("detail").toString();
    return n;
}

BatteryStatus parseBattery(const QJsonObject& obj) {
    BatteryStatus b;
    b.present = obj.value("present").toBool(false);
    b.percent = qBound(0, obj.value("percent").toInt(0), 100);
    b.charging = obj.value("charging").toBool(false);
    b.status = obj.value("status").toString();
    return b;
}

BrightnessStatus parseBrightness(const QJsonObject& obj) {
    BrightnessStatus br;
    br.available = obj.value("available").toBool(false);
    br.percent = qBound(0, obj.value("percent").toInt(0), 100);
    br.device = obj.value("device").toString();
    br.detail = obj.value("detail").toString();
    return br;
}

QStringList splitNmcliTerse(const QString& line) {
    QStringList fields;
    QString buf;
    bool escaped = false;
    for (QChar ch : line) {
        if (escaped) {
            buf.append(ch);
            escaped = false;
        } else if (ch == '\\') {
            escaped = true;
        } else if (ch == ':') {
            fields.push_back(buf);
            buf.clear();
        } else {
            buf.append(ch);
        }
    }
    if (escaped) buf.append('\\');
    fields.push_back(buf);
    return fields;
}

QVector<WifiNetwork> parseWifiListJson(const QByteArray& out) {
    QVector<WifiNetwork> list;
    const QJsonDocument doc = QJsonDocument::fromJson(out);
    if (!doc.isArray()) return list;
    const QJsonArray arr = doc.array();
    list.reserve(arr.size());
    for (const QJsonValue& val : arr) {
        const QJsonObject o = val.toObject();
        WifiNetwork n;
        n.ssid = o.value("ssid").toString();
        n.signal = qBound(0, o.value("signal").toInt(0), 100);
        n.security = o.value("security").toString();
        n.inUse = o.value("in_use").toBool(false);
        if (!n.ssid.isEmpty()) list.push_back(std::move(n));
    }
    return list;
}

BrightnessStatus readBacklightSysfs() {
    BrightnessStatus br;
    QDir dir("/sys/class/backlight");
    const QStringList devs = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString& dev : devs) {
        QFile maxF(dir.filePath(dev + "/max_brightness"));
        QFile curF(dir.filePath(dev + "/brightness"));
        if (!maxF.open(QIODevice::ReadOnly) || !curF.open(QIODevice::ReadOnly)) continue;
        bool okMax = false, okCur = false;
        const int maxVal = QString::fromUtf8(maxF.readAll()).trimmed().toInt(&okMax);
        const int curVal = QString::fromUtf8(curF.readAll()).trimmed().toInt(&okCur);
        if (!okMax || !okCur || maxVal <= 0) continue;
        br.available = true;
        br.device = dev;
        br.percent = qBound(0, qRound(100.0 * curVal / maxVal), 100);
        return br;
    }
    br.detail = QStringLiteral("No backlight device");
    return br;
}

}  // namespace

BloodClient::BloodClient(QObject* parent) : QObject(parent) {}

QString BloodClient::findBinary(const QString& name) {
    static QMutex mu;
    static QHash<QString, QString> cache;
    QMutexLocker lock(&mu);
    const auto it = cache.constFind(name);
    if (it != cache.constEnd()) return it.value();
    const QString path = QStandardPaths::findExecutable(name);
    cache.insert(name, path);
    return path;
}

QString BloodClient::configPath() const {
    const QString cfgHome = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    return QDir(cfgHome).filePath("coustom-os/settings.json");
}

void BloodClient::runJson(const QString& binary, const QStringList& args,
                          std::function<void(const QByteArray&)> onOk) {
    const QString exe = findBinary(binary);
    if (exe.isEmpty()) return;

    auto* proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [proc, onOk](int code, QProcess::ExitStatus status) {
                const QByteArray out = proc->readAllStandardOutput();
                proc->deleteLater();
                if (status == QProcess::NormalExit && code == 0 && !out.isEmpty()) {
                    onOk(out);
                }
            });
    connect(proc, &QProcess::errorOccurred, proc, &QProcess::deleteLater);
    proc->start(exe, args);
}

void BloodClient::refreshStatus() {
    if (m_statusBusy) return;
    const QString exe = findBinary("coustom-status");
    if (exe.isEmpty()) return;

    m_statusBusy = true;
    auto* proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, proc](int code, QProcess::ExitStatus status) {
                m_statusBusy = false;
                const QByteArray out = proc->readAllStandardOutput();
                proc->deleteLater();
                if (status != QProcess::NormalExit || code != 0) return;
                const QJsonDocument doc = QJsonDocument::fromJson(out);
                if (!doc.isObject()) return;
                const QJsonObject root = doc.object();
                StatusSnapshot snap;
                snap.volume = parseVolume(root.value("volume").toObject());
                snap.network = parseNetwork(root.value("network").toObject());
                snap.battery = parseBattery(root.value("battery").toObject());
                if (root.contains("brightness")) {
                    snap.brightness = parseBrightness(root.value("brightness").toObject());
                } else {
                    snap.brightness = readBacklightSysfs();
                }
                emit statusUpdated(snap);
            });
    connect(proc, &QProcess::errorOccurred, this, [this, proc]() {
        m_statusBusy = false;
        proc->deleteLater();
    });
    proc->start(exe, {"--json"});
}

void BloodClient::refreshApps() {
    if (m_appsBusy) return;
    const QString exe = findBinary("coustom-apps");
    if (exe.isEmpty()) return;

    m_appsBusy = true;
    auto* proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, proc](int code, QProcess::ExitStatus status) {
                m_appsBusy = false;
                const QByteArray out = proc->readAllStandardOutput();
                proc->deleteLater();
                if (status != QProcess::NormalExit || code != 0) return;
                const QJsonDocument doc = QJsonDocument::fromJson(out);
                if (!doc.isArray()) return;
                QVector<AppEntry> entries;
                const QJsonArray arr = doc.array();
                entries.reserve(arr.size());
                for (const QJsonValue& val : arr) {
                    const QJsonObject o = val.toObject();
                    AppEntry e;
                    e.id = o.value("id").toString();
                    e.name = o.value("name").toString();
                    e.launchCmd = o.value("launch_cmd").toString();
                    e.icon = o.value("icon").toString();
                    e.category = o.value("primary_category").toString("Other");
                    e.comment = o.value("comment").toString();
                    if (!e.name.isEmpty() && !e.launchCmd.isEmpty()) {
                        entries.push_back(std::move(e));
                    }
                }
                emit appsLoaded(entries);
            });
    connect(proc, &QProcess::errorOccurred, this, [this, proc]() {
        m_appsBusy = false;
        proc->deleteLater();
    });
    proc->start(exe, {"--json"});
}

void BloodClient::refreshSysInfo() {
    runJson("coustom-info", {"--json"}, [this](const QByteArray& out) {
        const QJsonDocument doc = QJsonDocument::fromJson(out);
        if (!doc.isObject()) return;
        const QJsonObject o = doc.object();
        SysInfo info;
        info.os = o.value("os").toString();
        info.kernel = o.value("kernel").toString();
        info.cpu = o.value("cpu").toString();
        info.cpuThreads = o.value("cpu_threads").toInt();
        info.memTotalMib = o.value("mem_total_mib").toInt();
        info.memUsedMib = o.value("mem_used_mib").toInt();
        info.load1m = o.value("load_1m").toString();
        info.uptimeS = static_cast<quint64>(o.value("uptime_s").toDouble());
        emit sysInfoUpdated(info);
    });
}

void BloodClient::setVolume(int percent, const QString& control) {
    runJson("coustom-status",
            {"volume-set", QString::number(qBound(0, percent, 100)), "--control", control, "--json"},
            [this](const QByteArray& out) {
                const QJsonDocument doc = QJsonDocument::fromJson(out);
                if (doc.isObject()) emit volumeChanged(parseVolume(doc.object()));
            });
}

void BloodClient::toggleMute(const QString& control) {
    runJson("coustom-status",
            {"volume-toggle", "--control", control, "--json"},
            [this](const QByteArray& out) {
                const QJsonDocument doc = QJsonDocument::fromJson(out);
                if (doc.isObject()) emit volumeChanged(parseVolume(doc.object()));
            });
}

void BloodClient::setBrightness(int percent) {
    const int clamped = qBound(1, percent, 100);
    const QString exe = findBinary("coustom-status");
    if (!exe.isEmpty()) {
        runJson("coustom-status",
                {"brightness-set", QString::number(clamped), "--json"},
                [this](const QByteArray& out) {
                    const QJsonDocument doc = QJsonDocument::fromJson(out);
                    if (doc.isObject()) emit brightnessChanged(parseBrightness(doc.object()));
                });
        return;
    }

    BrightnessStatus br = readBacklightSysfs();
    if (!br.available) {
        emit brightnessChanged(br);
        return;
    }
    const QString base = "/sys/class/backlight/" + br.device;
    QFile maxF(base + "/max_brightness");
    QFile curF(base + "/brightness");
    if (maxF.open(QIODevice::ReadOnly)) {
        const int maxVal = QString::fromUtf8(maxF.readAll()).trimmed().toInt();
        const int target = qBound(1, qRound(maxVal * clamped / 100.0), qMax(1, maxVal));
        if (curF.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            curF.write(QByteArray::number(target) + "\n");
            curF.close();
            emit brightnessChanged(readBacklightSysfs());
            return;
        }
    }
    const QString bctl = findBinary("brightnessctl");
    if (!bctl.isEmpty()) {
        auto* proc = new QProcess(this);
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                this, [this, proc](int, QProcess::ExitStatus) {
                    proc->deleteLater();
                    emit brightnessChanged(readBacklightSysfs());
                });
        connect(proc, &QProcess::errorOccurred, proc, &QProcess::deleteLater);
        proc->start(bctl, {"set", QStringLiteral("%1%").arg(clamped)});
        return;
    }
    br.detail = QStringLiteral("No write access to backlight");
    emit brightnessChanged(br);
}

void BloodClient::setWifiEnabled(bool enabled) {
    runJson("coustom-status",
            {"wifi", enabled ? "on" : "off", "--json"},
            [this](const QByteArray& out) {
                const QJsonDocument doc = QJsonDocument::fromJson(out);
                if (doc.isObject()) emit networkChanged(parseNetwork(doc.object()));
            });
}

void BloodClient::scanWifi() {
    if (m_wifiScanBusy) return;
    const QString exe = findBinary("coustom-status");
    if (!exe.isEmpty()) {
        m_wifiScanBusy = true;
        auto* proc = new QProcess(this);
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                this, [this, proc](int code, QProcess::ExitStatus status) {
                    m_wifiScanBusy = false;
                    const QByteArray out = proc->readAllStandardOutput();
                    proc->deleteLater();
                    if (status == QProcess::NormalExit && code == 0) {
                        emit wifiListLoaded(parseWifiListJson(out));
                    } else {
                        emit wifiListLoaded({});
                    }
                });
        connect(proc, &QProcess::errorOccurred, this, [this, proc]() {
            m_wifiScanBusy = false;
            proc->deleteLater();
            emit wifiListLoaded({});
        });
        proc->start(exe, {"wifi-list", "--json"});
        return;
    }

    const QString nm = findBinary("nmcli");
    if (nm.isEmpty()) {
        emit wifiListLoaded({});
        return;
    }
    m_wifiScanBusy = true;
    auto* proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, proc](int code, QProcess::ExitStatus status) {
                m_wifiScanBusy = false;
                const QString out = QString::fromUtf8(proc->readAllStandardOutput());
                proc->deleteLater();
                QHash<QString, WifiNetwork> best;
                if (status == QProcess::NormalExit && code == 0) {
                    for (const QString& raw : out.split('\n', Qt::SkipEmptyParts)) {
                        const QStringList p = splitNmcliTerse(raw.trimmed());
                        if (p.size() < 4) continue;
                        const QString ssid = p[1].trimmed();
                        if (ssid.isEmpty()) continue;
                        WifiNetwork n;
                        n.inUse = p[0].trimmed() == "*";
                        n.ssid = ssid;
                        n.signal = qBound(0, p[2].trimmed().toInt(), 100);
                        const QString sec = p[3].trimmed();
                        n.security = (sec == "--") ? QString() : sec;
                        auto it = best.find(ssid);
                        if (it == best.end() || (n.inUse && !it->inUse) ||
                            (n.inUse == it->inUse && n.signal > it->signal)) {
                            best.insert(ssid, n);
                        }
                    }
                }
                QVector<WifiNetwork> list = best.values().toVector();
                std::sort(list.begin(), list.end(), [](const WifiNetwork& a, const WifiNetwork& b) {
                    if (a.inUse != b.inUse) return a.inUse;
                    if (a.signal != b.signal) return a.signal > b.signal;
                    return a.ssid.compare(b.ssid, Qt::CaseInsensitive) < 0;
                });
                emit wifiListLoaded(list);
            });
    connect(proc, &QProcess::errorOccurred, this, [this, proc]() {
        m_wifiScanBusy = false;
        proc->deleteLater();
        emit wifiListLoaded({});
    });
    proc->start(nm, {"-t", "-f", "IN-USE,SSID,SIGNAL,SECURITY", "device", "wifi", "list"});
}

void BloodClient::connectWifi(const QString& ssid, const QString& password) {
    const QString exe = findBinary("coustom-status");
    const QString prog = !exe.isEmpty() ? exe : findBinary("nmcli");
    if (prog.isEmpty()) {
        emit wifiActionFinished(false, QStringLiteral("nmcli not installed"));
        return;
    }
    QStringList args;
    if (!exe.isEmpty()) {
        args << "wifi-connect" << ssid;
        if (!password.isEmpty()) args << "--password" << password;
        args << "--json";
    } else {
        args << "device" << "wifi" << "connect" << ssid;
        if (!password.isEmpty()) args << "password" << password;
    }

    auto* proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, proc, ssid, usedBlood = !exe.isEmpty()](int code, QProcess::ExitStatus status) {
                const QByteArray out = proc->readAllStandardOutput();
                const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
                proc->deleteLater();
                const bool ok = (status == QProcess::NormalExit && code == 0);
                if (ok && usedBlood) {
                    const QJsonDocument doc = QJsonDocument::fromJson(out);
                    if (doc.isObject()) emit networkChanged(parseNetwork(doc.object()));
                } else if (ok) {
                    refreshStatus();
                }
                emit wifiActionFinished(ok, ok ? QStringLiteral("Connected to %1").arg(ssid)
                                               : (err.isEmpty() ? QStringLiteral("Connection failed") : err));
            });
    connect(proc, &QProcess::errorOccurred, this, [this, proc]() {
        proc->deleteLater();
        emit wifiActionFinished(false, QStringLiteral("Failed to start network helper"));
    });
    proc->start(prog, args);
}

void BloodClient::disconnectConnection(const QString& name) {
    const QString exe = findBinary("coustom-status");
    const QString prog = !exe.isEmpty() ? exe : findBinary("nmcli");
    if (prog.isEmpty()) {
        emit wifiActionFinished(false, QStringLiteral("nmcli not installed"));
        return;
    }
    QStringList args;
    if (!exe.isEmpty()) args << "disconnect" << name;
    else args << "connection" << "down" << name;

    auto* proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, proc, name](int code, QProcess::ExitStatus status) {
                const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
                proc->deleteLater();
                const bool ok = (status == QProcess::NormalExit && code == 0);
                if (ok) refreshStatus();
                emit wifiActionFinished(ok, ok ? QStringLiteral("Disconnected %1").arg(name)
                                               : (err.isEmpty() ? QStringLiteral("Disconnect failed") : err));
            });
    connect(proc, &QProcess::errorOccurred, this, [this, proc]() {
        proc->deleteLater();
        emit wifiActionFinished(false, QStringLiteral("Failed to disconnect"));
    });
    proc->start(prog, args);
}

ConfigData BloodClient::loadConfig() const {
    ConfigData cfg;
    const QString exe = findBinary("coustom-config");
    if (exe.isEmpty()) return cfg;

    QProcess proc;
    proc.start(exe, {"--path", configPath(), "--json"});
    if (!proc.waitForFinished(1500) || proc.exitCode() != 0) return cfg;

    const QJsonDocument doc = QJsonDocument::fromJson(proc.readAllStandardOutput());
    if (!doc.isObject()) return cfg;
    const QJsonObject o = doc.object();
    cfg.wallpaper = o.value("wallpaper").toString();
    cfg.wallpaperMode = o.value("wallpaper_mode").toString("fill");
    const QString bg = o.value("desktop_bg").toString();
    if (!bg.isEmpty() && bg != "#181825") cfg.desktopBg = bg;
    const QString ac = o.value("taskbar_accent").toString();
    if (!ac.isEmpty() && ac != "#89b4fa") cfg.accent = ac;
    cfg.fontFamily = o.value("font_family").toString("Sans");
    cfg.fontSize = qBound(9, o.value("font_size").toInt(10), 18);
    return cfg;
}

void BloodClient::setConfigValue(const QString& key, const QString& value) {
    const QString exe = findBinary("coustom-config");
    if (exe.isEmpty()) return;
    QProcess::startDetached(exe, {"--path", configPath(), "set", key, value});
}

}  // namespace coustom::blood
