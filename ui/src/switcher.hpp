#pragma once

#include "ewmh.hpp"
#include "theme.hpp"

#include <QGridLayout>
#include <QLabel>
#include <QVector>
#include <QWidget>

namespace coustom::ui {

class WindowSwitcher : public QWidget {
    Q_OBJECT
public:
    WindowSwitcher(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent = nullptr);
    ~WindowSwitcher() override;

    void step(const QVector<ewmh::WindowInfo>& mruWindows, int delta);
    void cancel();

signals:
    void windowChosen(quint64 wid);

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;

private:
    void rebuildCards();
    void updateSelectionStyles();
    void commit();
    void applySkipHints(bool sendMessage);
    void centerOnActiveScreen();

    ewmh::EwmhManager* m_ewmh = nullptr;
    theme::Palette m_pal;
    QVector<ewmh::WindowInfo> m_items;
    QVector<QWidget*> m_cards;
    int m_index = 0;
    bool m_grabbed = false;
    QGridLayout* m_grid = nullptr;
    QLabel* m_titleLbl = nullptr;
};

}  // namespace coustom::ui
