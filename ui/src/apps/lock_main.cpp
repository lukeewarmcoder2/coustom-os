#include "../blood.hpp"
#include "../design.hpp"
#include "../hub.hpp"
#include "../icons.hpp"

#include <QApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLinearGradient>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QProcess>
#include <QPushButton>
#include <QRadialGradient>
#include <QScreen>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <csignal>
#include <cstdint>
#include <unistd.h>
#include <pwd.h>

using namespace coustom;

namespace {

QString currentUsername() {
    if (struct passwd* pw = getpwuid(getuid()); pw && pw->pw_name) {
        return QString::fromLocal8Bit(pw->pw_name);
    }
    const QByteArray env = qgetenv("USER");
    return env.isEmpty() ? QStringLiteral("coustom") : QString::fromLocal8Bit(env);
}

QIcon eyeIcon(bool open, const QColor& fg, int size = 16) {
    QPixmap pm(size * 2, size * 2);
    pm.fill(Qt::transparent);
    pm.setDevicePixelRatio(2.0);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(fg, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    QPainterPath eye;
    eye.moveTo(1.8, size * 0.5);
    eye.quadTo(size * 0.5, 2.2, size - 1.8, size * 0.5);
    eye.quadTo(size * 0.5, size - 2.2, 1.8, size * 0.5);
    p.drawPath(eye);
    p.setBrush(fg);
    p.drawEllipse(QPointF(size * 0.5, size * 0.5), 2.1, 2.1);
    if (!open) {
        p.setPen(QPen(fg, 1.5, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(2.5, size - 2.5), QPointF(size - 2.5, 2.5));
    }
    return QIcon(pm);
}

// Frameless bypass-WM fullscreen backdrop shared across every monitor.
class LockOverlay : public QWidget {
public:
    LockOverlay(const QRect& geo, const QString& wpPath, const QString& bgHex)
        : m_bgHex(bgHex) {
        setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint
                       | Qt::BypassWindowManagerHint);
        setGeometry(geo);
        if (!wpPath.isEmpty() && QFileInfo::exists(wpPath)) {
            QPixmap raw(wpPath);
            if (!raw.isNull()) {
                m_bg = raw.scaled(size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            }
        }
    }

    void allowClose() { m_allowClose = true; }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        if (!m_bg.isNull()) {
            p.drawPixmap(0, 0, m_bg, qMax(0, (m_bg.width() - width()) / 2),
                         qMax(0, (m_bg.height() - height()) / 2), width(), height());
            p.fillRect(rect(), QColor(8, 10, 18, 165));
        } else {
            // Serene midnight twilight + aurora glow + subtle starfield
            QLinearGradient sky(0, 0, 0, height());
            sky.setColorAt(0.0, QColor("#04060d"));
            sky.setColorAt(0.55, QColor("#0d152a"));
            sky.setColorAt(1.0, QColor("#070912"));
            p.fillRect(rect(), sky);

            QRadialGradient g1(width() * 0.62, height() * 0.42, width() * 0.46);
            g1.setColorAt(0.0, QColor(42, 195, 222, 68));
            g1.setColorAt(0.45, QColor(122, 102, 210, 34));
            g1.setColorAt(1.0, QColor(10, 13, 22, 0));
            p.fillRect(rect(), g1);

            QRadialGradient g2(width() * 0.30, height() * 0.60, width() * 0.34);
            g2.setColorAt(0.0, QColor(192, 163, 249, 44));
            g2.setColorAt(1.0, QColor(10, 13, 22, 0));
            p.fillRect(rect(), g2);

            uint32_t rng = 0x10C45C2u;
            p.setPen(Qt::NoPen);
            for (int i = 0; i < 95; ++i) {
                rng = rng * 1664525u + 1013904223u;
                const qreal sx = ((rng >> 8) / double(1u << 24)) * width();
                rng = rng * 1664525u + 1013904223u;
                const qreal sy = ((rng >> 8) / double(1u << 24)) * height() * 0.78;
                const qreal r = 0.6 + (i % 3) * 0.45;
                p.setBrush(QColor(232, 236, 248, 55 + (i % 5) * 32));
                p.drawEllipse(QPointF(sx, sy), r, r);
            }
        }
    }

    void closeEvent(QCloseEvent* ev) override {
        if (m_allowClose) ev->accept();
        else ev->ignore();
    }

private:
    QString m_bgHex;
    QPixmap m_bg;
    bool m_allowClose = false;
};

class LockController : public QObject {
public:
    LockController() : m_user(currentUsername()) {
        blood::BloodClient client;
        m_cfg = client.loadConfig();
    }

    void start() {
        const auto screens = QApplication::screens();
        QScreen* primary = QApplication::primaryScreen();
        const QRect pGeo = primary ? primary->geometry() : QRect(0, 0, 1280, 720);

        for (QScreen* s : screens) {
            if (s == primary) continue;
            auto* ov = new LockOverlay(s->geometry(), m_cfg.wallpaper, m_cfg.desktopBg);
            ov->showFullScreen();
            ov->raise();
            m_extras.push_back(ov);
        }

        m_primary = new LockOverlay(pGeo, m_cfg.wallpaper, m_cfg.desktopBg);
        m_primary->setStyleSheet(design::appStyleSheet(m_cfg.accent));

        auto* outer = new QVBoxLayout(m_primary);
        outer->setContentsMargins(32, 48, 32, 48);
        outer->addStretch(1);

        // Editorial clock above card (Infinity Hub styles: minimal | stacked | side)
        const hub::HubConfig hcfg = hub::load();
        m_clockStyle = hcfg.lockClockStyle;
        m_clockSeconds = hcfg.clockSeconds;

        m_clockLbl = new QLabel();
        m_dateLbl = new QLabel();
        if (m_clockStyle == "stacked") {
            m_clockLbl->setAlignment(Qt::AlignCenter);
            m_clockLbl->setStyleSheet("color: rgba(235,240,255,245); font-size: 74px; font-weight: 700; line-height: 0.9; background: transparent;");
            m_dateLbl->setAlignment(Qt::AlignCenter);
            m_dateLbl->setStyleSheet("color: rgba(186,198,232,215); font-size: 15px; font-weight: 500; background: transparent; margin-bottom: 24px;");
            outer->addWidget(m_clockLbl);
            outer->addWidget(m_dateLbl);
        } else if (m_clockStyle == "side") {
            auto* row = new QHBoxLayout();
            row->setContentsMargins(48, 0, 48, 28);
            m_clockLbl->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
            m_clockLbl->setStyleSheet("color: rgba(235,240,255,240); font-size: 64px; font-weight: 600; background: transparent;");
            m_dateLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_dateLbl->setStyleSheet("color: rgba(186,198,232,215); font-size: 16px; font-weight: 500; background: rgba(255,255,255,14); border: 1px solid rgba(255,255,255,22); border-radius: 12px; padding: 8px 14px;");
            row->addWidget(m_clockLbl);
            row->addStretch(1);
            row->addWidget(m_dateLbl);
            outer->addLayout(row);
        } else {
            m_clockLbl->setAlignment(Qt::AlignCenter);
            m_clockLbl->setStyleSheet("color: rgba(235,240,255,240); font-size: 82px; font-weight: 300; letter-spacing: -2px; background: transparent;");
            m_dateLbl->setAlignment(Qt::AlignCenter);
            m_dateLbl->setStyleSheet("color: rgba(186,198,232,210); font-size: 16px; font-weight: 500; background: transparent; margin-bottom: 28px;");
            outer->addWidget(m_clockLbl);
            outer->addWidget(m_dateLbl);
        }

        // Center unlock GlassCard
        auto* cardRow = new QHBoxLayout();
        cardRow->addStretch(1);
        auto* card = new design::GlassCard(22);
        card->setFixedWidth(360);
        auto* cLay = new QVBoxLayout(card);
        cLay->setContentsMargins(30, 30, 30, 26);
        cLay->setSpacing(12);

        auto* emblem = new QLabel();
        emblem->setAlignment(Qt::AlignCenter);
        emblem->setPixmap(icons::brandMark(44).pixmap(44, 44));
        emblem->setStyleSheet("background: transparent;");
        cLay->addWidget(emblem);

        auto* userLbl = new QLabel(m_user);
        userLbl->setAlignment(Qt::AlignCenter);
        userLbl->setStyleSheet("color: #e8ecf8; font-size: 20px; font-weight: 700; background: transparent;");
        cLay->addWidget(userLbl);

        auto* hintLbl = new QLabel("Session locked · Enter password");
        hintLbl->setAlignment(Qt::AlignCenter);
        hintLbl->setStyleSheet("color: #8b95b8; font-size: 12px; background: transparent;");
        cLay->addWidget(hintLbl);
        cLay->addSpacing(4);

        m_pwEdit = new QLineEdit();
        m_pwEdit->setPlaceholderText("Password");
        m_pwEdit->setEchoMode(QLineEdit::Password);
        m_pwEdit->setFixedHeight(42);
        m_pwEdit->setStyleSheet("font-size: 14px; padding: 0 12px; border-radius: 10px;");
        QAction* eye = m_pwEdit->addAction(eyeIcon(false, QColor(design::kFgMuted)), QLineEdit::TrailingPosition);
        eye->setToolTip("Show password");
        QObject::connect(eye, &QAction::triggered, this, [this, eye]() {
            const bool show = (m_pwEdit->echoMode() == QLineEdit::Password);
            m_pwEdit->setEchoMode(show ? QLineEdit::Normal : QLineEdit::Password);
            eye->setIcon(eyeIcon(show, QColor(show ? design::kAccent : design::kFgMuted)));
        });
        QObject::connect(m_pwEdit, &QLineEdit::returnPressed, this, [this]() { submit(); });
        m_pwEdit->installEventFilter(this);
        cLay->addWidget(m_pwEdit);

        m_unlockBtn = new QPushButton("Unlock");
        m_unlockBtn->setObjectName("Primary");
        m_unlockBtn->setFixedHeight(40);
        m_unlockBtn->setCursor(Qt::PointingHandCursor);
        m_unlockBtn->setStyleSheet("font-size: 14px; border-radius: 10px;");
        QObject::connect(m_unlockBtn, &QPushButton::clicked, this, [this]() { submit(); });
        cLay->addWidget(m_unlockBtn);

        m_statusLbl = new QLabel("");
        m_statusLbl->setAlignment(Qt::AlignCenter);
        m_statusLbl->setWordWrap(true);
        m_statusLbl->setStyleSheet("color: #f7768e; font-size: 12px; background: transparent;");
        cLay->addWidget(m_statusLbl);

        cardRow->addWidget(card);
        cardRow->addStretch(1);
        outer->addLayout(cardRow);
        outer->addStretch(2);

        m_primary->installEventFilter(this);
        m_primary->showFullScreen();
        m_primary->raise();
        m_primary->activateWindow();
        m_pwEdit->setFocus(Qt::ActiveWindowFocusReason);

        updateClock();
        m_clockTimer.setInterval(m_clockSeconds ? 1000 : 10000);
        QObject::connect(&m_clockTimer, &QTimer::timeout, this, [this]() { updateClock(); });
        m_clockTimer.start();

        m_guardTimer.setInterval(500);
        QObject::connect(&m_guardTimer, &QTimer::timeout, this, [this]() { enforceTopmost(); });
        m_guardTimer.start();
    }

    bool eventFilter(QObject*, QEvent* ev) override {
        if (ev->type() == QEvent::KeyPress) {
            auto* ke = static_cast<QKeyEvent*>(ev);
            if (ke->key() == Qt::Key_Escape) {
                m_pwEdit->clear();
                m_statusLbl->clear();
                return true;
            }
            if ((ke->modifiers() & Qt::AltModifier) &&
                (ke->key() == Qt::Key_F4 || ke->key() == Qt::Key_Tab)) {
                return true;
            }
        }
        return false;
    }

    void grabPreview(const QString& path) {
        if (m_primary) m_primary->grab().save(path);
    }

private:
    void updateClock() {
        const QDateTime now = QDateTime::currentDateTime();
        if (m_clockStyle == "stacked") {
            m_clockLbl->setText(m_clockSeconds ? now.toString("HH\nmm\nss") : now.toString("HH\nmm"));
        } else {
            m_clockLbl->setText(now.toString(m_clockSeconds ? "HH:mm:ss" : "HH:mm"));
        }
        m_dateLbl->setText(now.toString("dddd  ·  d MMMM yyyy"));
    }

    void enforceTopmost() {
        for (auto* ov : m_extras) ov->raise();
        if (m_primary) {
            m_primary->raise();
            m_primary->activateWindow();
            if (m_pwEdit->isEnabled() && !m_pwEdit->hasFocus()) {
                m_pwEdit->setFocus(Qt::ActiveWindowFocusReason);
            }
        }
    }

    void submit() {
        if (m_authProc) return;
        const QString pw = m_pwEdit->text();
        if (pw.isEmpty()) {
            m_statusLbl->setStyleSheet("color: #f7768e; font-size: 12px; background: transparent;");
            m_statusLbl->setText("Enter your password.");
            return;
        }
        m_pwEdit->setEnabled(false);
        m_unlockBtn->setEnabled(false);
        m_statusLbl->setStyleSheet("color: #8b95b8; font-size: 12px; background: transparent;");
        m_statusLbl->setText("Checking password…");

        // Delegate PAM verification to the isolated, live-verified Python helper over stdin
        // (password never appears in argv, env, disk, or logs).
        m_authProc = new QProcess(this);
        QObject::connect(m_authProc, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) {
            const QString err = QString::fromUtf8(m_authProc->readAllStandardError()).trimmed();
            m_authProc->deleteLater();
            m_authProc = nullptr;
            if (code == 0) {
                for (auto* ov : m_extras) { ov->allowClose(); ov->close(); }
                if (m_primary) { m_primary->allowClose(); m_primary->close(); }
                QApplication::quit();
                return;
            }
            m_pwEdit->setEnabled(true);
            m_unlockBtn->setEnabled(true);
            m_pwEdit->clear();
            m_statusLbl->setStyleSheet("color: #f7768e; font-size: 12px; background: transparent;");
            m_statusLbl->setText(err.isEmpty() ? "Incorrect password." : err);
            m_pwEdit->setFocus(Qt::ActiveWindowFocusReason);
        });
        m_authProc->start("python3", {"/opt/coustom-os/de/lockscreen.py", "--check-stdin"});
        if (!m_authProc->waitForStarted(2000)) {
            m_authProc->deleteLater();
            m_authProc = nullptr;
            m_pwEdit->setEnabled(true);
            m_unlockBtn->setEnabled(true);
            m_statusLbl->setStyleSheet("color: #f7768e; font-size: 12px; background: transparent;");
            m_statusLbl->setText("Authentication helper unavailable.");
            return;
        }
        m_authProc->write((pw + "\n").toUtf8());
        m_authProc->closeWriteChannel();
    }

    QString m_user;
    blood::ConfigData m_cfg;
    QVector<LockOverlay*> m_extras;
    LockOverlay* m_primary = nullptr;
    QLabel* m_clockLbl = nullptr;
    QLabel* m_dateLbl = nullptr;
    QLineEdit* m_pwEdit = nullptr;
    QPushButton* m_unlockBtn = nullptr;
    QLabel* m_statusLbl = nullptr;
    QTimer m_clockTimer;
    QTimer m_guardTimer;
    QString m_clockStyle = QStringLiteral("minimal");
    bool m_clockSeconds = false;
    QProcess* m_authProc = nullptr;
};

}  // namespace

int main(int argc, char* argv[]) {
    std::signal(SIGTERM, SIG_IGN);
    std::signal(SIGINT, SIG_IGN);
    QApplication app(argc, argv);
    app.setApplicationName("Coustom OS Lock Screen");
    LockController lock;
    lock.start();
    return app.exec();
}
