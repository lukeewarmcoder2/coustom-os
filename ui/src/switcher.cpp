#include "switcher.hpp"
#include "design.hpp"
#include "icons.hpp"

#include <QApplication>
#include <QCursor>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QTimer>
#include <QVBoxLayout>

namespace coustom::ui {

namespace {
constexpr int kMaxCols = 6;
constexpr int kCardWidth = 132;
constexpr int kCardHeight = 112;
constexpr int kRadius = 18;
}  // namespace

WindowSwitcher::WindowSwitcher(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent)
    : QWidget(parent), m_ewmh(ewmh), m_pal(palette) {
    setObjectName("CoustomSwitcher");
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setFocusPolicy(Qt::StrongFocus);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 16, 20, 14);
    root->setSpacing(12);

    auto* header = new QHBoxLayout();
    header->setSpacing(8);
    m_titleLbl = new QLabel("Switch Windows");
    m_titleLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 11pt; font-weight: 700;").arg(m_pal.fg));
    header->addWidget(m_titleLbl);
    header->addStretch(1);

    auto* hintLbl = new QLabel("Tab / Shift+Tab  ·  Release Alt  ·  Esc");
    hintLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 8.5pt;").arg(m_pal.fgDim));
    header->addWidget(hintLbl);
    root->addLayout(header);

    m_grid = new QGridLayout();
    m_grid->setSpacing(10);
    root->addLayout(m_grid);
}

WindowSwitcher::~WindowSwitcher() {
    if (m_grabbed) {
        releaseKeyboard();
        m_grabbed = false;
    }
}

void WindowSwitcher::paintEvent(QPaintEvent*) {
    QPainter p(this);
    const bool comp = m_ewmh && m_ewmh->isComposited();
    const QRectF r = QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75);
    design::paintGlassSurface(p, r, kRadius, comp,
                              QColor(m_pal.accent), QColor(m_pal.accentAlt), 2.1, 0);
}

void WindowSwitcher::applySkipHints(bool sendMessage) {
    if (!m_ewmh || !m_ewmh->isValid()) return;
    const quint64 wid = static_cast<quint64>(winId());
    if (!wid) return;
    if (!sendMessage) QGuiApplication::sync();
    m_ewmh->addWmStates(wid, {
        "_NET_WM_STATE_ABOVE",
        "_NET_WM_STATE_SKIP_TASKBAR",
        "_NET_WM_STATE_SKIP_PAGER",
    }, sendMessage);
}

void WindowSwitcher::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    applySkipHints(false);
    QTimer::singleShot(0, this, [this]() {
        if (!isVisible()) return;
        applySkipHints(true);
        if (!m_grabbed) {
            grabKeyboard();
            m_grabbed = true;
        }
    });
}

void WindowSwitcher::hideEvent(QHideEvent* event) {
    if (m_grabbed) {
        releaseKeyboard();
        m_grabbed = false;
    }
    QWidget::hideEvent(event);
}

void WindowSwitcher::centerOnActiveScreen() {
    adjustSize();
    QScreen* scr = QApplication::screenAt(QCursor::pos());
    if (!scr) scr = QApplication::primaryScreen();
    if (scr) {
        const QRect g = scr->geometry();
        move(g.x() + (g.width() - width()) / 2, g.y() + (g.height() - height()) / 2);
    }
    if (m_ewmh && m_ewmh->isComposited()) {
        clearMask();
    } else {
        setMask(design::roundedRectMask(QRect(0, 0, width(), height()), kRadius));
    }
}

void WindowSwitcher::step(const QVector<ewmh::WindowInfo>& mruWindows, int delta) {
    if (!isVisible()) {
        if (mruWindows.isEmpty()) return;
        m_items = mruWindows;
        const int n = static_cast<int>(m_items.size());
        m_index = (n > 1) ? ((delta >= 0) ? 1 : (n - 1)) : 0;
        rebuildCards();
        centerOnActiveScreen();
        applySkipHints(false);
        show();
        raise();
        activateWindow();
        if (!m_grabbed) {
            grabKeyboard();
            m_grabbed = true;
        }
        return;
    }

    const int n = static_cast<int>(m_items.size());
    if (n <= 0) {
        cancel();
        return;
    }
    m_index = ((m_index + delta) % n + n) % n;
    updateSelectionStyles();
}

