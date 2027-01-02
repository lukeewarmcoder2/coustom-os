#pragma once

#include <QColor>
#include <QString>

namespace coustom::theme {

// Garuda-inspired electric cyan/violet accents over calm macOS midnight glass.
struct Palette {
    QString bgDeep      = "#0c0e18";   // Obsidian base
    QString bgSurface   = "#141826";   // Elevated surface
    QString bgGlass     = "rgba(18, 22, 36, 224)";
    QString bgGlassSoft = "rgba(26, 31, 48, 210)";
    QString bgHover     = "rgba(122, 162, 247, 42)";
    QString bgActive    = "rgba(125, 207, 255, 58)";
    QString border      = "rgba(255, 255, 255, 30)";
    QString borderFocus = "#7dcfff";   // Garuda cyan
    QString fg          = "#e4e8f7";   // Crisp moonlight white
    QString fgMuted     = "#9aa3c2";
    QString fgDim       = "#7d87a5";   // WCAG AA >= 4.52:1 on L3 #1a2035
    QString accent      = "#7dcfff";   // Electric cyan
    QString accentAlt   = "#bb9af7";   // Soft Garuda violet
    QString accentBlue  = "#7aa2f7";   // macOS-like calm blue
    QString ok          = "#73daca";   // Teal green
    QString warn        = "#e0af68";
    QString danger      = "#f7768e";

    int topBarHeight = 28;
    int dockHeight   = 56;
    int dockMargin   = 10;
    int radiusSm     = 8;
    int radiusMd     = 14;
    int radiusLg     = 18;
    int fontSize     = 10;
    QString fontFamily = "Sans";
    QString wallpaper;
    QString wallpaperMode = "fill";
};

inline QString menuStyle(const Palette& p) {
    return QStringLiteral(
        "QMenu {"
        "  background: rgba(18, 22, 36, 242);"
        "  color: %1;"
        "  border: 1px solid rgba(255, 255, 255, 36);"
        "  border-radius: 12px;"
        "  padding: 6px;"
        "  font-size: %2pt;"
        "}"
        "QMenu::item {"
        "  padding: 7px 22px 7px 12px;"
        "  border-radius: 7px;"
        "}"
        "QMenu::item:selected {"
        "  background: rgba(125, 207, 255, 48);"
        "  color: %1;"
        "}"
        "QMenu::item:disabled {"
        "  color: %3;"
        "}"
        "QMenu::separator {"
        "  height: 1px;"
        "  background: rgba(255, 255, 255, 22);"
        "  margin: 5px 8px;"
        "}")
        .arg(p.fg)
        .arg(p.fontSize)
        .arg(p.fgDim);
}

inline QString hexToRgba(const QString& hex, int alpha) {
    QColor c(hex);
    if (!c.isValid()) return QStringLiteral("rgba(18, 22, 36, %1)").arg(alpha);
    return QStringLiteral("rgba(%1, %2, %3, %4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(alpha);
}

}  // namespace coustom::theme
