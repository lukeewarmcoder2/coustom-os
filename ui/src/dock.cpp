#include "dock.hpp"
#include "design.hpp"
#include "icons.hpp"

#include <QApplication>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLinearGradient>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QScreen>
#include <QTimer>
#include <QVBoxLayout>

namespace coustom::ui {

namespace {
constexpr int kShadowPad = 10;
}

DockBar::DockBar(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent)
    : QWidget(parent), m_ewmh(ewmh), m_pal(palette) {
    setObjectName("CoustomDock");
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_X11NetWmWindowTypeDock, true);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setFocusPolicy(Qt::NoFocus);
    setFixedHeight(m_pal.dockHeight + kShadowPad + 8);

    if (QScreen* s = QApplication::primaryScreen()) {
        connect(s, &QScreen::geometryChanged, this, [this]() { reposition(); });
    }

    m_rootLayout = new QHBoxLayout(this);
    m_rootLayout->setContentsMargins(kShadowPad + 14, kShadowPad + 4, kShadowPad + 14, kShadowPad + 2);
    m_rootLayout->setSpacing(6);

    // Launcher grid button
    m_rootLayout->addWidget(makePinnedButton(
        icons::launcherGrid(QColor(m_pal.fg), 28), "Applications",
        [this]() { emit launcherClicked(); }, 28), 0, Qt::AlignVCenter);

    // Pinned handcrafted OS icons (prefer native C++20/Qt6 apps, fall back to Python DE)
    m_rootLayout->addWidget(makePinnedButton(icons::terminal(34), "Terminal", []() {
        QProcess::startDetached("lxterminal", {});
    }), 0, Qt::AlignVCenter);
    m_rootLayout->addWidget(makePinnedButton(icons::files(34), "Files", []() {
        if (QFileInfo::exists("/usr/local/bin/coustom-files"))
            QProcess::startDetached("/usr/local/bin/coustom-files", {});
        else
            QProcess::startDetached("python3", {"/opt/coustom-os/de/filemanager.py"});
    }), 0, Qt::AlignVCenter);
    m_rootLayout->addWidget(makePinnedButton(icons::browser(34), "Browser", []() {
        QProcess::startDetached("falkon", {});
    }), 0, Qt::AlignVCenter);
    m_rootLayout->addWidget(makePinnedButton(icons::settings(34), "Settings", []() {
        if (QFileInfo::exists("/usr/local/bin/coustom-settings"))
            QProcess::startDetached("/usr/local/bin/coustom-settings", {});
        else
            QProcess::startDetached("python3", {"/opt/coustom-os/de/settings.py"});
    }), 0, Qt::AlignVCenter);

    m_sep = new QFrame();
    m_sep->setFixedSize(1, 30);
    m_sep->setStyleSheet("background: rgba(255, 255, 255, 38); border: none;");
    m_sep->hide();
    m_rootLayout->addWidget(m_sep, 0, Qt::AlignVCenter);

    auto* winHost = new QWidget();
    m_windowsLayout = new QHBoxLayout(winHost);
    m_windowsLayout->setContentsMargins(0, 0, 0, 0);
    m_windowsLayout->setSpacing(6);
    m_rootLayout->addWidget(winHost, 0, Qt::AlignVCenter);

    auto* rightSep = new QFrame();
    rightSep->setFixedSize(1, 24);
    rightSep->setStyleSheet("background: rgba(255, 255, 255, 28); border: none;");
    m_rootLayout->addWidget(rightSep, 0, Qt::AlignVCenter);

    m_rootLayout->addWidget(makePinnedButton(
        icons::lock(QColor(m_pal.fgMuted), 18), "Lock Screen",
        [this]() { emit lockClicked(); }, 18), 0, Qt::AlignVCenter);

    reposition();
}

QWidget* DockBar::makePinnedButton(const QIcon& icon, const QString& tip,
                                   const std::function<void()>& onClick, int iconPx) {
    auto* btn = new QPushButton();
    btn->setIcon(icon);
    btn->setIconSize(QSize(iconPx, iconPx));
    btn->setFixedSize(44, 44);
    btn->setToolTip(tip);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setStyleSheet(
        "QPushButton {"
        "  background: transparent;"
        "  border: 1px solid transparent;"
        "  border-radius: 13px;"
        "}"
        "QPushButton:hover {"
        "  background: rgba(255, 255, 255, 24);"
        "  border: 1px solid rgba(125, 207, 255, 90);"
        "}");
    connect(btn, &QPushButton::clicked, this, onClick);
    return btn;
}

