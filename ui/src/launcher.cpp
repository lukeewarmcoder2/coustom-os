#include "launcher.hpp"
#include "design.hpp"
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
// Mathematically derived launcher geometry (base unit u = 4 px):
// Width:  4*132 + 3*12 = 564 grid -> 564 + 2*24 + 12 = 624 px (fits 800x600 & 1024x768).
// Height: 20(pad) + 28(head) + 40(search) + 28(cats) + 16(overline)
//       + (3*92 + 2*12 + 4)(3-row grid) + 1(div) + 30(footer) + 16(pad) + 7*12(gaps) = 567 px.
//         Fits inside 720p (606 px avail) and 1024x768 (654 px avail) with zero clipping.
constexpr int kShadow = 14;
constexpr int kCols = 4;
constexpr int kCardW = 132;
constexpr int kCardH = 92;
constexpr int kGap = 12;
constexpr int kGridPad = 24;
constexpr int kGridW = kCols * kCardW + (kCols - 1) * kGap;
constexpr int kBaseW = kGridW + 2 * kGridPad + 12;  // +12 px scrollbar reserve
constexpr int kBaseH = 572;
constexpr int kOuterR = 22;
}

SpotlightLauncher::SpotlightLauncher(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent)
    : QWidget(parent), m_ewmh(ewmh), m_pal(palette) {
    setObjectName("CoustomLauncher");
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
    setAttribute(Qt::WA_TranslucentBackground, true);
    const bool comp = m_ewmh && m_ewmh->isComposited();
    const int pad = comp ? kShadow : 0;
    setFixedSize(kBaseW + 2 * pad, kBaseH + 2 * pad);

    auto* root = new QVBoxLayout(this);
    root->setObjectName("LauncherRoot");
    root->setContentsMargins(pad + kGridPad, pad + 20, pad + kGridPad, pad + 16);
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
    m_grid->setContentsMargins(0, 2, 0, 2);
    m_grid->setSpacing(kGap);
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
            "  padding: 0 9px;"
            "  font-size: 12px;"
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
    const bool comp = m_ewmh && m_ewmh->isComposited();
    const QRectF card = comp
        ? QRectF(rect()).adjusted(kShadow, kShadow, -kShadow, -kShadow)
        : QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);

    if (comp) {
        // Floating layered drop shadow — only when compositor is active.
        for (int i = 5; i >= 1; --i) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(2, 4, 10, 14 + (5 - i) * 10));
            p.drawRoundedRect(card.adjusted(-i * 2.0, -i * 1.0 + 3.0, i * 2.0, i * 2.4),
                              kOuterR + i * 1.5, kOuterR + i * 1.5);
        }
    }

    QLinearGradient bg(0, card.top(), 0, card.bottom());
    bg.setColorAt(0.0, QColor(24, 29, 48, comp ? 242 : 255));
    bg.setColorAt(0.35, QColor(15, 19, 32, comp ? 244 : 255));
    bg.setColorAt(1.0, QColor(11, 14, 25, comp ? 248 : 255));
    p.setBrush(bg);

    QLinearGradient rim(card.left(), card.top(), card.right(), card.bottom());
    rim.setColorAt(0.0, QColor(125, 207, 255, comp ? 140 : 185));
    rim.setColorAt(0.5, QColor(255, 255, 255, comp ? 48 : 72));
    rim.setColorAt(1.0, QColor(187, 154, 247, comp ? 140 : 185));
    p.setPen(QPen(rim, comp ? 1.2 : 1.6));
    p.drawRoundedRect(card, kOuterR, kOuterR);

    p.setPen(QPen(QColor(255, 255, 255, 58), 1.0));
    p.drawLine(QPointF(card.left() + 24, card.top() + 1.2),
               QPointF(card.right() - 24, card.top() + 1.2));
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
    // Filter duplicate auxiliary preference desktop entries that clutter the launcher grid.
    m_allApps.clear();
    for (const auto& e : apps) {
        if (e.id.contains("mousepad-settings") || e.name == "Text Editor Settings") continue;
        m_allApps.push_back(e);
    }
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
        card->setFixedSize(kCardW, kCardH);
        card->setCursor(Qt::PointingHandCursor);
        card->setToolTip(entry.comment.isEmpty() ? entry.name : entry.comment);
        card->setStyleSheet(QStringLiteral(
            "QPushButton {"
            "  background: %1;"
            "  border: 1px solid %2;"
            "  border-radius: 12px;"
            "}"
            "QPushButton:hover {"
            "  background: rgba(125, 207, 255, 36);"
            "  border: 1px solid rgba(125, 207, 255, 130);"
            "}")
            .arg(isFirst ? "rgba(125, 207, 255, 28)" : "rgba(255, 255, 255, 10)")
            .arg(isFirst ? "rgba(125, 207, 255, 115)" : "rgba(255, 255, 255, 16)"));

        auto* inner = new QVBoxLayout(card);
        inner->setContentsMargins(6, 12, 6, 8);
        inner->setSpacing(8);

        auto* iconLbl = new QLabel();
        iconLbl->setAlignment(Qt::AlignCenter);
        iconLbl->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        iconLbl->setStyleSheet("background: transparent; border: none;");
        iconLbl->setPixmap(icons::appIcon(entry.name, entry.icon, entry.category, 40).pixmap(40, 40));
        inner->addWidget(iconLbl);

        QString display = entry.name;
        if (display == "Install Coustom OS") display = "Install OS";
        auto* nameLbl = new QLabel(display);
        nameLbl->setAlignment(Qt::AlignCenter);
        nameLbl->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        nameLbl->setStyleSheet(QStringLiteral(
            "color: %1; font-size: 12px; font-weight: 500; background: transparent; border: none;")
            .arg(m_pal.fg));
        inner->addWidget(nameLbl);

        const QString cmd = entry.launchCmd;
        connect(card, &QPushButton::clicked, this, [this, cmd]() {
            hide();
            QProcess::startDetached("/bin/sh", {"-c", cmd});
        });

        m_grid->addWidget(card, idx / kCols, idx % kCols);
        ++idx;
    }

    if (idx == 0) {
        auto* empty = new QLabel(m_allApps.isEmpty() ? "Loading applications…" : "No matching applications.");
        empty->setStyleSheet(QStringLiteral("color: %1; padding: 24px;").arg(m_pal.fgMuted));
        m_grid->addWidget(empty, 0, 0, 1, kCols);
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
    const bool comp = m_ewmh && m_ewmh->isComposited();
    const int pad = comp ? kShadow : 0;
    int availH = kBaseH + 2 * pad;
    int availTop = 0;
    int availLeft = 0;
    int availW = 1280;
    if (QScreen* s = QApplication::primaryScreen()) {
        const QRect g = s->geometry();
        availTop = g.y() + m_pal.topBarHeight;
        availLeft = g.x();
        availW = g.width();
        availH = g.height() - m_pal.topBarHeight - m_pal.dockHeight - m_pal.dockMargin - 20;
    }
    const int targetW = kBaseW + 2 * pad;
    const int targetH = qMin(kBaseH + 2 * pad, qMax(360, availH));
    setFixedSize(targetW, targetH);
    if (auto* root = findChild<QVBoxLayout*>("LauncherRoot")) {
        root->setContentsMargins(pad + kGridPad, pad + 20, pad + kGridPad, pad + 16);
    }
    if (comp) {
        clearMask();
    } else {
        setMask(design::roundedRectMask(QRect(0, 0, targetW, targetH), kOuterR));
    }
    move(availLeft + (availW - targetW) / 2, availTop + qMax(8, (availH - targetH) / 2));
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
