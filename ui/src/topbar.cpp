#include "topbar.hpp"
#include "design.hpp"
#include "icons.hpp"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QEasingCurve>
#include <QFile>
#include <QFileInfo>
#include <QFontMetrics>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLinearGradient>
#include <QPainter>
#include <QProcess>
#include <QScreen>
#include <QTimer>
#include <cmath>
#include <unistd.h>

namespace coustom::ui {

namespace {

constexpr int kIslandHeight = 28;
constexpr int kIslandRadius = 12;

class GlassIsland : public QFrame {
public:
    explicit GlassIsland(QWidget* parent = nullptr) : QFrame(parent) {
        setFixedHeight(kIslandHeight);
        setStyleSheet("background: transparent; border: none;");
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        design::paintGlassSurface(p, r, kIslandRadius, true,
                                  QColor(design::kAccent), QColor(design::kAccentAlt), 1.3, 0);
    }
};

class WorkspacePill : public QPushButton {
public:
    WorkspacePill(int index, const theme::Palette& pal)
        : QPushButton(QString::number(index + 1)), m_accent(pal.accent), m_fg(pal.fg), m_dim(pal.fgMuted) {
        setFixedSize(21, 19);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setToolTip(QStringLiteral("Workspace %1").arg(index + 1));
    }

    void setState(bool active, bool occupied) {
        if (m_active == active && m_occupied == occupied) return;
        m_active = active;
        m_occupied = occupied;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        if (m_active) {
            QColor bg(m_accent);
            bg.setAlpha(62);
            QColor bd(m_accent);
            bd.setAlpha(175);
            p.setBrush(bg);
            p.setPen(QPen(bd, 1.0));
            p.drawRoundedRect(r, 6, 6);
        } else if (underMouse()) {
            p.setBrush(QColor(255, 255, 255, 22));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(r, 6, 6);
        }

        QFont f = p.font();
        f.setPointSize(8);
        f.setBold(m_active);
        p.setFont(f);
        p.setPen(m_active ? QColor(m_fg) : QColor(m_dim));
        p.drawText(r.adjusted(0, 0, 0, m_occupied && !m_active ? -2 : 0), Qt::AlignCenter, text());

        if (m_occupied && !m_active) {
            QColor dot(m_accent);
            dot.setAlpha(190);
            p.setPen(Qt::NoPen);
            p.setBrush(dot);
            p.drawEllipse(QPointF(width() * 0.5, height() - 3.0), 1.6, 1.6);
        }
    }

private:
    QString m_accent;
    QString m_fg;
    QString m_dim;
    bool m_active = false;
    bool m_occupied = false;
};

}  // namespace

// ---------------------------------------------------------------------------
// DynamicPill (Smooth-inspired expanding central glass island)
// ---------------------------------------------------------------------------
DynamicPill::DynamicPill(const theme::Palette& pal, QWidget* parent)
    : QPushButton(parent), m_pal(pal) {
    setFixedHeight(kIslandHeight);
    setMinimumWidth(140);
    setMaximumWidth(180);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);

    m_waveTimer.setInterval(85);
    connect(&m_waveTimer, &QTimer::timeout, this, [this]() {
        m_wavePhase = (m_wavePhase + 1) % 360;
        update();
    });

    m_notifTimer.setSingleShot(true);
    m_notifTimer.setInterval(3500);
    connect(&m_notifTimer, &QTimer::timeout, this, [this]() {
        m_notifText.clear();
        refreshDisplay();
    });

    m_widthAnim.setDuration(190);
    m_widthAnim.setEasingCurve(QEasingCurve::OutCubic);
    connect(&m_widthAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant& val) {
        const int w = val.toInt();
        setMinimumWidth(w);
        setMaximumWidth(w);
        update();
    });
}

void DynamicPill::setClockText(const QString& text, const QString& tip) {
    m_clockText = text;
    setToolTip(tip);
    refreshDisplay();
}

void DynamicPill::setMediaState(bool playing, const QString& label) {
    m_mediaPlaying = playing;
    m_mediaLabel = label.trimmed();
    if (playing && !m_waveTimer.isActive()) m_waveTimer.start();
    else if (!playing && m_waveTimer.isActive()) m_waveTimer.stop();
    refreshDisplay();
}

