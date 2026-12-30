#pragma once

#include "blood.hpp"
#include "ewmh.hpp"
#include "theme.hpp"

#include <QFileSystemWatcher>
#include <QPixmap>
#include <QTimer>
#include <QWidget>
#include <functional>

namespace coustom::ui {

class DesktopSurface : public QWidget {
    Q_OBJECT
public:
    DesktopSurface(ewmh::EwmhManager* ewmh,
                   blood::BloodClient* blood,
                   const theme::Palette& palette,
                   std::function<void()> onDesktopClick,
                   std::function<void()> onLock,
                   QWidget* parent = nullptr);

    void reloadConfig();
    void setSysInfo(const blood::SysInfo& info);
    void show();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void fitToScreen();
    void applyDesktopHints(bool sendMessage);
    void keepBehind();
    void loadWallpaper();
    void ensureProceduralBackdrop();
    void drawAmbientClock(QPainter& p);
    void showContextMenu(const QPoint& globalPos);
    void syncWatchedPaths();

    ewmh::EwmhManager* m_ewmh = nullptr;
    blood::BloodClient* m_blood = nullptr;
    theme::Palette m_pal;
    blood::SysInfo m_sysInfo;
    std::function<void()> m_onClick;
    std::function<void()> m_onLock;

    QString m_wpPath;
    QString m_wpMode = "fill";
    QPixmap m_wpRaw;
    QPixmap m_cached;
    QString m_cachedKey;
    QFileSystemWatcher m_watcher;
    QTimer m_reloadTimer;
    QTimer m_clockTimer;
};

}  // namespace coustom::ui
