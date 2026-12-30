#include "launcher.hpp"
#include "icons.hpp"

#include <QApplication>
#include <QFrame>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QLinearGradient>
#include <QProcess>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSet>
#include <QTimer>
#include <QVBoxLayout>

namespace coustom::ui {

SpotlightLauncher::SpotlightLauncher(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent)
    : QWidget(parent), m_ewmh(ewmh), m_pal(palette) {
    setObjectName("CoustomLauncher");
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setFixedSize(640, 500);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 20, 20, 16);
    root->setSpacing(12);

    // Spotlight search bar
    m_search = new QLineEdit();
    m_search->setPlaceholderText("Search apps…");
    m_search->setFixedHeight(42);
    m_search->addAction(icons::search(QColor(m_pal.accent), 16), QLineEdit::LeadingPosition);
    m_search->setStyleSheet(QStringLiteral(
        "QLineEdit {"
        "  background: rgba(255, 255, 255, 16);"
        "  color: %1;"
        "  border: 1px solid rgba(125, 207, 255, 95);"
        "  border-radius: 12px;"
        "  padding: 0 12px;"
        "  font-size: 12pt;"
        "}"
        "QLineEdit:focus {"
        "  border: 1.5px solid %2;"
        "  background: rgba(255, 255, 255, 24);"
        "}")
        .arg(m_pal.fg, m_pal.accent));
    connect(m_search, &QLineEdit::textChanged, this, [this]() { rebuildGrid(); });
    root->addWidget(m_search);

    // Category filter pills
    auto* catHost = new QWidget();
    m_catLayout = new QHBoxLayout(catHost);
    m_catLayout->setContentsMargins(0, 0, 0, 0);
    m_catLayout->setSpacing(6);
    root->addWidget(catHost);

    // Scrollable macOS-style app grid
    auto* scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet(
        "QScrollArea { background: transparent; border: none; }"
        "QScrollBar:vertical { background: transparent; width: 6px; }"
        "QScrollBar::handle:vertical { background: rgba(255, 255, 255, 48); border-radius: 3px; min-height: 24px; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }");

    auto* gridHost = new QWidget();
    gridHost->setStyleSheet("background: transparent;");
    m_grid = new QGridLayout(gridHost);
    m_grid->setContentsMargins(4, 4, 4, 4);
    m_grid->setSpacing(10);
    m_grid->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    scroll->setWidget(gridHost);
    root->addWidget(scroll, 1);

    // Hairline divider
    auto* sep = new QFrame();
    sep->setFixedHeight(1);
    sep->setStyleSheet("background: rgba(255, 255, 255, 24); border: none;");
    root->addWidget(sep);

    // Bottom power/session bar
    auto* powerRow = new QHBoxLayout();
    powerRow->setSpacing(8);
    const QColor fg(m_pal.fg);
    struct PowerSpec { QIcon icon; QString label; QString action; bool danger; };
    const QVector<PowerSpec> actions = {
        {icons::lock(fg, 15), "Lock", "lock", false},
        {icons::sleep(fg, 15), "Sleep", "sleep", false},
        {icons::logout(fg, 15), "Log out", "logout", false},
        {icons::restart(fg, 15), "Restart", "restart", true},
        {icons::power(fg, 15), "Shut down", "poweroff", true},
    };
    for (const auto& spec : actions) {
        auto* btn = new QPushButton(" " + spec.label);
        btn->setIcon(spec.icon);
        btn->setIconSize(QSize(15, 15));
        btn->setCursor(Qt::PointingHandCursor);
        btn->setFixedHeight(32);
        btn->setStyleSheet(QStringLiteral(
            "QPushButton {"
            "  background: rgba(255, 255, 255, 14);"
            "  color: %1;"
            "  border: 1px solid rgba(255, 255, 255, 20);"
            "  border-radius: 9px;"
            "  padding: 0 12px;"
            "  font-size: 9pt;"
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
    root->addLayout(powerRow);
}

void SpotlightLauncher::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRectF r = QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75);
    p.setBrush(QColor(15, 19, 32, 236));
    QLinearGradient border(0, 0, width(), height());
    border.setColorAt(0.0, QColor(125, 207, 255, 115));
    border.setColorAt(0.5, QColor(255, 255, 255, 42));
    border.setColorAt(1.0, QColor(187, 154, 247, 115));
    p.setPen(QPen(border, 1.2));
    p.drawRoundedRect(r, 20, 20);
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
            "  font-size: 9pt;"
            "  font-weight: %4;"
            "}"
            "QPushButton:hover {"
            "  background: rgba(125, 207, 255, 58);"
            "}")
            .arg(active ? m_pal.accent : "rgba(255, 255, 255, 14)")
            .arg(active ? "#0c0e18" : m_pal.fgMuted)
            .arg(active ? m_pal.accent : "rgba(255, 255, 255, 22)")
            .arg(active ? "600" : "400"));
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

    const QString query = m_search->text().trimmed().toLower();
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

        auto* card = new QPushButton();
        card->setFixedSize(110, 88);
        card->setCursor(Qt::PointingHandCursor);
        card->setToolTip(entry.comment.isEmpty() ? entry.name : entry.comment);
        card->setStyleSheet(
            "QPushButton {"
            "  background: rgba(255, 255, 255, 10);"
            "  border: 1px solid rgba(255, 255, 255, 14);"
            "  border-radius: 14px;"
            "}"
            "QPushButton:hover {"
            "  background: rgba(125, 207, 255, 36);"
            "  border: 1px solid rgba(125, 207, 255, 110);"
            "}");

        auto* inner = new QVBoxLayout(card);
        inner->setContentsMargins(6, 10, 6, 8);
        inner->setSpacing(6);

        auto* iconLbl = new QLabel();
        iconLbl->setAlignment(Qt::AlignCenter);
        iconLbl->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        iconLbl->setStyleSheet("background: transparent; border: none;");
        iconLbl->setPixmap(icons::appBadge(entry.name, entry.category, 36).pixmap(36, 36));
        inner->addWidget(iconLbl);

        const QString shortName = entry.name.length() > 14 ? entry.name.left(12) + "…" : entry.name;
        auto* nameLbl = new QLabel(shortName);
        nameLbl->setAlignment(Qt::AlignCenter);
        nameLbl->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        nameLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 9pt; background: transparent; border: none;")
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
        move(g.x() + (g.width() - width()) / 2, g.y() + (g.height() - height()) / 2 - 18);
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
    if (action == "lock") {
        emit lockRequested();
        return;
    }
    if (action == "sleep") {
        QProcess::startDetached("systemctl", {"suspend"});
        return;
    }
    const QString msg = (action == "logout")
        ? "Close all applications and log out?"
        : QStringLiteral("%1 this computer now?").arg(label);
    const auto reply = QMessageBox::question(
        nullptr, label, msg, QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (reply != QMessageBox::Yes) return;

    if (action == "logout") {
        QApplication::quit();
    } else if (action == "restart") {
        QProcess::startDetached("systemctl", {"reboot"});
    } else if (action == "poweroff") {
        QProcess::startDetached("systemctl", {"poweroff"});
    }
}

}  // namespace coustom::ui
