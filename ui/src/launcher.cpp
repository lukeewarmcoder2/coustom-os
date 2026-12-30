#include "launcher.hpp"
#include "icons.hpp"

#include <QApplication>
#include <QFrame>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMessageBox>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSet>
#include <QTimer>
#include <QVBoxLayout>

namespace coustom::ui {

namespace {
constexpr int kShadow = 14;
}

SpotlightLauncher::SpotlightLauncher(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent)
    : QWidget(parent), m_ewmh(ewmh), m_pal(palette) {
    setObjectName("CoustomLauncher");
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setFixedSize(676, 476);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(kShadow + 22, kShadow + 18, kShadow + 22, kShadow + 14);
    root->setSpacing(12);

    // Header: Spotlight title + live Blood telemetry pill
    auto* headRow = new QHBoxLayout();
    auto* brandIcon = new QLabel();
    brandIcon->setPixmap(icons::brandMark(16).pixmap(16, 16));
    headRow->addWidget(brandIcon);
    auto* headTitle = new QLabel("Applications");
    headTitle->setStyleSheet(QStringLiteral("color: %1; font-size: 11pt; font-weight: 700; padding-left: 4px;").arg(m_pal.fg));
    headRow->addWidget(headTitle);
    headRow->addStretch(1);

    m_sysLbl = new QLabel("Coustom OS");
    m_sysLbl->setStyleSheet(
        "color: #b7c2e6; font-size: 8.5pt; background: rgba(255,255,255,14); "
        "border: 1px solid rgba(255,255,255,20); border-radius: 9px; padding: 2px 10px;");
    headRow->addWidget(m_sysLbl);
    root->addLayout(headRow);

    // Spotlight search bar
    m_search = new QLineEdit();
    m_search->setPlaceholderText("Search apps, tools, or categories…");
    m_search->setFixedHeight(42);
    m_search->addAction(icons::search(QColor(m_pal.accent), 16), QLineEdit::LeadingPosition);
    m_search->setStyleSheet(QStringLiteral(
        "QLineEdit {"
        "  background: rgba(255, 255, 255, 16);"
        "  color: %1;"
        "  border: 1px solid rgba(125, 207, 255, 90);"
        "  border-radius: 13px;"
        "  padding: 0 12px;"
        "  font-size: 11.5pt;"
        "}"
        "QLineEdit:focus {"
        "  border: 1.5px solid %2;"
        "  background: rgba(255, 255, 255, 24);"
        "}")
        .arg(m_pal.fg, m_pal.accent));
    connect(m_search, &QLineEdit::textChanged, this, [this]() { rebuildGrid(); });
    connect(m_search, &QLineEdit::returnPressed, this, &SpotlightLauncher::launchFirstMatch);
    root->addWidget(m_search);

    // Category filter pills
    auto* catHost = new QWidget();
    m_catLayout = new QHBoxLayout(catHost);
    m_catLayout->setContentsMargins(0, 0, 0, 0);
    m_catLayout->setSpacing(6);
    root->addWidget(catHost);

    m_sectionLbl = new QLabel("ALL APPLICATIONS");
    m_sectionLbl->setStyleSheet(
        "color: #7c86a8; font-size: 7.5pt; font-weight: 700; letter-spacing: 1px; padding-left: 4px;");
    root->addWidget(m_sectionLbl);

    // Scrollable handcrafted app grid
    auto* scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet(
        "QScrollArea { background: transparent; border: none; }"
        "QScrollBar:vertical { background: transparent; width: 4px; margin: 4px 0; }"
        "QScrollBar::handle:vertical { background: rgba(125, 207, 255, 72); border-radius: 2px; min-height: 24px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }");

    auto* gridHost = new QWidget();
    gridHost->setStyleSheet("background: transparent;");
    m_grid = new QGridLayout(gridHost);
    m_grid->setContentsMargins(2, 2, 2, 2);
    m_grid->setSpacing(10);
    m_grid->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    scroll->setWidget(gridHost);
    root->addWidget(scroll, 1);

    auto* sep = new QFrame();
    sep->setFixedHeight(1);
    sep->setStyleSheet("background: rgba(255, 255, 255, 22); border: none;");
    root->addWidget(sep);

    // Footer: power controls + keyboard hint
    auto* powerRow = new QHBoxLayout();
    powerRow->setSpacing(6);
    const QColor fg(m_pal.fg);
    struct PowerSpec { QIcon icon; QString label; QString action; bool danger; };
    const QVector<PowerSpec> actions = {
        {icons::lock(fg, 14), "Lock", "lock", false},
        {icons::sleep(fg, 14), "Sleep", "sleep", false},
        {icons::logout(fg, 14), "Log out", "logout", false},
        {icons::restart(fg, 14), "Restart", "restart", true},
        {icons::power(fg, 14), "Shut down", "poweroff", true},
    };
    for (const auto& spec : actions) {
        auto* btn = new QPushButton(" " + spec.label);
        btn->setIcon(spec.icon);
        btn->setIconSize(QSize(14, 14));
        btn->setCursor(Qt::PointingHandCursor);
        btn->setFixedHeight(30);
        btn->setStyleSheet(QStringLiteral(
            "QPushButton {"
            "  background: rgba(255, 255, 255, 13);"
            "  color: %1;"
            "  border: 1px solid rgba(255, 255, 255, 20);"
            "  border-radius: 9px;"
            "  padding: 0 11px;"
            "  font-size: 8.5pt;"
            "}"
            "QPushButton:hover {"
            "  background: %2;"
            "  color: #0c0e18;"
            "  border: none;"
            "}")
            .arg(m_pal.fg, spec.danger ? m_pal.danger : m_pal.accent));
        const QString act = spec.action;
        const QString lbl = spec.label;
        connect(btn, &QPushButton::clicked, this, [this, act, lbl]() { powerAction(act, lbl); });
        powerRow->addWidget(btn);
    }
    powerRow->addStretch(1);

    auto* kbdHint = new QLabel("↵ Launch   Esc Close");
    kbdHint->setStyleSheet("color: #6f789a; font-size: 8pt;");
    powerRow->addWidget(kbdHint);
    root->addLayout(powerRow);
}

void SpotlightLauncher::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRectF card = QRectF(rect()).adjusted(kShadow, kShadow, -kShadow, -kShadow);