void DynamicPill::setTimerRemaining(int seconds) {
    m_timerSecs = qMax(0, seconds);
    refreshDisplay();
}

void DynamicPill::flashNotification(const QString& summary) {
    const QString clean = summary.trimmed();
    if (clean.isEmpty()) return;
    m_notifText = clean.length() > 34 ? clean.left(31) + "…" : clean;
    m_notifTimer.start();
    refreshDisplay();
}

void DynamicPill::refreshDisplay() {
    QString target;
    if (!m_notifText.isEmpty()) {
        target = m_notifText;
    } else if (m_timerSecs > 0) {
        const int m = m_timerSecs / 60;
        const int s = m_timerSecs % 60;
        target = QStringLiteral("Focus  %1:%2").arg(m, 2, 10, QChar('0')).arg(s, 2, 10, QChar('0'));
    } else if (m_mediaPlaying && !m_mediaLabel.isEmpty()) {
        target = m_mediaLabel.length() > 28 ? m_mediaLabel.left(25) + "…" : m_mediaLabel;
    } else {
        target = m_clockText;
    }
    animateToText(target);
}

void DynamicPill::animateToText(const QString& text) {
    if (text == m_displayText) return;
    m_displayText = text;

    QFont f = font();
    f.setPointSize(qMax(9, m_pal.fontSize - 1));
    f.setBold(true);
    const QFontMetrics fm(f);
    const bool hasLeading = (!m_notifText.isEmpty() || m_timerSecs > 0 || m_mediaPlaying);
    const int desired = qBound(132, fm.horizontalAdvance(m_displayText) + (hasLeading ? 54 : 32), 360);

    if (width() != desired) {
        m_widthAnim.stop();
        m_widthAnim.setStartValue(qMax(120, width()));
        m_widthAnim.setEndValue(desired);
        m_widthAnim.start();
    }
    update();
}

void DynamicPill::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);

    const bool notif = !m_notifText.isEmpty();
    const bool timerOn = notif ? false : (m_timerSecs > 0);
    const bool mediaOn = (!notif && !timerOn && m_mediaPlaying);

    QLinearGradient bg(0, 0, 0, height());
    if (underMouse()) {
        bg.setColorAt(0.0, QColor(34, 46, 76, 240));
        bg.setColorAt(1.0, QColor(20, 26, 48, 236));
    } else if (notif) {
        bg.setColorAt(0.0, QColor(42, 32, 68, 238));
        bg.setColorAt(1.0, QColor(20, 18, 38, 232));
    } else {
        bg.setColorAt(0.0, QColor(22, 28, 48, 232));
        bg.setColorAt(1.0, QColor(12, 16, 30, 226));
    }
    p.setBrush(bg);

    QColor c1 = notif ? QColor(m_pal.accentAlt) : QColor(m_pal.accent);
    QColor c2 = timerOn ? QColor(m_pal.ok) : QColor(m_pal.accentAlt);
    c1.setAlpha(notif || timerOn || mediaOn || underMouse() ? 150 : 88);
    c2.setAlpha(notif || timerOn || mediaOn || underMouse() ? 130 : 72);
    QLinearGradient rim(0, 0, width(), 0);
    rim.setColorAt(0.0, c1);
    rim.setColorAt(1.0, c2);
    p.setPen(QPen(rim, (notif || timerOn || mediaOn) ? 1.2 : 1.0));
    p.drawRoundedRect(r, kIslandRadius, kIslandRadius);

    int textLeft = 14;
    if (mediaOn) {
        // Animated 4-bar equalizer indicator (active only while mpv is playing).
        p.setPen(Qt::NoPen);
        const qreal baseY = height() * 0.5 + 5.0;
        for (int i = 0; i < 4; ++i) {
            const double ang = (m_wavePhase * 0.35) + i * 1.1;
            const qreal h = 4.0 + 7.0 * (0.5 + 0.5 * std::sin(ang));
            p.setBrush(i % 2 == 0 ? QColor(m_pal.accent) : QColor(m_pal.accentAlt));
            p.drawRoundedRect(QRectF(14.0 + i * 4.5, baseY - h, 2.6, h), 1.2, 1.2);
        }
        textLeft = 36;
    } else if (timerOn) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(m_pal.ok));
        p.drawEllipse(QPointF(16.5, height() * 0.5), 3.6, 3.6);
        textLeft = 28;
    } else if (notif) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(m_pal.accentAlt));
        p.drawEllipse(QPointF(16.5, height() * 0.5), 3.6, 3.6);
        textLeft = 28;
    }

    QFont f = font();
    f.setPointSize(qMax(9, m_pal.fontSize - 1));
    f.setBold(true);
    p.setFont(f);
    p.setPen(QColor(m_pal.fg));
    const QRectF textRect = rect().adjusted(textLeft, 0, -14, 0);
    const QFontMetrics fm(f);
    p.drawText(textRect,
               (mediaOn || timerOn || notif) ? (Qt::AlignLeft | Qt::AlignVCenter) : Qt::AlignCenter,
               fm.elidedText(m_displayText, Qt::ElideRight, qRound(textRect.width())));
}

