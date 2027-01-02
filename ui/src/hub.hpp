#pragma once

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QString>
#include <array>
#include <cmath>
#include <numbers>

namespace coustom::hub {

struct HubConfig {
    bool showStats = true;
    bool showClipboard = true;
    bool showPrivacyChips = true;
    bool clockSeconds = false;
    bool amoledMode = false;
    QString lockClockStyle = QStringLiteral("minimal");  // minimal | stacked | side
};

inline QString configPath() {
    QString cfgHome = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    if (cfgHome.isEmpty()) cfgHome = QDir::homePath() + "/.config";
    return QDir(cfgHome).filePath("coustom-os/hub.json");
}

inline QString sanitizeLockStyle(const QString& s) {
    const QString low = s.trimmed().toLower();
    if (low == "stacked" || low == "side") return low;
    return QStringLiteral("minimal");
}

inline HubConfig load() {
    HubConfig cfg;
    QFile f(configPath());
    if (!f.open(QIODevice::ReadOnly)) return cfg;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return cfg;
    const QJsonObject o = doc.object();
    cfg.showStats = o.value("show_stats").toBool(true);
    cfg.showClipboard = o.value("show_clipboard").toBool(true);
    cfg.showPrivacyChips = o.value("show_privacy_chips").toBool(true);
    cfg.clockSeconds = o.value("clock_seconds").toBool(false);
    cfg.amoledMode = o.value("amoled_mode").toBool(false);
    cfg.lockClockStyle = sanitizeLockStyle(o.value("lock_clock_style").toString("minimal"));
    return cfg;
}

inline bool save(const HubConfig& cfg) {
    const QString path = configPath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QJsonObject o;
    o["show_stats"] = cfg.showStats;
    o["show_clipboard"] = cfg.showClipboard;
    o["show_privacy_chips"] = cfg.showPrivacyChips;
    o["clock_seconds"] = cfg.clockSeconds;
    o["amoled_mode"] = cfg.amoledMode;
    o["lock_clock_style"] = sanitizeLockStyle(cfg.lockClockStyle);
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    return f.commit();
}

inline double srgbLin(double c) {
    return (c <= 0.03928) ? (c / 12.92) : std::pow((c + 0.055) / 1.055, 2.4);
}

inline double relLuminance(const QColor& c) {
    return 0.2126 * srgbLin(c.redF())
         + 0.7152 * srgbLin(c.greenF())
         + 0.0722 * srgbLin(c.blueF());
}

inline double contrastRatio(const QColor& a, const QColor& b) {
    const double la = relLuminance(a);
    const double lb = relLuminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

// Material-You inspired offline accent extractor:
// 1. Downsample wallpaper to 64x64.
// 2. Accumulate a 36-bin circular hue histogram weighted by w = S^1.5 * V.
// 3. Compute circular mean hue within +/-1 bin of the peak.
// 4. Lift value until WCAG 2.1 contrast >= 4.5:1 against dark glass (#1a2035).
inline QColor extractDominantAccent(const QImage& source) {
    if (source.isNull()) return {};
    const QImage small = source.scaled(64, 64, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                               .convertToFormat(QImage::Format_ARGB32);

    constexpr int kBins = 36;
    std::array<double, kBins> hist{};
    double totalWeight = 0.0;

    for (int y = 0; y < small.height(); ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(small.constScanLine(y));
        for (int x = 0; x < small.width(); ++x) {
            const QColor px(row[x]);
            const double s = px.hsvSaturationF();
            const double v = px.valueF();
            const double hue = px.hsvHueF();
            if (hue < 0.0 || s < 0.16 || v < 0.12) continue;
            const double w = std::pow(s, 1.5) * v;
            const int bin = qBound(0, static_cast<int>(hue * kBins) % kBins, kBins - 1);
            hist[static_cast<size_t>(bin)] += w;
            totalWeight += w;
        }
    }

    if (totalWeight <= 1e-4) return QColor("#7dcfff");

    int peakBin = 0;
    for (int i = 1; i < kBins; ++i) {
        if (hist[static_cast<size_t>(i)] > hist[static_cast<size_t>(peakBin)]) peakBin = i;
    }

    double sumSin = 0.0;
    double sumCos = 0.0;
    for (int d = -1; d <= 1; ++d) {
        const int b = (peakBin + d + kBins) % kBins;
        const double angle = (b + 0.5) * (2.0 * std::numbers::pi / kBins);
        const double w = hist[static_cast<size_t>(b)];
        sumSin += w * std::sin(angle);
        sumCos += w * std::cos(angle);
    }

    double meanHue = std::atan2(sumSin, sumCos) / (2.0 * std::numbers::pi);
    if (meanHue < 0.0) meanHue += 1.0;

    // Keep vibrant cyan/violet/emerald harmony and guarantee WCAG AA >= 4.5:1 on L3.
    const QColor refBg("#1a2035");
    double sat = 0.48;
    double val = 0.88;
    QColor out = QColor::fromHsvF(meanHue, sat, val);
    while (contrastRatio(out, refBg) < 4.5 && val < 1.0) {
        val = std::min(1.0, val + 0.04);
        sat = std::max(0.25, sat - 0.04);
        out = QColor::fromHsvF(meanHue, sat, val);
    }
    return out;
}

inline QColor extractDominantAccent(const QString& wallpaperPath) {
    if (wallpaperPath.isEmpty() || !QFileInfo::exists(wallpaperPath)) return {};
    const QImage img(wallpaperPath);
    return extractDominantAccent(img);
}

}  // namespace coustom::hub