    // Floating layered drop shadow
    for (int i = 5; i >= 1; --i) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(2, 4, 10, 14 + (5 - i) * 10));
        p.drawRoundedRect(card.adjusted(-i * 2.0, -i * 1.0 + 3.0, i * 2.0, i * 2.4),
                          22 + i * 1.5, 22 + i * 1.5);
    }

    QLinearGradient bg(0, card.top(), 0, card.bottom());
    bg.setColorAt(0.0, QColor(24, 29, 48, 240));
    bg.setColorAt(0.35, QColor(15, 19, 32, 242));
    bg.setColorAt(1.0, QColor(11, 14, 25, 246));
    p.setBrush(bg);

    QLinearGradient rim(card.left(), card.top(), card.right(), card.bottom());
    rim.setColorAt(0.0, QColor(125, 207, 255, 140));
    rim.setColorAt(0.5, QColor(255, 255, 255, 48));
    rim.setColorAt(1.0, QColor(187, 154, 247, 140));
    p.setPen(QPen(rim, 1.2));
    p.drawRoundedRect(card, 22, 22);

    p.setPen(QPen(QColor(255, 255, 255, 58), 1.0));
    p.drawLine(QPointF(card.left() + 24, card.top() + 1.0),
               QPointF(card.right() - 24, card.top() + 1.0));
}

void SpotlightLauncher::setSysInfo(const blood::SysInfo& info) {
    if (info.memTotalMib > 0) {
        const QString kshort = info.kernel.section('-', 0, 0);
        m_sysLbl->setText(QStringLiteral("%1 / %2 MiB  ·  Linux %3")
                              .arg(info.memUsedMib)
                              .arg(info.memTotalMib)
                              .arg(kshort.isEmpty() ? info.kernel : kshort));
    }
}