// ---------------------------------------------------------------------------
// TopBar (Floating Glass Islands)
// ---------------------------------------------------------------------------
TopBar::TopBar(ewmh::EwmhManager* ewmh, const theme::Palette& palette, QWidget* parent)
    : QWidget(parent), m_ewmh(ewmh), m_pal(palette) {
    setObjectName("CoustomTopBar");
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAttribute(Qt::WA_X11NetWmWindowTypeDock, true);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setFocusPolicy(Qt::NoFocus);
    m_barHeight = qMax(36, m_pal.topBarHeight + 8);
    setFixedHeight(m_barHeight);

    if (QScreen* s = QApplication::primaryScreen()) {
        connect(s, &QScreen::geometryChanged, this, [this]() { reposition(); });
    }
    if (auto* app = qobject_cast<QApplication*>(QApplication::instance())) {
        connect(app, &QApplication::primaryScreenChanged, this, [this]() { reposition(); });
    }

    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(10, 4, 10, 4);
    row->setSpacing(8);

    const QString pillStyle = QStringLiteral(
        "QPushButton {"
        "  background: transparent;"
        "  color: %1;"
        "  border: none;"
        "  border-radius: 7px;"
        "  padding: 2px 7px;"
        "  font-size: %2pt;"
        "}"
        "QPushButton:hover {"
        "  background: rgba(125, 207, 255, 42);"
        "}")
        .arg(m_pal.fg)
        .arg(qMax(9, m_pal.fontSize - 1));

    // --- Left Island: Brand + Workspaces + Active Window Title ---
    auto* leftIsland = new GlassIsland();
    auto* leftRow = new QHBoxLayout(leftIsland);
    leftRow->setContentsMargins(6, 0, 10, 0);
    leftRow->setSpacing(5);

    auto* brandBtn = new QPushButton(" Coustom");
    brandBtn->setIcon(icons::brandMark(14));
    brandBtn->setIconSize(QSize(14, 14));
    brandBtn->setCursor(Qt::PointingHandCursor);
    brandBtn->setStyleSheet(pillStyle + " QPushButton { font-weight: 700; letter-spacing: 0.2px; }");
    connect(brandBtn, &QPushButton::clicked, this, &TopBar::launcherRequested);
    leftRow->addWidget(brandBtn);

    auto* wsHost = new QWidget();
    wsHost->setStyleSheet("background: transparent;");
    m_wsLayout = new QHBoxLayout(wsHost);
    m_wsLayout->setContentsMargins(2, 0, 2, 0);
    m_wsLayout->setSpacing(2);
    leftRow->addWidget(wsHost);

    auto* ldiv = new QFrame();
    ldiv->setFixedSize(1, 13);
    ldiv->setStyleSheet("background: rgba(255, 255, 255, 28); border: none;");
    leftRow->addWidget(ldiv);

    m_titleLbl = new QLabel("Desktop");
    m_titleLbl->setStyleSheet(QStringLiteral("color: %1; font-size: %2pt; font-weight: 500; padding-left: 2px; background: transparent;")
                                  .arg(m_pal.fgMuted)
                                  .arg(qMax(9, m_pal.fontSize - 1)));
    leftRow->addWidget(m_titleLbl);
    row->addWidget(leftIsland);

    row->addStretch(1);

    // --- Center Island: Smooth-inspired Dynamic Pill ---
    m_pill = new DynamicPill(m_pal);
    connect(m_pill, &QPushButton::clicked, this, &TopBar::clockClicked);
    row->addWidget(m_pill);

    row->addStretch(1);

    // --- Right Micro-Island: Live CPU/RAM (/proc direct, zero subprocesses) ---
    m_statsIsland = new GlassIsland();
    auto* statsRow = new QHBoxLayout(m_statsIsland);
    statsRow->setContentsMargins(4, 0, 4, 0);
    m_statsBtn = new QPushButton("CPU --");
    m_statsBtn->setCursor(Qt::PointingHandCursor);
    m_statsBtn->setToolTip("Open System Monitor");
    m_statsBtn->setStyleSheet(pillStyle + " QPushButton { font-size: 8.5pt; color: " + m_pal.fgMuted + "; font-weight: 600; }");
    connect(m_statsBtn, &QPushButton::clicked, this, []() {
        if (QFileInfo::exists("/usr/local/bin/coustom-monitor"))
            QProcess::startDetached("/usr/local/bin/coustom-monitor", {});
    });
    statsRow->addWidget(m_statsBtn);
    row->addWidget(m_statsIsland);

    // --- Privacy Chips (strictly local /proc indicators; hidden when idle) ---
    m_micChip = new QLabel("● MIC");
    m_micChip->setToolTip("Microphone is currently active");
    m_micChip->setStyleSheet(
        "color: #0a0d16; background: #e0af68; border-radius: 9px; padding: 2px 7px; font-size: 7.5pt; font-weight: 700;");
    m_micChip->hide();
    row->addWidget(m_micChip);

    m_camChip = new QLabel("● CAM");
    m_camChip->setToolTip("Camera is currently active");
    m_camChip->setStyleSheet(
        "color: #0a0d16; background: #73daca; border-radius: 9px; padding: 2px 7px; font-size: 7.5pt; font-weight: 700;");
    m_camChip->hide();
    row->addWidget(m_camChip);

    // --- Right Status Island: Clipboard + Battery + Network + Volume + Control Center + Search ---
    auto* statusIsland = new GlassIsland();
    auto* capRow = new QHBoxLayout(statusIsland);
    capRow->setContentsMargins(5, 0, 5, 0);
    capRow->setSpacing(1);

    m_clipBtn = new QPushButton("Clip");
    m_clipBtn->setCursor(Qt::PointingHandCursor);
    m_clipBtn->setToolTip("Local Clipboard History (in-memory only, cleared on lock)");
    m_clipBtn->setStyleSheet(pillStyle + " QPushButton { font-size: 8.5pt; font-weight: 600; }");
    connect(m_clipBtn, &QPushButton::clicked, this, &TopBar::clipboardClicked);
    capRow->addWidget(m_clipBtn);

    m_batBtn = new QPushButton();
    m_batBtn->setEnabled(false);
    m_batBtn->setStyleSheet(pillStyle + " QPushButton:disabled { color: " + m_pal.fg + "; }");
    m_batBtn->hide();
    capRow->addWidget(m_batBtn);

    m_netBtn = new QPushButton("Offline");
    m_netBtn->setIcon(icons::wifi(QColor(m_pal.fg), false, true, 13));
    m_netBtn->setIconSize(QSize(13, 13));
    m_netBtn->setCursor(Qt::PointingHandCursor);
    m_netBtn->setStyleSheet(pillStyle);
    connect(m_netBtn, &QPushButton::clicked, this, &TopBar::networkClicked);
    capRow->addWidget(m_netBtn);

    m_volBtn = new QPushButton("--");
    m_volBtn->setIcon(icons::volume(QColor(m_pal.fg), 0, true, false, 13));
    m_volBtn->setIconSize(QSize(13, 13));
    m_volBtn->setCursor(Qt::PointingHandCursor);
    m_volBtn->setStyleSheet(pillStyle);
    connect(m_volBtn, &QPushButton::clicked, this, &TopBar::volumeClicked);
    capRow->addWidget(m_volBtn);

    m_ctrlBtn = new QPushButton();
    m_ctrlBtn->setIcon(icons::sliders(QColor(m_pal.fg), 13));
    m_ctrlBtn->setIconSize(QSize(13, 13));
    m_ctrlBtn->setToolTip("Control Center");
    m_ctrlBtn->setCursor(Qt::PointingHandCursor);
    m_ctrlBtn->setStyleSheet(pillStyle);
    connect(m_ctrlBtn, &QPushButton::clicked, this, &TopBar::controlCenterClicked);
    capRow->addWidget(m_ctrlBtn);

    row->addWidget(statusIsland);

    auto* searchBtn = new QPushButton();
    searchBtn->setIcon(icons::search(QColor(m_pal.accent), 14));
    searchBtn->setIconSize(QSize(14, 14));
    searchBtn->setFixedSize(kIslandHeight, kIslandHeight);
    searchBtn->setToolTip("Search applications (Alt+Space)");
    searchBtn->setCursor(Qt::PointingHandCursor);
    searchBtn->setStyleSheet(
        "QPushButton { background: rgba(125,207,255,28); border: 1px solid rgba(125,207,255,82); border-radius: 12px; }"
        "QPushButton:hover { background: rgba(125,207,255,60); }");
    connect(searchBtn, &QPushButton::clicked, this, &TopBar::launcherRequested);
    row->addWidget(searchBtn);

    m_hub = hub::load();
    applyHubConfig(m_hub);

    updateClock();
    m_clockTimer.setInterval(m_hub.clockSeconds ? 1000 : 10000);
    connect(&m_clockTimer, &QTimer::timeout, this, &TopBar::updateClock);
    m_clockTimer.start();

    sampleSysStats();
    samplePrivacyChips();
    m_statsTimer.setInterval(3000);
    connect(&m_statsTimer, &QTimer::timeout, this, [this]() {
        if (m_hub.showStats) sampleSysStats();
        if (m_hub.showPrivacyChips) samplePrivacyChips();
    });
    m_statsTimer.start();

    reposition();
}

