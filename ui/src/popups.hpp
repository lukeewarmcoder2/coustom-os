#pragma once

#include "blood.hpp"
#include "ewmh.hpp"
#include "theme.hpp"

#include <QCalendarWidget>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QWidget>

namespace coustom::ui {

class GlassPopup : public QWidget {
    Q_OBJECT
public:
    GlassPopup(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent = nullptr);
    void showBelow(QWidget* anchor);

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

    ewmh::EwmhManager* m_ewmh = nullptr;
    theme::Palette m_pal;

private:
    void applySkipHints(bool sendMessage);
};

class CalendarPopup : public GlassPopup {
    Q_OBJECT
public:
    CalendarPopup(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent = nullptr);
    void refreshDate();

private:
    QLabel* m_dateLbl = nullptr;
    QCalendarWidget* m_calendar = nullptr;
};

class VolumePopup : public GlassPopup {
    Q_OBJECT
public:
    VolumePopup(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent = nullptr);
    void updateStatus(const blood::VolumeStatus& status);

signals:
    void volumeRequested(int percent, const QString& control);
    void muteRequested(const QString& control);

private:
    QString m_control = "Master";
    QLabel* m_pctLbl = nullptr;
    QSlider* m_slider = nullptr;
    QPushButton* m_muteBtn = nullptr;
    QLabel* m_detailLbl = nullptr;
    bool m_updating = false;
};

class NetworkPopup : public GlassPopup {
    Q_OBJECT
public:
    NetworkPopup(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent = nullptr);
    void updateStatus(const blood::NetworkStatus& status);

signals:
    void wifiToggleRequested(bool enable);

private:
    QLabel* m_stateLbl = nullptr;
    QLabel* m_detailLbl = nullptr;
    QPushButton* m_wifiBtn = nullptr;
    bool m_wifiEnabled = false;
};

}  // namespace coustom::ui