void DockBar::setWindows(const QVector<ewmh::WindowInfo>& windows) {
    while (QLayoutItem* item = m_windowsLayout->takeAt(0)) {
        if (QWidget* w = item->widget()) w->deleteLater();
        delete item;
    }

    m_sep->setVisible(!windows.isEmpty());
    for (const auto& w : windows) {
        auto* cell = new QWidget();
        auto* v = new QVBoxLayout(cell);
        v->setContentsMargins(0, 2, 0, 0);
        v->setSpacing(3);

        const QString label = w.title.length() > 16 ? w.title.left(14) + "…" : w.title;
        auto* btn = new QPushButton(" " + label);
        btn->setIcon(icons::appIcon(w.title, "", "", 22));
        btn->setIconSize(QSize(20, 20));
        btn->setFixedHeight(36);
        btn->setMaximumWidth(168);
        btn->setToolTip(w.title);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setStyleSheet(QStringLiteral(
            "QPushButton {"
            "  background: %1;"
            "  color: %2;"
            "  border: 1px solid %3;"
            "  border-radius: 11px;"
            "  padding: 0 11px 0 7px;"
            "  font-size: 9pt;"
            "  font-weight: %4;"
            "}"
            "QPushButton:hover {"
            "  background: rgba(125, 207, 255, 58);"
            "  border-color: rgba(125, 207, 255, 130);"
            "}")
            .arg(w.active ? "rgba(125, 207, 255, 48)" : "rgba(255, 255, 255, 14)")
            .arg(m_pal.fg)
            .arg(w.active ? "rgba(125, 207, 255, 125)" : "rgba(255, 255, 255, 20)")
            .arg(w.active ? "600" : "400"));
        const quint64 wid = w.id;
        connect(btn, &QPushButton::clicked, this, [this, wid]() { emit windowActivated(wid); });
        v->addWidget(btn);

        auto* dotRow = new QHBoxLayout();
        dotRow->setContentsMargins(0, 0, 0, 0);
        dotRow->addStretch(1);
        auto* dot = new QFrame();
        dot->setFixedSize(w.active ? 18 : 5, 3);
        dot->setStyleSheet(w.active
            ? "background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #7dcfff, stop:1 #bb9af7); border-radius: 2px; border: none;"
            : "background: rgba(200, 210, 240, 110); border-radius: 2px; border: none;");
        dotRow->addWidget(dot);
        dotRow->addStretch(1);
        v->addLayout(dotRow);

        m_windowsLayout->addWidget(cell, 0, Qt::AlignVCenter);
    }

    reposition();
}

void DockBar::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const bool comp = m_ewmh && m_ewmh->isComposited();
    const qreal pad = comp ? kShadowPad : 0.0;
    const QRectF pill = comp
        ? QRectF(rect()).adjusted(pad, pad, -pad, -2.0)
        : QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);

    if (comp) {
        // Layered ambient shadow halo (floating macOS depth) — only when composited.
        for (int i = 4; i >= 1; --i) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(2, 4, 10, 16 + (4 - i) * 10));
            p.drawRoundedRect(pill.adjusted(-i * 1.8, -i * 0.8 + 2.0, i * 1.8, i * 1.6),
                              20 + i * 1.5, 20 + i * 1.5);
        }
    }

    // Multi-stop dark glass body.
    QLinearGradient glass(0, pill.top(), 0, pill.bottom());
    glass.setColorAt(0.0, QColor(28, 34, 56, comp ? 226 : 255));
    glass.setColorAt(0.45, QColor(17, 21, 36, comp ? 224 : 255));
    glass.setColorAt(1.0, QColor(12, 15, 27, comp ? 236 : 255));
    p.setBrush(glass);

    // Gradient glass rim (Garuda cyan -> neutral -> violet).
    QLinearGradient rim(pill.left(), pill.top(), pill.right(), pill.bottom());
    rim.setColorAt(0.0, QColor(125, 207, 255, comp ? 130 : 170));
    rim.setColorAt(0.5, QColor(255, 255, 255, comp ? 58 : 72));
    rim.setColorAt(1.0, QColor(187, 154, 247, comp ? 130 : 170));
    p.setPen(QPen(rim, comp ? 1.1 : 1.5));
    p.drawRoundedRect(pill, 20, 20);

    // Crisp inner top specular highlight line.
    p.setPen(QPen(QColor(255, 255, 255, 55), 0.9));
    p.drawLine(QPointF(pill.left() + 20, pill.top() + 1.2),
               QPointF(pill.right() - 20, pill.top() + 1.2));
}

void DockBar::applyDockHints(bool sendMessage) {
    if (!m_ewmh || !m_ewmh->isValid()) return;
    const quint64 wid = static_cast<quint64>(winId());
    if (!wid) return;
    if (!sendMessage) QGuiApplication::sync();
    m_ewmh->setWindowType(wid, "_NET_WM_WINDOW_TYPE_DOCK");
    m_ewmh->addWmStates(wid, {
        "_NET_WM_STATE_ABOVE",
        "_NET_WM_STATE_STICKY",
        "_NET_WM_STATE_SKIP_TASKBAR",
        "_NET_WM_STATE_SKIP_PAGER",
    }, sendMessage);
}

void DockBar::reposition() {
    const bool comp = m_ewmh && m_ewmh->isComposited();
    const int pad = comp ? kShadowPad : 0;
    if (m_rootLayout) {
        m_rootLayout->setContentsMargins(pad + 14, pad + (comp ? 4 : 6), pad + 14, pad + (comp ? 2 : 6));
        m_rootLayout->activate();
    }
    const int targetW = qMax(sizeHint().width(), minimumSizeHint().width());
    const int targetH = m_pal.dockHeight + (comp ? (kShadowPad + 8) : 0);
    setFixedHeight(targetH);
    resize(targetW, targetH);
    if (comp) {
        clearMask();
    } else {
        setMask(design::roundedRectMask(QRect(0, 0, targetW, targetH), 20));
    }
    if (QScreen* s = QApplication::primaryScreen()) {
        const QRect g = s->geometry();
        const int x = g.x() + (g.width() - targetW) / 2;
        const int y = g.y() + g.height() - targetH - m_pal.dockMargin;
        setGeometry(x, y, targetW, targetH);
        if (m_ewmh && m_ewmh->isValid() && winId()) {
            applyDockHints(true);
            m_ewmh->setStrut(static_cast<quint64>(winId()), 0, m_pal.dockHeight + m_pal.dockMargin, g.x(), g.width());
        }
    }
    raise();
}

void DockBar::show() {
    applyDockHints(false);
    QWidget::show();
}

void DockBar::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    applyDockHints(false);
    QTimer::singleShot(0, this, [this]() { applyDockHints(true); });
    QTimer::singleShot(40, this, [this]() { reposition(); });
}

}  // namespace coustom::ui