void TopBar::paintEvent(QPaintEvent*) {
    if (m_ewmh && m_ewmh->isComposited()) return;  // Fully transparent around floating islands.
    QPainter p(this);
    p.fillRect(rect(), QColor(10, 13, 24));
}

void TopBar::applyDockHints(bool sendMessage) {
    if (!m_ewmh || !m_ewmh->isValid()) return;
    const quint64 wid = static_cast<quint64>(winId());
    if (!wid) return;
    if (!sendMessage) QGuiApplication::sync();
    m_ewmh->setWindowType(wid, "_NET_WM_WINDOW_TYPE_DOCK");
    m_ewmh->setAllDesktops(wid, sendMessage);
    m_ewmh->addWmStates(wid, {
        "_NET_WM_STATE_ABOVE",
        "_NET_WM_STATE_STICKY",
        "_NET_WM_STATE_SKIP_TASKBAR",
        "_NET_WM_STATE_SKIP_PAGER",
    }, sendMessage);
}

void TopBar::reposition() {
    if (QScreen* s = QApplication::primaryScreen()) {
        const QRect g = s->geometry();
        setGeometry(g.x(), g.y(), g.width(), m_barHeight);
        if (m_ewmh && m_ewmh->isValid() && winId()) {
            applyDockHints(true);
            m_ewmh->setStrut(static_cast<quint64>(winId()), m_barHeight, 0, g.x(), g.width());
        }
    }
    raise();
}