void SpotlightLauncher::setApps(const QVector<blood::AppEntry>& apps) {
    m_allApps = apps;
    rebuildCategories();
    rebuildGrid();
}

void SpotlightLauncher::rebuildCategories() {
    while (QLayoutItem* item = m_catLayout->takeAt(0)) {
        if (QWidget* w = item->widget()) w->deleteLater();
        delete item;
    }

    QSet<QString> cats;
    for (const auto& e : m_allApps) {
        if (!e.category.isEmpty()) cats.insert(e.category);
    }
    QStringList list = {"All"};
    QStringList sorted = cats.values();
    sorted.sort(Qt::CaseInsensitive);
    for (const QString& c : sorted) {
        if (list.size() >= 7) break;
        list.push_back(c);
    }
    if (!list.contains(m_activeCategory)) m_activeCategory = "All";

    for (const QString& cat : list) {
        const bool active = (cat == m_activeCategory);
        auto* pill = new QPushButton(cat);
        pill->setCursor(Qt::PointingHandCursor);
        pill->setFixedHeight(26);
        pill->setStyleSheet(QStringLiteral(
            "QPushButton {"
            "  background: %1;"
            "  color: %2;"
            "  border: 1px solid %3;"
            "  border-radius: 13px;"
            "  padding: 0 12px;"
            "  font-size: 8.5pt;"
            "  font-weight: %4;"
            "}"
            "QPushButton:hover {"
            "  background: rgba(125, 207, 255, 58);"
            "}")
            .arg(active ? m_pal.accent : "rgba(255, 255, 255, 13)")
            .arg(active ? "#0c0e18" : m_pal.fgMuted)
            .arg(active ? m_pal.accent : "rgba(255, 255, 255, 22)")
            .arg(active ? "700" : "500"));
        connect(pill, &QPushButton::clicked, this, [this, cat]() {
            m_activeCategory = cat;
            rebuildCategories();
            rebuildGrid();
        });
        m_catLayout->addWidget(pill);
    }
    m_catLayout->addStretch(1);
}

void SpotlightLauncher::rebuildGrid() {
    while (QLayoutItem* item = m_grid->takeAt(0)) {
        if (QWidget* w = item->widget()) w->deleteLater();
        delete item;
    }
    m_firstMatchCmd.clear();

    const QString query = m_search->text().trimmed().toLower();
    m_sectionLbl->setText(query.isEmpty()
        ? (m_activeCategory == "All" ? "ALL APPLICATIONS" : m_activeCategory.toUpper())
        : "TOP MATCHES");

    constexpr int cols = 5;
    int idx = 0;
    for (const auto& entry : m_allApps) {
        if (m_activeCategory != "All" && entry.category != m_activeCategory) continue;
        if (!query.isEmpty()
            && !entry.name.toLower().contains(query)
            && !entry.comment.toLower().contains(query)
            && !entry.category.toLower().contains(query)) {
            continue;
        }
        if (idx == 0) m_firstMatchCmd = entry.launchCmd;

        const bool isFirst = (idx == 0 && !query.isEmpty());
        auto* card = new QPushButton();
        card->setFixedSize(112, 92);
        card->setCursor(Qt::PointingHandCursor);
        card->setToolTip(entry.comment.isEmpty() ? entry.name : entry.comment);
        card->setStyleSheet(QStringLiteral(
            "QPushButton {"
            "  background: %1;"
            "  border: 1px solid %2;"
            "  border-radius: 15px;"
            "}"
            "QPushButton:hover {"
            "  background: rgba(125, 207, 255, 36);"
            "  border: 1px solid rgba(125, 207, 255, 130);"
            "}")
            .arg(isFirst ? "rgba(125, 207, 255, 28)" : "rgba(255, 255, 255, 10)")
            .arg(isFirst ? "rgba(125, 207, 255, 115)" : "rgba(255, 255, 255, 16)"));

        auto* inner = new QVBoxLayout(card);
        inner->setContentsMargins(6, 11, 6, 8);
        inner->setSpacing(6);

        auto* iconLbl = new QLabel();
        iconLbl->setAlignment(Qt::AlignCenter);
        iconLbl->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        iconLbl->setStyleSheet("background: transparent; border: none;");
        iconLbl->setPixmap(icons::appIcon(entry.name, entry.icon, entry.category, 40).pixmap(40, 40));
        inner->addWidget(iconLbl);

        const QString shortName = entry.name.length() > 14 ? entry.name.left(12) + "…" : entry.name;
        auto* nameLbl = new QLabel(shortName);
        nameLbl->setAlignment(Qt::AlignCenter);
        nameLbl->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        nameLbl->setStyleSheet(QStringLiteral(
            "color: %1; font-size: 9pt; font-weight: 500; background: transparent; border: none;")
            .arg(m_pal.fg));
        inner->addWidget(nameLbl);

        const QString cmd = entry.launchCmd;
        connect(card, &QPushButton::clicked, this, [this, cmd]() {
            hide();
            QProcess::startDetached("/bin/sh", {"-c", cmd});
        });

        m_grid->addWidget(card, idx / cols, idx % cols);
        ++idx;
    }

    if (idx == 0) {
        auto* empty = new QLabel(m_allApps.isEmpty() ? "Loading applications…" : "No matching applications.");
        empty->setStyleSheet(QStringLiteral("color: %1; padding: 24px;").arg(m_pal.fgMuted));
        m_grid->addWidget(empty, 0, 0, 1, cols);
    }
}

