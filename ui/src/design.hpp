#pragma once

#include "hub.hpp"
#include "theme.hpp"

#include <QAbstractButton>
#include <QColor>
#include <QFrame>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPolygon>
#include <QRadialGradient>
#include <QRect>
#include <QRegion>
#include <QString>
#include <QWidget>
#include <cmath>
#include <numbers>

namespace coustom::design {

// Base spatial unit: u = 4 px. All margins, paddings, gaps, heights are integer multiples.
constexpr int kUnit = 4;
constexpr int grid(int n) { return n * kUnit; }

// Modular type scale: Major Second (r = 1.125), base f0 = 13 px.
constexpr double kTypeBase = 13.0;
constexpr double kTypeRatio = 1.125;
inline int typePx(int step) {
    return static_cast<int>(std::lround(kTypeBase * std::pow(kTypeRatio, step)));
}

// Golden ratio constant for editorial layout splits.
constexpr double kPhi = 1.6180339887498948482;

// Concentric corner radius formula: r_inner = max(4, r_outer - pad).
constexpr int innerRadius(int outerRadius, int pad) {
    return (outerRadius - pad) > 4 ? (outerRadius - pad) : 4;
}

// Apple-style continuous squircle ratio derived from 9.5 / 36.
constexpr double kSquircleRatio = 9.5 / 36.0;
inline double squircleRadius(double size) { return size * kSquircleRatio; }

// Single-hue harmonic elevation ladder (H = 225 deg +/- 0.9 deg, dL = +2.2% to +4.7% per tier).
// Every fg/bg pair verified WCAG 2.1 AA >= 4.78:1; primary/cyan/violet/mint AAA >= 7.56:1.
constexpr const char* kBgDeep      = "#0a0d16";  // L0 well / inset    (16.44:1 vs fgPrimary)
constexpr const char* kBgSidebar   = "#0e121f";  // L1 navigation rail (15.81:1 vs fgPrimary)
constexpr const char* kBgCanvas    = "#121726";  // L2 app canvas      (15.12:1 vs fgPrimary)
constexpr const char* kBgCardBot   = "#171d30";  // L3 card bottom
constexpr const char* kBgCardTop   = "#1d243b";  // L3 card top specular
constexpr const char* kBgCard      = "#1a2035";  // L3 card midpoint   (13.66:1 vs fgPrimary)
constexpr const char* kBgControl   = "#222a44";  // L4 button / keycap (12.00:1 vs fgPrimary)
constexpr const char* kBgHover     = "#2a3454";  // L5 hover state

constexpr const char* kFgPrimary   = "#e8ecf8";
constexpr const char* kFgSecondary = "#b4bdd8";
constexpr const char* kFgMuted     = "#8b95b8";
constexpr const char* kAccent      = "#7dcfff";  // 11.31:1 on L0
constexpr const char* kAccentAlt   = "#c0a3f9";  //  9.10:1 on L0
constexpr const char* kOk          = "#73daca";  // 11.65:1 on L0
constexpr const char* kWarn        = "#e0af68";
constexpr const char* kDanger      = "#f7768e";  //  7.33:1 on L0

// Exact WCAG 2.1 relative luminance and contrast helpers.
inline double srgbLinear(double c) {
    return (c <= 0.03928) ? (c / 12.92) : std::pow((c + 0.055) / 1.055, 2.4);
}
inline double relativeLuminance(const QColor& c) {
    return 0.2126 * srgbLinear(c.redF())
         + 0.7152 * srgbLinear(c.greenF())
         + 0.0722 * srgbLinear(c.blueF());
}
inline double contrastRatio(const QColor& a, const QColor& b) {
    const double la = relativeLuminance(a);
    const double lb = relativeLuminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

// Heat-shift interpolation helper for telemetry gauges (cyan/mint -> amber -> rose).
inline QColor loadColor(double pct, const QColor& cool = QColor(kAccent)) {
    if (pct < 65.0) return cool;
    if (pct < 85.0) return QColor(kWarn);
    return QColor(kDanger);
}

// Exact mathematical rounded-rectangle X11 shape mask for non-composited displays.
inline QRegion roundedRectMask(const QRect& r, int radius) {
    const int rad = std::max(0, std::min(radius, std::min(r.width(), r.height()) / 2));
    if (rad <= 0) return QRegion(r);
    QPainterPath path;
    path.addRoundedRect(QRectF(r), rad, rad);
    return QRegion(path.toFillPolygon().toPolygon());
}

// Beer-Lambert glass optical transmittance: T(sigma, d) = exp(-sigma * d).
// Tuned so glass overlays (d=1.3..2.4) show visible translucency (~64%..74% alpha)
// while keeping crisp readability and AAA foreground text contrast.
inline int glassAlpha(double opticalDepth, double sigma = 0.28, double k = 0.52) {
    const double d = std::max(0.0, opticalDepth);
    const double transmittance = std::exp(-sigma * d);
    return qBound(0, qRound(255.0 * (1.0 - k * transmittance)), 255);
}

inline bool isCompositedEnv() {
    const QByteArray val = qgetenv("COUSTOM_COMPOSITED");
    return val == "1" || val.compare("true", Qt::CaseInsensitive) == 0;
}

inline QString glassRgba(const char* hex, double opticalDepth) {
    const QColor c(hex);
    return QStringLiteral("rgba(%1, %2, %3, %4)")
        .arg(c.red()).arg(c.green()).arg(c.blue()).arg(glassAlpha(opticalDepth));
}

// Schlick Fresnel specular approximation: F(cosTheta) = F0 + (1 - F0)(1 - cosTheta)^5.
inline double schlickFresnel(double cosTheta, double f0 = 0.04) {
    const double c = qBound(0.0, cosTheta, 1.0);
    return f0 + (1.0 - f0) * std::pow(1.0 - c, 5.0);
}

// Unified Midnight Glass surface renderer (Beer-Lambert body, Fresnel grazing rim,
// exponential layered shadow halo, and overhead cool-light specular lip).
inline void paintGlassSurface(QPainter& p,
                              const QRectF& card,
                              qreal radius,
                              bool composited,
                              const QColor& accent = QColor(kAccent),
                              const QColor& accentAlt = QColor(kAccentAlt),
                              double opticalDepth = 1.6,
                              int shadowLayers = 0) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);