void TopBar::show() {
    applyDockHints(false);
    QWidget::show();
}

void TopBar::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    applyDockHints(false);
    QTimer::singleShot(0, this, [this]() { applyDockHints(true); });
    QTimer::singleShot(40, this, [this]() { reposition(); });
}

void TopBar::updateClock() {
    const QDateTime now = QDateTime::currentDateTime();
    const QString fmt = m_hub.clockSeconds ? QStringLiteral("ddd d MMM  ·  HH:mm:ss")
                                           : QStringLiteral("ddd d MMM  ·  HH:mm");
    m_pill->setClockText(now.toString(fmt), now.toString("dddd, d MMMM yyyy"));
}

void TopBar::applyHubConfig(const hub::HubConfig& cfg) {
    m_hub = cfg;
    if (m_statsIsland) m_statsIsland->setVisible(cfg.showStats);
    if (m_clipBtn) m_clipBtn->setVisible(cfg.showClipboard);
    if (!cfg.showPrivacyChips) {
        if (m_micChip) m_micChip->hide();
        if (m_camChip) m_camChip->hide();
    } else {
        samplePrivacyChips();
    }
    m_clockTimer.setInterval(cfg.clockSeconds ? 1000 : 10000);
    updateClock();
}

void TopBar::samplePrivacyChips() {
    if (!m_hub.showPrivacyChips) return;
    bool micActive = false;
    bool camActive = false;

    // Microphone: check ALSA capture subdevice status directly (zero subprocesses).
    static const bool kHasAsound = QFileInfo::exists("/proc/asound");
    if (kHasAsound) {
        QDir asound("/proc/asound");
        for (const QString& card : asound.entryList({"card*"}, QDir::Dirs)) {
            QDir cardDir(asound.filePath(card));
            for (const QString& pcm : cardDir.entryList({"pcm*c"}, QDir::Dirs)) {
                QDir pcmDir(cardDir.filePath(pcm));
                for (const QString& sub : pcmDir.entryList({"sub*"}, QDir::Dirs)) {
                    QFile st(pcmDir.filePath(sub + "/status"));
                    if (st.open(QIODevice::ReadOnly) && st.readAll().contains("state: RUNNING")) {
                        micActive = true;
                        break;
                    }
                }
                if (micActive) break;
            }
            if (micActive) break;
        }
    }

    // Camera: scan readable /proc/<pid>/fd symlinks pointing to /dev/video*.
    static const uint kSelfUid = static_cast<uint>(::getuid());
    QDir procDir("/proc");
    for (const QString& pid : procDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (pid.isEmpty() || !pid[0].isDigit()) continue;
        bool isNum = false;
        pid.toInt(&isNum);
        if (!isNum) continue;
        if (QFileInfo(procDir.filePath(pid)).ownerId() != kSelfUid) continue;
        QDir fdDir(procDir.filePath(pid + "/fd"));
        for (const QString& fd : fdDir.entryList(QDir::System | QDir::Files | QDir::NoDotAndDotDot)) {
            const QString target = QFileInfo(fdDir.filePath(fd)).symLinkTarget();
            if (target.startsWith("/dev/video")) {
                camActive = true;
                break;
            }
        }
        if (camActive) break;
    }

    if (m_micChip) m_micChip->setVisible(micActive);
    if (m_camChip) m_camChip->setVisible(camActive);
}

