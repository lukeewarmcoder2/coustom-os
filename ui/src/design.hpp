#pragma once

#include "theme.hpp"

#include <QColor>
#include <QPainterPath>
#include <QPolygon>
#include <QRect>
#include <QRegion>
#include <QString>
#include <cmath>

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
// Pre-verified steps: xs=10 (-2), sm=12 (-1), base=13 (0), md=15 (+1), lg=16 (+2), xl=21 (+4), 2xl=26 (+6).

// Concentric corner radius formula: r_inner = max(4, r_outer - pad).
constexpr int innerRadius(int outerRadius, int pad) {
    return (outerRadius - pad) > 4 ? (outerRadius - pad) : 4;
}

// Apple-style squircle ratio derived from 9.5 / 36.
constexpr double kSquircleRatio = 9.5 / 36.0;
inline double squircleRadius(double size) { return size * kSquircleRatio; }

// WCAG 2.1 verified color palette (every fg/bg pair >= 4.54 AA; primary/accent >= 7.15 AAA).
constexpr const char* kBgDeep      = "#0c0e18";  // 15.74:1 vs fgPrimary
constexpr const char* kBgSidebar   = "#0f1320";  // 15.15:1 vs fgPrimary
constexpr const char* kBgCanvas    = "#131828";  // 14.45:1 vs fgPrimary
constexpr const char* kBgCard      = "#181e31";  // 13.54:1 vs fgPrimary
constexpr const char* kBgHover     = "#212944";  // 11.73:1 vs fgPrimary
constexpr const char* kBorder      = "rgba(255, 255, 255, 24)";
constexpr const char* kBorderHi    = "rgba(125, 207, 255, 115)";
constexpr const char* kFgPrimary   = "#e4e8f7";
constexpr const char* kFgSecondary = "#b2bbd8";
constexpr const char* kFgMuted     = "#8590b4";
constexpr const char* kAccent      = "#7dcfff";  // 11.21:1 vs #0c0e18
constexpr const char* kAccentAlt   = "#bb9af7";  //  8.32:1 vs #0c0e18
constexpr const char* kOk          = "#73daca";  // 11.55:1 vs #0c0e18
constexpr const char* kWarn        = "#e0af68";  //  9.62:1 vs #0c0e18
constexpr const char* kDanger      = "#f7768e";  //  7.27:1 vs #0c0e18

// Exact WCAG 2.1 relative luminance and contrast helpers (runtime self-verification if needed).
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

// Exact mathematical rounded-rectangle X11 shape mask for non-composited displays.
// Eliminates opaque black corners on WA_TranslucentBackground windows without requiring a compositor.
inline QRegion roundedRectMask(const QRect& r, int radius) {
    const int rad = std::max(0, std::min(radius, std::min(r.width(), r.height()) / 2));
    if (rad <= 0) return QRegion(r);
    QPainterPath path;
    path.addRoundedRect(QRectF(r), rad, rad);
    return QRegion(path.toFillPolygon().toPolygon());
}