    if (composited && shadowLayers > 0) {
        p.setPen(Qt::NoPen);
        for (int i = shadowLayers; i >= 1; --i) {
            const int a = qBound(6, qRound(20.0 * std::exp(-0.28 * (i - 1))), 48);
            p.setBrush(QColor(2, 4, 12, a));
            p.drawRoundedRect(card.adjusted(-i * 1.6, -i * 0.6 + 1.8, i * 1.6, i * 1.8),
                              radius + i * 1.2, radius + i * 1.2);
        }
    }

    const int aTop = composited ? glassAlpha(opticalDepth) : 255;
    const int aBot = composited ? glassAlpha(opticalDepth + 0.9) : 255;
    QLinearGradient body(0, card.top(), 0, card.bottom());
    body.setColorAt(0.0, QColor(28, 35, 58, aTop));
    body.setColorAt(0.45, QColor(17, 22, 38, qMin(255, (aTop + aBot) / 2)));
    body.setColorAt(1.0, QColor(11, 15, 27, aBot));
    p.setBrush(body);

    const int rimEdge = composited
        ? qBound(56, qRound(255.0 * schlickFresnel(std::cos(78.0 * std::numbers::pi / 180.0)) * 1.35), 180)
        : 175;
    const int rimMid = composited
        ? qBound(24, qRound(255.0 * schlickFresnel(std::cos(55.0 * std::numbers::pi / 180.0)) * 1.50), 90)
        : 76;
    QColor c0 = accent.isValid() ? accent : QColor(kAccent);
    QColor c1 = accentAlt.isValid() ? accentAlt : QColor(kAccentAlt);
    c0.setAlpha(rimEdge);
    c1.setAlpha(rimEdge);
    QLinearGradient rim(card.left(), card.top(), card.right(), card.bottom());
    rim.setColorAt(0.0, c0);
    rim.setColorAt(0.5, QColor(255, 255, 255, rimMid));
    rim.setColorAt(1.0, c1);
    p.setPen(QPen(rim, composited ? 1.05 : 1.45));
    p.drawRoundedRect(card, radius, radius);

    if (card.width() > radius * 2.2) {
        p.setPen(QPen(QColor(255, 255, 255, composited ? 54 : 36), 0.9));
        p.drawLine(QPointF(card.left() + radius, card.top() + 1.0),
                   QPointF(card.right() - radius, card.top() + 1.0));
    }
    p.restore();
}

