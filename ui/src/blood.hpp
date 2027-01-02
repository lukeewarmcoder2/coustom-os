#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <functional>

namespace coustom::blood {

struct AppEntry {
    QString id;
    QString name;
    QString launchCmd;
    QString icon;
    QString category;
    QString comment;
};

struct VolumeStatus {
    bool available = false;
    int percent = 0;
    bool muted = false;
    QString control = "Master";
    QString detail;
};

struct NetworkStatus {
    bool available = false;
    bool connected = false;
    QString connType;
    QString device;
    QString connection;
    bool wifiAvailable = false;
    bool wifiEnabled = false;
    QString detail;
};

struct BatteryStatus {
    bool present = false;
    int percent = 0;
    bool charging = false;
    QString status;
};

struct BrightnessStatus {
    bool available = false;
    int percent = 0;
    QString device;
    QString detail;
};

struct WifiNetwork {
    QString ssid;
    int signal = 0;
    QString security;
    bool inUse = false;
};

struct StatusSnapshot {
    VolumeStatus volume;
    NetworkStatus network;
    BatteryStatus battery;
    BrightnessStatus brightness;
};

struct SysInfo {
    QString os;
    QString kernel;
    QString cpu;
    int cpuThreads = 0;
    int memTotalMib = 0;
    int memUsedMib = 0;
    QString load1m;
    quint64 uptimeS = 0;
};

struct ConfigData {
    QString wallpaper;
    QString wallpaperMode = "fill";
    QString desktopBg = "#0c0e18";
    QString accent = "#7dcfff";
    int fontSize = 10;
    QString fontFamily = "Sans";
};

class BloodClient : public QObject {
    Q_OBJECT
public:
    explicit BloodClient(QObject* parent = nullptr);

    void refreshStatus();
    void refreshApps();
    void refreshSysInfo();
    void setVolume(int percent, const QString& control = "Master");
    void toggleMute(const QString& control = "Master");
    void setBrightness(int percent);
    void setWifiEnabled(bool enabled);
    void scanWifi();
    void connectWifi(const QString& ssid, const QString& password = {});
    void disconnectConnection(const QString& name);

    ConfigData loadConfig() const;
    void setConfigValue(const QString& key, const QString& value);
    QString configPath() const;

signals:
    void statusUpdated(const coustom::blood::StatusSnapshot& snapshot);
    void appsLoaded(const QVector<coustom::blood::AppEntry>& apps);
    void sysInfoUpdated(const coustom::blood::SysInfo& info);
    void volumeChanged(const coustom::blood::VolumeStatus& volume);
    void brightnessChanged(const coustom::blood::BrightnessStatus& brightness);
    void networkChanged(const coustom::blood::NetworkStatus& network);
    void wifiListLoaded(const QVector<coustom::blood::WifiNetwork>& networks);
    void wifiActionFinished(bool ok, const QString& message);

private:
    static QString findBinary(const QString& name);
    void runJson(const QString& binary, const QStringList& args,
                 std::function<void(const QByteArray&)> onOk);

    bool m_statusBusy = false;
    bool m_appsBusy = false;
    bool m_wifiScanBusy = false;
};

}  // namespace coustom::blood
