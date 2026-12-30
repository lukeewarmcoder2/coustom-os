#pragma once

#include "blood.hpp"
#include "ewmh.hpp"
#include "theme.hpp"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QWidget>

namespace coustom::ui {

class SpotlightLauncher : public QWidget {
    Q_OBJECT
public:
    SpotlightLauncher(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent = nullptr);

    void setApps(const QVector<blood::AppEntry>& apps);
    void setSysInfo(const blood::SysInfo& info);
    void toggleCentered();

signals:
    void lockRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    void rebuildCategories();
    void rebuildGrid();
    void applySkipHints(bool sendMessage);
    void powerAction(const QString& action, const QString& label);
    void launchFirstMatch();

    ewmh::EwmhManager* m_ewmh = nullptr;
    theme::Palette m_pal;
    QVector<blood::AppEntry> m_allApps;
    QString m_activeCategory = "All";
    QString m_firstMatchCmd;
    QLineEdit* m_search = nullptr;
    QLabel* m_sysLbl = nullptr;
    QLabel* m_sectionLbl = nullptr;
    QHBoxLayout* m_catLayout = nullptr;
    QGridLayout* m_grid = nullptr;
};

}  // namespace coustom::ui