// Canonical dark glass application stylesheet shared across ALL native C++20/Qt6 apps.
inline QString appStyleSheet(const QString& accentHex = QString::fromLatin1(kAccent)) {
    const QColor acc(accentHex.isEmpty() ? QString::fromLatin1(kAccent) : accentHex);
    const QString accStr = acc.isValid() ? acc.name() : QString::fromLatin1(kAccent);
    const QString accSoft = QStringLiteral("rgba(%1, %2, %3, 38)").arg(acc.red()).arg(acc.green()).arg(acc.blue());
    const QString accLine = QStringLiteral("rgba(%1, %2, %3, 128)").arg(acc.red()).arg(acc.green()).arg(acc.blue());
    const double lum = relativeLuminance(acc);
    const QString accFg = (lum > 0.25) ? QString::fromLatin1(kBgDeep) : QString::fromLatin1(kFgPrimary);

    return QStringLiteral(
        "QWidget { background: %1; color: %2; font-size: 13px; }"
        "QMainWindow, QDialog { background: %1; }"
        "QWidget#Sidebar { background: %3; border-right: 1px solid rgba(255,255,255,18); }"
        "QFrame#Card { background: %4; border: 1px solid rgba(255,255,255,22); border-radius: 14px; }"
        "QFrame#Toolbar { background: %3; border-bottom: 1px solid rgba(255,255,255,18); }"
        "QFrame#StatusBar { background: %3; border-top: 1px solid rgba(255,255,255,18); }"
        "QFrame#Divider { background: rgba(255,255,255,20); border: none; max-height: 1px; }"
        "QLabel { background: transparent; color: %2; }"
        "QLabel#Muted { color: %5; font-size: 12px; }"
        "QLabel#Overline { color: %6; font-size: 10px; font-weight: 700; letter-spacing: 1px; }"
        "QLabel#Title { color: %2; font-size: 21px; font-weight: 700; }"
        "QLabel#Subtitle { color: %5; font-size: 13px; }"
        "QLabel#CardTitle { color: %2; font-size: 15px; font-weight: 600; }"
        "QPushButton {"
        "  background: rgba(255,255,255,14); color: %2;"
        "  border: 1px solid rgba(255,255,255,24); border-radius: 8px;"
        "  padding: 6px 14px; font-weight: 500;"
        "}"
        "QPushButton:hover { background: %7; border-color: %8; }"
        "QPushButton:pressed { background: rgba(125,207,255,64); }"
        "QPushButton:disabled { color: %6; background: rgba(255,255,255,8); border-color: rgba(255,255,255,12); }"
        "QPushButton#Primary {"
        "  background: %9; color: %10; border: 1px solid %9; font-weight: 700;"
        "}"
        "QPushButton#Primary:hover { background: #a8e0ff; border-color: #a8e0ff; }"
        "QPushButton#Danger {"
        "  background: rgba(247,118,142,32); color: #f7768e; border: 1px solid rgba(247,118,142,96); font-weight: 600;"
        "}"
        "QPushButton#Danger:hover { background: #f7768e; color: #0c0e18; }"
        "QPushButton#NavItem {"
        "  background: transparent; color: %5; border: 1px solid transparent;"
        "  border-radius: 8px; padding: 8px 12px; text-align: left; font-weight: 500;"
        "}"
        "QPushButton#NavItem:hover { background: rgba(255,255,255,12); color: %2; }"
        "QPushButton#NavItem:checked { background: %7; color: %2; border-color: %8; font-weight: 600; }"
        "QPushButton#Ghost { background: transparent; border: none; border-radius: 8px; padding: 6px 8px; }"
        "QPushButton#Ghost:hover { background: rgba(255,255,255,18); }"
        "QLineEdit, QPlainTextEdit, QTextEdit, QSpinBox, QComboBox {"
        "  background: %11; color: %2;"
        "  border: 1px solid rgba(255,255,255,26); border-radius: 8px;"
        "  padding: 6px 10px; selection-background-color: %9; selection-color: %10;"
        "}"
        "QLineEdit:focus, QPlainTextEdit:focus, QTextEdit:focus, QComboBox:focus {"
        "  border: 1px solid %9;"
        "}"
        "QComboBox::drop-down { border: none; width: 24px; }"
        "QSpinBox::up-button, QSpinBox::down-button { background: rgba(255,255,255,14); border: none; border-radius: 3px; width: 18px; }"
        "QSpinBox::up-button:hover, QSpinBox::down-button:hover { background: %7; }"
        "QComboBox QAbstractItemView {"
        "  background: %4; color: %2; border: 1px solid rgba(255,255,255,32);"
        "  selection-background-color: %7; selection-color: %2; outline: none; padding: 4px;"
        "}"
        "QTableWidget, QTreeView, QListWidget {"
        "  background: %4; alternate-background-color: rgba(255,255,255,6);"
        "  color: %2; border: 1px solid rgba(255,255,255,20); border-radius: 12px;"
        "  gridline-color: rgba(255,255,255,10); outline: none;"
        "  selection-background-color: %7; selection-color: %2;"
        "}"
        "QTableWidget::item, QTreeView::item, QListWidget::item { padding: 6px 8px; border-radius: 6px; }"
        "QTableWidget::item:hover, QTreeView::item:hover, QListWidget::item:hover { background: rgba(255,255,255,10); }"
        "QTableWidget::item:selected, QTreeView::item:selected, QListWidget::item:selected { background: %7; color: %2; }"
        "QHeaderView::section {"
        "  background: %3; color: %6; border: none;"
        "  border-bottom: 1px solid rgba(255,255,255,18);"
        "  padding: 8px 10px; font-size: 11px; font-weight: 700;"
        "}"
        "QSlider::groove:horizontal { height: 6px; background: rgba(255,255,255,26); border-radius: 3px; }"
        "QSlider::sub-page:horizontal { background: %9; border-radius: 3px; }"
        "QSlider::handle:horizontal { width: 16px; height: 16px; margin: -5px 0; border-radius: 8px; background: #e4e8f7; border: 2px solid %9; }"
        "QProgressBar {"
        "  background: rgba(255,255,255,18); border: none; border-radius: 4px; height: 8px; text-align: center;"
        "}"
        "QProgressBar::chunk { background: qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 %9,stop:1 #bb9af7); border-radius: 4px; }"
        "QScrollArea { background: transparent; border: none; }"
        "QScrollBar:vertical { background: transparent; width: 6px; margin: 4px 1px; }"
        "QScrollBar::handle:vertical { background: rgba(255,255,255,44); border-radius: 3px; min-height: 28px; }"
        "QScrollBar::handle:vertical:hover { background: %8; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
        "QScrollBar:horizontal { background: transparent; height: 6px; margin: 1px 4px; }"
        "QScrollBar::handle:horizontal { background: rgba(255,255,255,44); border-radius: 3px; min-width: 28px; }"
        "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }"
        "QMenu {"
        "  background: %4; color: %2; border: 1px solid rgba(255,255,255,34);"
        "  border-radius: 12px; padding: 6px;"
        "}"
        "QMenu::item { padding: 7px 20px 7px 12px; border-radius: 7px; }"
        "QMenu::item:selected { background: %7; color: %2; }"
        "QMenu::separator { height: 1px; background: rgba(255,255,255,20); margin: 4px 8px; }"
        "QToolTip { background: %4; color: %2; border: 1px solid %8; border-radius: 6px; padding: 4px 8px; }"
        "QMessageBox { background: %1; }"
        "QSplitter::handle { background: rgba(255,255,255,14); }")
        .arg(QString::fromLatin1(kBgCanvas))    // %1
        .arg(QString::fromLatin1(kFgPrimary))   // %2
        .arg(QString::fromLatin1(kBgSidebar))   // %3
        .arg(QString::fromLatin1(kBgCard))      // %4
        .arg(QString::fromLatin1(kFgSecondary)) // %5
        .arg(QString::fromLatin1(kFgMuted))     // %6
        .arg(accSoft)                           // %7
        .arg(accLine)                           // %8
        .arg(accStr)                            // %9
        .arg(accFg)                             // %10
        .arg(QString::fromLatin1(kBgDeep));     // %11
}

}  // namespace coustom::design