void SpotlightLauncher::launchFirstMatch() {
    if (m_firstMatchCmd.isEmpty()) return;
    const QString cmd = m_firstMatchCmd;
    hide();
    QProcess::startDetached("/bin/sh", {"-c", cmd});
}

void SpotlightLauncher::applySkipHints(bool sendMessage) {
    if (!m_ewmh || !m_ewmh->isValid()) return;
    const quint64 wid = static_cast<quint64>(winId());
    if (!wid) return;
    if (!sendMessage) QGuiApplication::sync();
    m_ewmh->addWmStates(wid, {"_NET_WM_STATE_SKIP_TASKBAR", "_NET_WM_STATE_SKIP_PAGER"}, sendMessage);
}

void SpotlightLauncher::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    applySkipHints(false);
    QTimer::singleShot(0, this, [this]() {
        applySkipHints(true);
        raise();
        activateWindow();
        m_search->setFocus(Qt::ActiveWindowFocusReason);
    });
}

void SpotlightLauncher::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        hide();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void SpotlightLauncher::toggleCentered() {
    if (isVisible()) {
        hide();
        return;
    }
    if (QScreen* s = QApplication::primaryScreen()) {
        const QRect g = s->geometry();
        move(g.x() + (g.width() - width()) / 2, g.y() + (g.height() - height()) / 2 - 14);
    }
    m_search->clear();
    applySkipHints(false);
    show();
    raise();
    activateWindow();
    m_search->setFocus(Qt::ActiveWindowFocusReason);
}

void SpotlightLauncher::powerAction(const QString& action, const QString& label) {
    hide();
    if (action == "lock") { emit lockRequested(); return; }
    if (action == "sleep") { QProcess::startDetached("systemctl", {"suspend"}); return; }
    const QString msg = (action == "logout")
        ? "Close all applications and log out?"
        : QStringLiteral("%1 this computer now?").arg(label);
    const auto reply = QMessageBox::question(
        nullptr, label, msg, QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (reply != QMessageBox::Yes) return;
    if (action == "logout") QApplication::quit();
    else if (action == "restart") QProcess::startDetached("systemctl", {"reboot"});
    else if (action == "poweroff") QProcess::startDetached("systemctl", {"poweroff"});
}

}  // namespace coustom::ui
