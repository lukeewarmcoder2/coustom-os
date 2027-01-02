#pragma once

#include "blood.hpp"
#include "ewmh.hpp"
#include "hub.hpp"
#include "theme.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSet>
#include <QTimer>
#include <QVariantAnimation>
#include <QVector>
#include <QWidget>

namespace coustom::ui {

class DynamicPill : public QPushButton {
    Q_OBJECT
public:
    explicit DynamicPill(const theme::Palette& pal, QWidget* parent = nullptr);

    void setClockText(const QString& text, const QString& tip);
    void setMediaState(bool playing, const QString& label);
    void setTimerRemaining(int seconds);  // <=0 clears timer
    void flashNotification(const QString& summary);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void refreshDisplay();
    void animateToText(const QString& text);

    theme::Palette m_pal;
    QString m_clockText;
    QString m_mediaLabel;
    QString m_notifText;
    bool m_mediaPlaying = false;
    int m_timerSecs = 0;
    int m_wavePhase = 0;
    QString m_displayText;
    QTimer m_waveTimer;
    QTimer m_notifTimer;
    QVariantAnimation m_widthAnim;
};

class TopBar : public QWidget {
    Q_OBJECT
public:
    TopBar(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent = nullptr);

    void show();
    void updateStatus(const blood::StatusSnapshot& snap);
    void setActiveTitle(const QString& title);
    void updateWorkspaces(int count, int current, const QSet<int>& occupied);
    void setMediaState(bool playing, const QString& label);
    void setTimerRemaining(int seconds);
    void flashNotification(const QString& summary);
    void setClipboardCount(int count);
    void applyHubConfig(const hub::HubConfig& cfg);

    QPushButton* clockButton() const { return m_pill; }
    QPushButton* volumeButton() const { return m_volBtn; }
    QPushButton* networkButton() const { return m_netBtn; }
    QPushButton* controlButton() const { return m_ctrlBtn; }
    QPushButton* clipboardButton() const { return m_clipBtn; }

signals:
    void launcherRequested();
    void workspaceSelected(int index);
    void clockClicked();
    void volumeClicked();
    void networkClicked();
    void controlCenterClicked();
    void clipboardClicked();

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void applyDockHints(bool sendMessage);
    void reposition();
    void updateClock();
    void sampleSysStats();
    void samplePrivacyChips();

    ewmh::EwmhManager* m_ewmh = nullptr;
    theme::Palette m_pal;
    hub::HubConfig m_hub;
    int m_barHeight = 36;
    quint64 m_prevCpuTotal = 0;
    quint64 m_prevCpuIdle = 0;
    QHBoxLayout* m_wsLayout = nullptr;
    QVector<QPushButton*> m_wsBtns;
    QLabel* m_titleLbl = nullptr;
    DynamicPill* m_pill = nullptr;
    QWidget* m_statsIsland = nullptr;
    QPushButton* m_statsBtn = nullptr;
    QLabel* m_micChip = nullptr;
    QLabel* m_camChip = nullptr;
    QPushButton* m_clipBtn = nullptr;
    QPushButton* m_netBtn = nullptr;
    QPushButton* m_volBtn = nullptr;
    QPushButton* m_batBtn = nullptr;
    QPushButton* m_ctrlBtn = nullptr;
    QTimer m_clockTimer;
    QTimer m_statsTimer;
};

}  // namespace coustom::ui