// Handcrafted elevated surface card with directional light physics:
//   - Vertical gradient L3_top -> L3_bot
//   - Crisp top inner specular sheen (simulating overhead cool light)
//   - Directional hairline rim brighter on top-left than bottom-right
class GlassCard : public QFrame {
public:
    explicit GlassCard(int radius = 16, QWidget* parent = nullptr)
        : QFrame(parent), m_radius(radius) {
        setObjectName("GlassCard");
        setAttribute(Qt::WA_StyledBackground, false);
        setAttribute(Qt::WA_TranslucentBackground, true);
    }

    void setTint(const QColor& top, const QColor& bot) {
        m_top = top; m_bot = bot; m_hasTint = true; update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75);

        // Subtle grounded base shadow lip
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(4, 6, 12, 90));
        p.drawRoundedRect(r.adjusted(0, 1.5, 0, 1.5), m_radius, m_radius);

        // Vertical gradient body
        QLinearGradient body(0, r.top(), 0, r.bottom());
        body.setColorAt(0.0, m_hasTint ? m_top : QColor(kBgCardTop));
        body.setColorAt(1.0, m_hasTint ? m_bot : QColor(kBgCardBot));
        p.setBrush(body);

        // Directional glass rim
        QLinearGradient rim(r.left(), r.top(), r.right(), r.bottom());
        rim.setColorAt(0.0, QColor(255, 255, 255, 42));
        rim.setColorAt(0.5, QColor(255, 255, 255, 20));
        rim.setColorAt(1.0, QColor(125, 207, 255, 26));
        p.setPen(QPen(rim, 1.0));
        p.drawRoundedRect(r, m_radius, m_radius);

        // Top inner specular highlight line
        p.setPen(QPen(QColor(255, 255, 255, 36), 1.0));
        p.drawLine(QPointF(r.left() + m_radius, r.top() + 1.0),
                   QPointF(r.right() - m_radius, r.top() + 1.0));
    }

private:
    int m_radius = 16;
    bool m_hasTint = false;
    QColor m_top, m_bot;
};

// Handcrafted macOS capsule toggle switch (exact r = H / 2, thumb pad = 3 px).
class ToggleSwitch : public QAbstractButton {
public:
    explicit ToggleSwitch(QWidget* parent = nullptr) : QAbstractButton(parent) {
        setObjectName("ToggleSwitch");
        setAttribute(Qt::WA_TranslucentBackground, true);
        setCheckable(true);
        setFixedSize(44, 24);
        setCursor(Qt::PointingHandCursor);
    }

    void setAccent(const QColor& c) { m_accent = c; update(); }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF track = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
        const qreal rad = track.height() * 0.5;

        if (isChecked()) {
            QLinearGradient g(track.left(), 0, track.right(), 0);
            g.setColorAt(0.0, m_accent);
            g.setColorAt(1.0, QColor(kAccentAlt));
            p.setBrush(isEnabled() ? QBrush(g) : QBrush(QColor(60, 70, 95)));
            p.setPen(Qt::NoPen);
        } else {
            p.setBrush(QColor(kBgDeep));
            p.setPen(QPen(QColor(255, 255, 255, 42), 1.0));
        }
        p.drawRoundedRect(track, rad, rad);

        const qreal d = track.height() - 6.0;
        const qreal tx = isChecked() ? (track.right() - d - 3.0) : (track.left() + 3.0);
        const QRectF thumb(tx, track.top() + 3.0, d, d);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 80));
        p.drawEllipse(thumb.adjusted(0, 1.0, 0, 1.0));
        p.setBrush(isEnabled() ? QColor("#f4f6ff") : QColor("#7c86a8"));
        p.drawEllipse(thumb);
    }

private:
    QColor m_accent = QColor(kAccent);
};

// Handcrafted radial arc gauge (circumference math C = 2*pi*r, crisp gradient stroke).
class DonutGauge : public QWidget {
public:
    explicit DonutGauge(int size = 104, int stroke = 9, QWidget* parent = nullptr)
        : QWidget(parent), m_stroke(stroke) {
        setObjectName("DonutGauge");
        setAttribute(Qt::WA_TranslucentBackground, true);
        setFixedSize(size, size);
    }

