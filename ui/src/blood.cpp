#include "blood.hpp"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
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

}  // namespace

BloodClient::BloodClient(QObject* parent) : QObject(parent) {}

QString BloodClient::findBinary(const QString& name) {
    return QStandardPaths::findExecutable(name);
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

void BloodClient::setWifiEnabled(bool enabled) {
    runJson("coustom-status",
            {"wifi", enabled ? "on" : "off", "--json"},
            [this](const QByteArray& out) {
                const QJsonDocument doc = QJsonDocument::fromJson(out);
                if (doc.isObject()) emit networkChanged(parseNetwork(doc.object()));
            });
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
