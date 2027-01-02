#pragma once

#include "blood.hpp"
#include "ewmh.hpp"
#include "theme.hpp"

#include <QCalendarWidget>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>
#include <QVector>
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
    void setTimerActive(bool active);

signals:
    void timerRequested(int seconds);

private:
    QLabel* m_dateLbl = nullptr;
    QCalendarWidget* m_calendar = nullptr;
    QPushButton* m_stopTimerBtn = nullptr;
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
    void updateWifiList(const QVector<blood::WifiNetwork>& networks);
    void setActionFeedback(bool ok, const QString& message);
    void setScanning(bool scanning);

signals:
    void wifiToggleRequested(bool enable);
    void wifiScanRequested();
    void wifiConnectRequested(const QString& ssid, const QString& password);
    void disconnectRequested(const QString& connectionName);

private:
    void openPasswordPrompt(const QString& ssid);
    void closePasswordPrompt();

    QLabel* m_stateLbl = nullptr;
    QLabel* m_detailLbl = nullptr;
    QLabel* m_feedbackLbl = nullptr;
    QPushButton* m_wifiBtn = nullptr;
    QPushButton* m_scanBtn = nullptr;
    QPushButton* m_discBtn = nullptr;
    QWidget* m_listHost = nullptr;
    QVBoxLayout* m_listLayout = nullptr;
    QWidget* m_pwRow = nullptr;
    QLabel* m_pwTargetLbl = nullptr;
    QLineEdit* m_pwEdit = nullptr;
    QString m_activeConn;
    QString m_pendingSsid;
    bool m_wifiEnabled = false;
};

class ControlCenterPopup : public GlassPopup {
    Q_OBJECT
public:
    ControlCenterPopup(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent = nullptr);
    void updateStatus(const blood::StatusSnapshot& snap);
    void setPowerProfileState(const QString& active, bool available);

signals:
    void volumeRequested(int percent, const QString& control);
    void muteRequested(const QString& control);
    void brightnessRequested(int percent);
    void wifiToggleRequested(bool enable);
    void powerProfileRequested(const QString& profile);
    void screenshotRequested(int delayMs);
    void lockRequested();

private:
    QString m_control = "Master";
    bool m_wifiEnabled = false;
    bool m_updating = false;
    QPushButton* m_wifiTile = nullptr;
    QPushButton* m_muteTile = nullptr;
    QLabel* m_volPctLbl = nullptr;
    QSlider* m_volSlider = nullptr;
    QLabel* m_brPctLbl = nullptr;
    QSlider* m_brSlider = nullptr;
    QLabel* m_brDetailLbl = nullptr;
    QVector<QPair<QPushButton*, QString>> m_profileBtns;
    QLabel* m_profileNoteLbl = nullptr;
};

class ClipboardPopup : public GlassPopup {
    Q_OBJECT
public:
    ClipboardPopup(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent = nullptr);
    void setItems(const QStringList& items);

signals:
    void itemChosen(const QString& text);
    void clearRequested();

private:
    QVBoxLayout* m_listLayout = nullptr;
};

}  // namespace coustom::ui