void TopBar::sampleSysStats() {
    quint64 total = 0, idle = 0;
    QFile sf("/proc/stat");
    if (sf.open(QIODevice::ReadOnly)) {
        const QStringList parts = QString::fromUtf8(sf.readLine()).simplified().split(' ');
        if (parts.size() >= 5 && parts[0] == "cpu") {
            for (int i = 1; i < parts.size(); ++i) total += parts[i].toULongLong();
            idle = parts[4].toULongLong() + (parts.size() > 5 ? parts[5].toULongLong() : 0);
        }
    }
    int cpuPct = 0;
    if (m_prevCpuTotal > 0 && total > m_prevCpuTotal) {
        const quint64 dt = total - m_prevCpuTotal;
        const quint64 di = idle >= m_prevCpuIdle ? idle - m_prevCpuIdle : 0;
        cpuPct = qBound(0, static_cast<int>(100.0 * (dt - di) / dt), 100);
    }
    m_prevCpuTotal = total;
    m_prevCpuIdle = idle;

    double usedGib = 0.0;
    QFile mf("/proc/meminfo");
    if (mf.open(QIODevice::ReadOnly)) {
        quint64 memTot = 0, memAvail = 0;
        bool gotTot = false, gotAvail = false;
        while (!mf.atEnd() && !(gotTot && gotAvail)) {
            const QByteArray ln = mf.readLine();
            if (ln.startsWith("MemTotal:")) {
                memTot = ln.mid(9).trimmed().split(' ')[0].toULongLong();
                gotTot = true;
            } else if (ln.startsWith("MemAvailable:")) {
                memAvail = ln.mid(13).trimmed().split(' ')[0].toULongLong();
                gotAvail = true;
            }
        }
        if (memTot > memAvail) usedGib = (memTot - memAvail) / (1024.0 * 1024.0);
    }
    m_statsBtn->setText(QStringLiteral("%1% · %2G").arg(cpuPct).arg(usedGib, 0, 'f', 1));
}

