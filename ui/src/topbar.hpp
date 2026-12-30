#pragma once

#include "blood.hpp"
#include "ewmh.hpp"
#include "theme.hpp"

#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QWidget>

namespace coustom::ui {

class TopBar : public QWidget {
    Q_OBJECT
public:
    TopBar(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent = nullptr);

    void show();
    void updateStatus(const blood::StatusSnapshot& snap);
    void setActiveTitle(const QString& title);

    QPushButton* clockButton() const { return m_clockBtn; }
    QPushButton* volumeButton() const { return m_volBtn; }
    QPushButton* networkButton() const { return m_netBtn; }

signals:
    void launcherRequested();
    void clockClicked();
    void volumeClicked();
    void networkClicked();

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void applyDockHints(bool sendMessage);
    void reposition();
    void updateClock();

    ewmh::EwmhManager* m_ewmh = nullptr;
    theme::Palette m_pal;
    QLabel* m_titleLbl = nullptr;
    QPushButton* m_clockBtn = nullptr;
    QPushButton* m_netBtn = nullptr;
    QPushButton* m_volBtn = nullptr;
    QPushButton* m_batBtn = nullptr;
    QTimer m_clockTimer;
};

}  // namespace coustom::ui
