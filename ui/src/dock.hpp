#pragma once

#include "ewmh.hpp"
#include "theme.hpp"

#include <QFrame>
#include <QHBoxLayout>
#include <QWidget>
#include <functional>

namespace coustom::ui {

class DockBar : public QWidget {
    Q_OBJECT
public:
    DockBar(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent = nullptr);

    void show();
    void setWindows(const QVector<ewmh::WindowInfo>& windows);

signals:
    void launcherClicked();
    void lockClicked();
    void windowActivated(quint64 wid);

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void applyDockHints(bool sendMessage);
    void reposition();
    QWidget* makePinnedButton(const QIcon& icon, const QString& tip,
                              const std::function<void()>& onClick, int iconPx = 32);

    ewmh::EwmhManager* m_ewmh = nullptr;
    theme::Palette m_pal;
    QHBoxLayout* m_rootLayout = nullptr;
    QHBoxLayout* m_windowsLayout = nullptr;
    QFrame* m_sep = nullptr;
};

}  // namespace coustom::ui
