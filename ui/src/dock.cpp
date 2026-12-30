#include "dock.hpp"
#include "icons.hpp"

#include <QApplication>
#include <QGuiApplication>
#include <QPainter>
#include <QLinearGradient>
#include <QProcess>
#include <QPushButton>
#include <QScreen>
#include <QTimer>
#include <QVBoxLayout>

namespace coustom::ui {

DockBar::DockBar(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent)
    : QWidget(parent), m_ewmh(ewmh), m_pal(palette) {
    setObjectName("CoustomDock");
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_X11NetWmWindowTypeDock, true);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setFocusPolicy(Qt::NoFocus);
    setFixedHeight(m_pal.dockHeight);

    if (QScreen* s = QApplication::primaryScreen()) {
        connect(s, &QScreen::geometryChanged, this, [this]() { reposition(); });
    }

    m_rootLayout = new QHBoxLayout(this);
    m_rootLayout->setContentsMargins(12, 6, 12, 6);
    m_rootLayout->setSpacing(6);

    // Launcher grid button
    m_rootLayout->addWidget(makePinnedButton(
        icons::launcherGrid(QColor(m_pal.fg), 24),
        "Applications",
        [this]() { emit launcherClicked(); }));

    // Quick pinned apps
    m_rootLayout->addWidget(makePinnedButton(icons::terminal(28), "Terminal", []() {
        QProcess::startDetached("lxterminal", {});
    }));
    m_rootLayout->addWidget(makePinnedButton(icons::files(28), "Files", []() {
        QProcess::startDetached("python3", {"/opt/coustom-os/de/filemanager.py"});
    }));
    m_rootLayout->addWidget(makePinnedButton(icons::settings(28), "Settings", []() {
        QProcess::startDetached("python3", {"/opt/coustom-os/de/settings.py"});
    }));

    m_sep = new QFrame();
    m_sep->setFixedSize(1, 28);
    m_sep->setStyleSheet("background: rgba(255, 255, 255, 36); border: none;");
    m_sep->hide();
    m_rootLayout->addWidget(m_sep);

    auto* winHost = new QWidget();
    m_windowsLayout = new QHBoxLayout(winHost);
    m_windowsLayout->setContentsMargins(0, 0, 0, 0);
    m_windowsLayout->setSpacing(5);
    m_rootLayout->addWidget(winHost);

    reposition();
}

QWidget* DockBar::makePinnedButton(const QIcon& icon, const QString& tip,
                                   const std::function<void()>& onClick) {
    auto* btn = new QPushButton();
    btn->setIcon(icon);
    btn->setIconSize(QSize(28, 28));
    btn->setFixedSize(42, 42);
    btn->setToolTip(tip);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setStyleSheet(
        "QPushButton {"
        "  background: transparent;"
        "  border: none;"
        "  border-radius: 12px;"
        "}"
        "QPushButton:hover {"
        "  background: rgba(125, 207, 255, 40);"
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
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(2);

        const QString label = w.title.length() > 16 ? w.title.left(14) + "…" : w.title;
        auto* btn = new QPushButton(label);
        btn->setIcon(icons::appBadge(w.title, "", 20));
        btn->setIconSize(QSize(18, 18));
        btn->setFixedHeight(34);
        btn->setMaximumWidth(160);
        btn->setToolTip(w.title);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setStyleSheet(QStringLiteral(
            "QPushButton {"
            "  background: %1;"
            "  color: %2;"
            "  border: 1px solid %3;"
            "  border-radius: 10px;"
            "  padding: 0 10px 0 6px;"
            "  font-size: 9pt;"
            "}"
            "QPushButton:hover {"
            "  background: rgba(125, 207, 255, 52);"
            "}")
            .arg(w.active ? "rgba(125, 207, 255, 48)" : "rgba(255, 255, 255, 16)")
            .arg(m_pal.fg)
            .arg(w.active ? "rgba(125, 207, 255, 110)" : "rgba(255, 255, 255, 18)"));
        const quint64 wid = w.id;
        connect(btn, &QPushButton::clicked, this, [this, wid]() { emit windowActivated(wid); });
        v->addWidget(btn);

        // macOS-style glowing dot under running/active window.
        auto* dotRow = new QHBoxLayout();
        dotRow->setContentsMargins(0, 0, 0, 0);
        dotRow->addStretch(1);
        auto* dot = new QFrame();
        dot->setFixedSize(w.active ? 14 : 5, 4);
        dot->setStyleSheet(QStringLiteral("background: %1; border-radius: 2px; border: none;")
                               .arg(w.active ? m_pal.accent : m_pal.fgDim));
        dotRow->addWidget(dot);
        dotRow->addStretch(1);
        v->addLayout(dotRow);

        m_windowsLayout->addWidget(cell);
    }

    reposition();
}

void DockBar::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    p.setBrush(QColor(18, 22, 36, 218));
    QLinearGradient border(0, 0, width(), height());
    border.setColorAt(0.0, QColor(125, 207, 255, 90));
    border.setColorAt(0.5, QColor(255, 255, 255, 40));
    border.setColorAt(1.0, QColor(187, 154, 247, 90));
    p.setPen(QPen(border, 1.0));
    p.drawRoundedRect(r, m_pal.radiusLg, m_pal.radiusLg);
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
    if (m_rootLayout) m_rootLayout->activate();
    const int targetW = qMax(sizeHint().width(), minimumSizeHint().width());
    const int targetH = m_pal.dockHeight;
    resize(targetW, targetH);
    if (QScreen* s = QApplication::primaryScreen()) {
        const QRect g = s->geometry();
        const int x = g.x() + (g.width() - targetW) / 2;
        const int y = g.y() + g.height() - targetH - m_pal.dockMargin;
        setGeometry(x, y, targetW, targetH);
        if (m_ewmh && m_ewmh->isValid() && winId()) {
            applyDockHints(true);
            m_ewmh->setStrut(static_cast<quint64>(winId()), 0, height() + m_pal.dockMargin, g.x(), g.width());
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