void WindowSwitcher::rebuildCards() {
    while (QLayoutItem* item = m_grid->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    m_cards.clear();
    m_cards.reserve(m_items.size());

    for (int i = 0; i < m_items.size(); ++i) {
        const ewmh::WindowInfo& info = m_items[i];
        auto* card = new QPushButton();
        card->setFixedSize(kCardWidth, kCardHeight);
        card->setCursor(Qt::PointingHandCursor);
        card->setFocusPolicy(Qt::NoFocus);

        auto* lay = new QVBoxLayout(card);
        lay->setContentsMargins(8, 12, 8, 8);
        lay->setSpacing(6);

        const QString iconKey = info.wmClass.isEmpty() ? info.title : info.wmClass;
        auto* icoLbl = new QLabel();
        icoLbl->setAlignment(Qt::AlignCenter);
        icoLbl->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        icoLbl->setPixmap(icons::appIcon(iconKey, info.wmClass.toLower(), {}, 42).pixmap(42, 42));
        lay->addWidget(icoLbl, 0, Qt::AlignCenter);

        const QString title = info.title.trimmed().isEmpty() ? QStringLiteral("Window") : info.title.trimmed();
        auto* nameLbl = new QLabel(title.length() > 16 ? title.left(14) + "…" : title);
        nameLbl->setAlignment(Qt::AlignCenter);
        nameLbl->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        nameLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 9pt; font-weight: 600; background: transparent; border: none;").arg(m_pal.fg));
        lay->addWidget(nameLbl);

        const QString wsText = info.desktop < 0 ? QStringLiteral("ALL") : QStringLiteral("WS %1").arg(info.desktop + 1);
        auto* wsLbl = new QLabel(wsText);
        wsLbl->setAlignment(Qt::AlignCenter);
        wsLbl->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        wsLbl->setStyleSheet(QStringLiteral(
            "color: %1; background: rgba(255, 255, 255, 16); border: none; border-radius: 6px; padding: 1px 6px; font-size: 7.5pt; font-weight: 600;")
            .arg(m_pal.fgMuted));
        lay->addWidget(wsLbl, 0, Qt::AlignCenter);

        connect(card, &QPushButton::clicked, this, [this, i]() {
            m_index = i;
            commit();
        });

        const int row = i / kMaxCols;
        const int col = i % kMaxCols;
        m_grid->addWidget(card, row, col);
        m_cards.push_back(card);
    }
    updateSelectionStyles();
}

void WindowSwitcher::updateSelectionStyles() {
    for (int i = 0; i < m_cards.size(); ++i) {
        const bool sel = (i == m_index);
        m_cards[i]->setStyleSheet(sel
            ? QStringLiteral(
                "QPushButton { background: rgba(125, 207, 255, 48); border: 1.5px solid %1; border-radius: 14px; }")
                .arg(m_pal.accent)
            : QStringLiteral(
                "QPushButton { background: rgba(255, 255, 255, 10); border: 1px solid rgba(255, 255, 255, 18); border-radius: 14px; }"
                "QPushButton:hover { background: rgba(125, 207, 255, 26); border-color: rgba(125, 207, 255, 90); }"));
    }
    if (m_index >= 0 && m_index < m_items.size()) {
        const QString full = m_items[m_index].title.trimmed();
        m_titleLbl->setText(full.isEmpty() ? QStringLiteral("Window") : (full.length() > 44 ? full.left(41) + "…" : full));
    }
}

void WindowSwitcher::commit() {
    quint64 wid = 0;
    if (m_index >= 0 && m_index < m_items.size()) {
        wid = m_items[m_index].id;
    }
    hide();
    if (wid) emit windowChosen(wid);
}

void WindowSwitcher::cancel() {
    hide();
}

void WindowSwitcher::keyPressEvent(QKeyEvent* event) {
    const int key = event->key();
    if (key == Qt::Key_Tab || key == Qt::Key_Right || key == Qt::Key_Down) {
        const int delta = (event->modifiers() & Qt::ShiftModifier) && key == Qt::Key_Tab ? -1 : 1;
        step(m_items, delta);
        event->accept();
        return;
    }
    if (key == Qt::Key_Backtab || key == Qt::Key_Left || key == Qt::Key_Up) {
        step(m_items, -1);
        event->accept();
        return;
    }
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        commit();
        event->accept();
        return;
    }
    if (key == Qt::Key_Escape) {
        cancel();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void WindowSwitcher::keyReleaseEvent(QKeyEvent* event) {
    const int key = event->key();
    if (key == Qt::Key_Alt || key == Qt::Key_AltGr) {
        commit();
        event->accept();
        return;
    }
    QWidget::keyReleaseEvent(event);
}

}  // namespace coustom::ui