    void setValue(double pct, const QString& centerText, const QString& subText = {}) {
        m_pct = qBound(0.0, pct, 100.0);
        m_center = centerText;
        m_sub = subText;
        update();
    }

    void setColors(const QColor& start, const QColor& end) {
        m_start = start; m_end = end; update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const qreal pad = m_stroke * 0.5 + 3.0;
        const QRectF arcRect = QRectF(rect()).adjusted(pad, pad, -pad, -pad);

        // Background track (270 deg sweep, open at bottom like cockpit instrument)
        const int startAngle = 225 * 16;
        const int fullSpan = -270 * 16;
        p.setPen(QPen(QColor(255, 255, 255, 24), m_stroke, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawArc(arcRect, startAngle, fullSpan);

        // Active gradient arc
        const int valSpan = qRound(fullSpan * (m_pct / 100.0));
        if (valSpan != 0) {
            QLinearGradient g(arcRect.left(), arcRect.bottom(), arcRect.right(), arcRect.top());
            g.setColorAt(0.0, m_start);
            g.setColorAt(1.0, m_end);
            // Soft outer glow pass
            QColor glow = m_start; glow.setAlpha(48);
            p.setPen(QPen(glow, m_stroke + 5, Qt::SolidLine, Qt::RoundCap));
            p.drawArc(arcRect, startAngle, valSpan);
            // Crisp primary stroke
            p.setPen(QPen(QBrush(g), m_stroke, Qt::SolidLine, Qt::RoundCap));
            p.drawArc(arcRect, startAngle, valSpan);
        }

        // Centered optical readout
        QFont f = p.font();
        f.setBold(true);
        f.setPixelSize(qMax(12, qRound(width() * 0.22)));
        p.setFont(f);
        p.setPen(QColor(kFgPrimary));
        const QRectF tr = m_sub.isEmpty() ? rect() : QRectF(0, width() * 0.28, width(), width() * 0.30);
        p.drawText(tr, Qt::AlignCenter, m_center);

        if (!m_sub.isEmpty()) {
            f.setBold(false);
            f.setPixelSize(qMax(9, qRound(width() * 0.10)));
            p.setFont(f);
            p.setPen(QColor(kFgMuted));
            p.drawText(QRectF(0, width() * 0.56, width(), width() * 0.20), Qt::AlignCenter, m_sub);
        }
    }

private:
    int m_stroke = 9;
    double m_pct = 0.0;
    QString m_center = "--";
    QString m_sub;
    QColor m_start = QColor(kAccent);
    QColor m_end = QColor(kAccentAlt);
};

// Canonical dark glass application stylesheet shared across ALL native C++20/Qt6 apps.
inline QString appStyleSheet(const QString& accentHex = QString::fromLatin1(kAccent),
                             bool translucent = isCompositedEnv(),
                             bool amoled = hub::load().amoledMode) {
    const QColor acc(accentHex.isEmpty() ? QString::fromLatin1(kAccent) : accentHex);
    const QString accStr = acc.isValid() ? acc.name() : QString::fromLatin1(kAccent);
    const QString accSoft = QStringLiteral("rgba(%1, %2, %3, 46)").arg(acc.red()).arg(acc.green()).arg(acc.blue());
    const QString accLine = QStringLiteral("rgba(%1, %2, %3, 148)").arg(acc.red()).arg(acc.green()).arg(acc.blue());
    const double lum = relativeLuminance(acc);
    const QString accFg = (lum > 0.25) ? QString::fromLatin1(kBgDeep) : QString::fromLatin1(kFgPrimary);

    const char* rawCanvas  = amoled ? "#040508" : kBgCanvas;
    const char* rawSidebar = amoled ? "#000000" : kBgSidebar;
    const char* rawCard    = amoled ? "#0a0c12" : kBgCard;
    const char* rawDeep    = amoled ? "#000000" : kBgDeep;
    const char* rawCardTop = amoled ? "#10131c" : kBgCardTop;
    const char* rawCardBot = amoled ? "#07090e" : kBgCardBot;

    const QString bgCanvas  = translucent ? glassRgba(rawCanvas, 2.0)  : QString::fromLatin1(rawCanvas);
    const QString bgSidebar = translucent ? glassRgba(rawSidebar, 1.5) : QString::fromLatin1(rawSidebar);
    const QString bgCard    = translucent ? glassRgba(rawCard, 2.3)    : QString::fromLatin1(rawCard);
    const QString bgDeep    = translucent ? glassRgba(rawDeep, 2.7)    : QString::fromLatin1(rawDeep);
    const QString bgCardTop = translucent ? glassRgba(rawCardTop, 2.0) : QString::fromLatin1(rawCardTop);
    const QString bgCardBot = translucent ? glassRgba(rawCardBot, 2.6) : QString::fromLatin1(rawCardBot);

    return QStringLiteral(
        "QWidget { background: %1; color: %2; font-family: 'DejaVu Sans', sans-serif; font-size: 13px; }"
        "QFrame#GlassCard, QWidget#DonutGauge, QAbstractButton#ToggleSwitch { background: transparent; border: none; }"
        "QMainWindow, QDialog { background: %1; }"
        "QWidget#Sidebar { background: %3; border-right: 1px solid rgba(255,255,255,22); }"
        "QFrame#Card {"
        "  background: qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 %12,stop:1 %13);"
        "  border: 1px solid rgba(255,255,255,28); border-radius: 16px;"
        "}"
        "QFrame#Toolbar { background: %3; border-bottom: 1px solid rgba(255,255,255,22); }"
        "QFrame#StatusBar { background: %3; border-top: 1px solid rgba(255,255,255,22); }"
        "QFrame#Divider { background: rgba(255,255,255,20); border: none; max-height: 1px; }"
        "QLabel { background: transparent; color: %2; }"
        "QLabel#Muted { color: %5; font-size: 12px; }"
        "QLabel#Overline { color: %6; font-size: 10px; font-weight: 700; letter-spacing: 1.1px; }"
        "QLabel#Title { color: %2; font-size: 22px; font-weight: 700; letter-spacing: -0.3px; }"
        "QLabel#Subtitle { color: %5; font-size: 13px; }"
        "QLabel#CardTitle { color: %2; font-size: 15px; font-weight: 600; }"
        "QPushButton {"
        "  background: qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #283150,stop:1 #1e253d);"
        "  color: %2; border: 1px solid rgba(255,255,255,30); border-radius: 9px;"
        "  padding: 6px 14px; font-weight: 500;"
        "}"
        "QPushButton:hover { background: %7; border-color: %8; }"
        "QPushButton:pressed { background: %11; }"
        "QPushButton:disabled { color: %6; background: rgba(255,255,255,6); border-color: rgba(255,255,255,12); }"
        "QPushButton#Primary {"
        "  background: qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 %9,stop:1 #6cb6ff);"
        "  color: %10; border: 1px solid rgba(255,255,255,80); font-weight: 700;"
        "}"
        "QPushButton#Primary:hover { background: #a5e0ff; }"
        "QPushButton#Danger {"
        "  background: rgba(247,118,142,28); color: #f7768e; border: 1px solid rgba(247,118,142,96); font-weight: 600;"
        "}"
        "QPushButton#Danger:hover { background: #f7768e; color: #0a0d16; }"
        "QPushButton#NavItem {"
        "  background: transparent; color: %5; border: 1px solid transparent;"
        "  border-radius: 10px; padding: 8px 10px; text-align: left; font-weight: 500;"
        "}"
        "QPushButton#NavItem:hover { background: rgba(255,255,255,12); color: %2; }"
        "QPushButton#NavItem:checked { background: %7; color: %2; border-color: %8; font-weight: 600; }"
        "QPushButton#Ghost { background: transparent; border: none; border-radius: 8px; padding: 5px 8px; }"
        "QPushButton#Ghost:hover { background: rgba(255,255,255,16); }"
        "QLineEdit, QPlainTextEdit, QTextEdit, QSpinBox, QComboBox {"
        "  background: %11; color: %2;"
        "  border: 1px solid rgba(255,255,255,28); border-radius: 9px;"
        "  padding: 6px 10px; selection-background-color: %9; selection-color: %10;"
        "}"
        "QLineEdit:focus, QPlainTextEdit:focus, QTextEdit:focus, QComboBox:focus {"
        "  border: 1px solid %9;"
        "}"
        "QComboBox::drop-down { border: none; width: 24px; }"
        "QSpinBox::up-button, QSpinBox::down-button { background: rgba(255,255,255,16); border: none; border-radius: 3px; width: 18px; }"
        "QSpinBox::up-button:hover, QSpinBox::down-button:hover { background: %7; }"
        "QComboBox QAbstractItemView {"
        "  background: %4; color: %2; border: 1px solid rgba(255,255,255,34);"
        "  selection-background-color: %7; selection-color: %2; outline: none; padding: 4px;"
        "}"
        "QTableWidget, QTreeView, QListWidget {"
        "  background: %13; alternate-background-color: rgba(255,255,255,5);"
        "  color: %2; border: 1px solid rgba(255,255,255,24); border-radius: 14px;"
        "  gridline-color: transparent; outline: none;"
        "  selection-background-color: %7; selection-color: %2;"
        "}"
        "QTableWidget::item, QTreeView::item { padding: 6px 10px; border-radius: 0px; }"
        "QListWidget::item { padding: 6px 10px; border-radius: 6px; }"
        "QTableWidget::item:hover, QTreeView::item:hover, QListWidget::item:hover { background: rgba(255,255,255,10); }"
        "QTableWidget::item:selected, QTreeView::item:selected, QListWidget::item:selected { background: %7; color: %2; }"
        "QHeaderView::section {"
        "  background: %3; color: %6; border: none;"
        "  border-bottom: 1px solid rgba(255,255,255,22);"
        "  padding: 9px 10px; font-size: 11px; font-weight: 700; letter-spacing: 0.4px;"
        "}"
        "QSlider::groove:horizontal { height: 6px; background: rgba(255,255,255,24); border-radius: 3px; }"
        "QSlider::sub-page:horizontal { background: qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 %9,stop:1 #c0a3f9); border-radius: 3px; }"
        "QSlider::handle:horizontal { width: 18px; height: 18px; margin: -6px 0; border-radius: 9px; background: #f4f6ff; border: 2px solid %9; }"
        "QProgressBar {"
        "  background: rgba(255,255,255,16); border: none; border-radius: 4px; height: 8px; text-align: center;"
        "}"
        "QProgressBar::chunk { background: qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 %9,stop:1 #c0a3f9); border-radius: 4px; }"
        "QScrollArea { background: transparent; border: none; }"
        "QScrollBar:vertical { background: transparent; width: 6px; margin: 4px 1px; }"
        "QScrollBar::handle:vertical { background: rgba(255,255,255,46); border-radius: 3px; min-height: 28px; }"
        "QScrollBar::handle:vertical:hover { background: %8; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
        "QScrollBar:horizontal { background: transparent; height: 6px; margin: 1px 4px; }"
        "QScrollBar::handle:horizontal { background: rgba(255,255,255,46); border-radius: 3px; min-width: 28px; }"
        "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }"
        "QMenu {"
        "  background: %4; color: %2; border: 1px solid rgba(255,255,255,36);"
        "  border-radius: 12px; padding: 6px;"
        "}"
        "QMenu::item { padding: 7px 20px 7px 12px; border-radius: 7px; }"
        "QMenu::item:selected { background: %7; color: %2; }"
        "QMenu::separator { height: 1px; background: rgba(255,255,255,22); margin: 4px 8px; }"
        "QToolTip { background: %4; color: %2; border: 1px solid %8; border-radius: 6px; padding: 4px 8px; }"
        "QMessageBox { background: %1; }")
        .arg(bgCanvas)                          // %1
        .arg(QString::fromLatin1(kFgPrimary))   // %2
        .arg(bgSidebar)                         // %3
        .arg(bgCard)                            // %4
        .arg(QString::fromLatin1(kFgSecondary)) // %5
        .arg(QString::fromLatin1(kFgMuted))     // %6
        .arg(accSoft)                           // %7
        .arg(accLine)                           // %8
        .arg(accStr)                            // %9
        .arg(accFg)                             // %10
        .arg(bgDeep)                            // %11
        .arg(bgCardTop)                         // %12
        .arg(bgCardBot);                        // %13
}

inline void applyGlassWindow(QWidget* w, const QString& accentHex = QString::fromLatin1(kAccent)) {
    if (!w) return;
    const bool comp = isCompositedEnv();
    const bool amoled = hub::load().amoledMode;
    if (comp) {
        w->setAttribute(Qt::WA_TranslucentBackground, true);
        w->setAttribute(Qt::WA_StyledBackground, true);
    }
    w->setStyleSheet(appStyleSheet(accentHex, comp, amoled));
}

}  // namespace coustom::design