void TopBar::setActiveTitle(const QString& title) {
    const QString shown = title.trimmed().isEmpty() ? QStringLiteral("Desktop") : title.trimmed();
    m_titleLbl->setText(shown.length() > 30 ? shown.left(27) + "…" : shown);
}

void TopBar::updateWorkspaces(int count, int current, const QSet<int>& occupied) {
    if (!m_wsLayout) return;
    const int n = qBound(1, count, 12);
    if (m_wsBtns.size() != n) {
        while (QLayoutItem* item = m_wsLayout->takeAt(0)) {
            delete item->widget();
            delete item;
        }
        m_wsBtns.clear();
        m_wsBtns.reserve(n);
        for (int i = 0; i < n; ++i) {
            auto* pill = new WorkspacePill(i, m_pal);
            connect(pill, &QPushButton::clicked, this, [this, i]() { emit workspaceSelected(i); });
            m_wsLayout->addWidget(pill);
            m_wsBtns.push_back(pill);
        }
    }
    for (int i = 0; i < m_wsBtns.size(); ++i) {
        static_cast<WorkspacePill*>(m_wsBtns[i])->setState(i == current, occupied.contains(i));
    }
}

void TopBar::setMediaState(bool playing, const QString& label) {
    if (m_pill) m_pill->setMediaState(playing, label);
}

void TopBar::setTimerRemaining(int seconds) {
    if (m_pill) m_pill->setTimerRemaining(seconds);
}

void TopBar::flashNotification(const QString& summary) {
    if (m_pill) m_pill->flashNotification(summary);
}

void TopBar::setClipboardCount(int count) {
    if (!m_clipBtn) return;
    m_clipBtn->setText(count > 0 ? QStringLiteral("Clip·%1").arg(count) : QStringLiteral("Clip"));
}

void TopBar::updateStatus(const blood::StatusSnapshot& snap) {
    const QColor fg(m_pal.fg);
    if (!snap.network.available) {
        m_netBtn->setIcon(icons::wifi(fg, false, false, 13));
        m_netBtn->setText("N/A");
    } else if (snap.network.connected && snap.network.connType == "ethernet") {
        m_netBtn->setIcon(icons::ethernet(fg, 13));
        m_netBtn->setText("LAN");
    } else if (snap.network.connected) {
        m_netBtn->setIcon(icons::wifi(QColor("#73daca"), true, true, 13));
        m_netBtn->setText(snap.network.connection.isEmpty() ? "Online" : snap.network.connection.left(14));
    } else {
        m_netBtn->setIcon(icons::wifi(fg, false, true, 13));
        m_netBtn->setText("Offline");
    }
    m_netBtn->setToolTip(snap.network.detail);

    m_volBtn->setIcon(icons::volume(fg, snap.volume.percent, snap.volume.muted, snap.volume.available, 13));
    if (!snap.volume.available) m_volBtn->setText("--");
    else if (snap.volume.muted) m_volBtn->setText("Muted");
    else m_volBtn->setText(QStringLiteral("%1%").arg(snap.volume.percent));
    m_volBtn->setToolTip(snap.volume.available
                             ? QStringLiteral("Volume: %1% (%2)").arg(snap.volume.percent).arg(snap.volume.control)
                             : snap.volume.detail);

    if (snap.battery.present) {
        m_batBtn->setIcon(icons::battery(fg, snap.battery.percent, snap.battery.charging, 15));
        m_batBtn->setText(QStringLiteral("%1%").arg(snap.battery.percent));
        m_batBtn->setToolTip(QStringLiteral("Battery: %1% (%2)").arg(snap.battery.percent).arg(snap.battery.status));
        m_batBtn->show();
    } else {
        m_batBtn->hide();
    }
}

}  // namespace coustom::ui
