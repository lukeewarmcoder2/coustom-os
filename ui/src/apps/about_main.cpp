#include "../blood.hpp"
#include "../design.hpp"
#include "../icons.hpp"

#include <QApplication>
#include <QFile>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QRadialGradient>
#include <QSysInfo>
#include <QVBoxLayout>
#include <QWidget>
#include <cstdint>
#include <cstring>
#include <unistd.h>

using namespace coustom;

namespace {

int readMemValue(const char* key) {
    QFile f("/proc/meminfo");
    if (!f.open(QIODevice::ReadOnly)) return 0;
    const QByteArray raw = f.readAll();  // /proc reports size 0, so avoid atEnd().
    for (const QByteArray& ln : raw.split('\n')) {
        if (ln.startsWith(key)) return ln.mid(strlen(key)).trimmed().split(' ')[0].toInt() / 1024;
    }
    return 0;
}

class AboutWindow : public QWidget {
public:
    AboutWindow() {
        const auto cfg = m_blood.loadConfig();
        setStyleSheet(design::appStyleSheet(cfg.accent));
        setWindowTitle("About Coustom OS");
        setWindowIcon(icons::sysinfo(32));
        setFixedSize(560, 480);

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(28, 28, 28, 24);
        root->setSpacing(18);

        // Hero section with logo + flagship DonutGauge Memory Ring
        auto* hero = new QHBoxLayout();
        hero->setSpacing(18);
        auto* logo = new QLabel();
        logo->setPixmap(icons::brandMark(68).pixmap(68, 68));
        hero->addWidget(logo, 0, Qt::AlignVCenter);

        auto* hv = new QVBoxLayout();
        hv->setSpacing(4);
        auto* title = new QLabel("Coustom OS");
        title->setStyleSheet("font-size: 28px; font-weight: 700; color: #e8ecf8; letter-spacing: -0.5px;");
        hv->addWidget(title);
        auto* sub = new QLabel("Version 0.1.0  ·  Midnight Aurora Edition");
        sub->setObjectName("Muted");
        hv->addWidget(sub);
        auto* pill = new QLabel("●  Blood 0.0.26  ·  9 native helpers ready");
        pill->setStyleSheet("color: #73daca; font-size: 11px; font-weight: 600; background: rgba(115,218,202,26);"
                            "border: 1px solid rgba(115,218,202,75); border-radius: 10px; padding: 3px 10px;");
        pill->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
        hv->addSpacing(4);
        hv->addWidget(pill);
        hero->addLayout(hv, 1);

        const int total = readMemValue("MemTotal:");
        const int avail = readMemValue("MemAvailable:");
        const int used = qMax(0, total - avail);
        const double pct = total > 0 ? 100.0 * used / total : 0.0;

        m_gauge = new design::DonutGauge(104, 9);
        m_gauge->setColors(design::loadColor(pct, QColor(design::kAccent)), QColor(design::kAccentAlt));
        m_gauge->setValue(pct, QStringLiteral("%1%").arg(qRound(pct)), "MEMORY");
        hero->addWidget(m_gauge, 0, Qt::AlignVCenter);
        root->addLayout(hero);

        // Elevated GlassCard 2-column hairline spec table
        auto* card = new design::GlassCard(16);
        auto* cLay = new QVBoxLayout(card);
        cLay->setContentsMargins(22, 16, 22, 16);
        cLay->setSpacing(10);

        auto addRow = [cLay](const QString& k, const QString& v, bool last, QLabel** ptr = nullptr) {
            auto* r = new QHBoxLayout();
            auto* kl = new QLabel(k);
            kl->setStyleSheet("color: #8b95b8; font-size: 12px;");
            kl->setFixedWidth(130);
            auto* vl = new QLabel(v);
            vl->setStyleSheet("color: #e8ecf8; font-size: 13px; font-weight: 600;");
            r->addWidget(kl);
            r->addWidget(vl, 1);
            cLay->addLayout(r);
            if (!last) {
                auto* div = new QFrame();
                div->setFixedHeight(1);
                div->setStyleSheet("background: rgba(255,255,255,14); border: none;");
                cLay->addWidget(div);
            }
            if (ptr) *ptr = vl;
        };

        addRow("BASE SYSTEM", "Debian Bookworm (amd64)", false);
        addRow("KERNEL", QSysInfo::kernelVersion(), false, &m_kernelLbl);
        addRow("PROCESSOR", QStringLiteral("%1 thread(s)").arg(qMax(1L, sysconf(_SC_NPROCESSORS_ONLN))), false, &m_cpuLbl);
        addRow("MEMORY", QStringLiteral("%1 / %2 MiB").arg(used).arg(total), false, &m_memLbl);
        addRow("DESKTOP SHELL", "C++20 / Qt6 (Midnight Glass)", false);
        addRow("TOOLCHAIN", "Blood 0.0.26 · X11 / Openbox", true);
        root->addWidget(card);
        root->addStretch(1);

        auto* row = new QHBoxLayout();
        row->setSpacing(10);
        auto* setBtn = new QPushButton("Open Settings");
        setBtn->setObjectName("Primary");
        setBtn->setCursor(Qt::PointingHandCursor);
        connect(setBtn, &QPushButton::clicked, this, []() {
            QProcess::startDetached("/usr/local/bin/coustom-settings", {"--tab", "about"});
        });
        auto* monBtn = new QPushButton("System Monitor");
        monBtn->setCursor(Qt::PointingHandCursor);
        connect(monBtn, &QPushButton::clicked, this, []() {
            QProcess::startDetached("/usr/local/bin/coustom-monitor", {});
        });
        row->addWidget(setBtn);
        row->addWidget(monBtn);
        row->addStretch(1);
        root->addLayout(row);

        connect(&m_blood, &blood::BloodClient::sysInfoUpdated, this, [this](const blood::SysInfo& info) {
            if (!info.kernel.isEmpty()) m_kernelLbl->setText(info.kernel);
            if (!info.cpu.isEmpty()) m_cpuLbl->setText(QStringLiteral("%1 (%2t)").arg(info.cpu).arg(info.cpuThreads));
            if (info.memTotalMib > 0) {
                const double p = 100.0 * info.memUsedMib / info.memTotalMib;
                m_memLbl->setText(QStringLiteral("%1 / %2 MiB").arg(info.memUsedMib).arg(info.memTotalMib));
                m_gauge->setColors(design::loadColor(p, QColor(design::kAccent)), QColor(design::kAccentAlt));
                m_gauge->setValue(p, QStringLiteral("%1%").arg(qRound(p)), "MEMORY");
            }
        });
        m_blood.refreshSysInfo();
    }

protected:
    void paintEvent(QPaintEvent* ev) override {
        QWidget::paintEvent(ev);
        // Subtle atmospheric aurora bloom + whisper-fine stars behind the hero emblem
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        QRadialGradient g1(width() * 0.20, 76, 220);
        g1.setColorAt(0.0, QColor(125, 207, 255, 42));
        g1.setColorAt(1.0, QColor(18, 23, 38, 0));
        p.fillRect(rect(), g1);

        QRadialGradient g2(width() * 0.82, 92, 200);
        g2.setColorAt(0.0, QColor(192, 163, 249, 36));
        g2.setColorAt(1.0, QColor(18, 23, 38, 0));
        p.fillRect(rect(), g2);

        uint32_t s = 0xAB00712u;
        p.setPen(Qt::NoPen);
        for (int i = 0; i < 28; ++i) {
            s = s * 1664525u + 1013904223u;
            const qreal x = ((s >> 8) / double(1u << 24)) * width();
            s = s * 1664525u + 1013904223u;
            const qreal y = ((s >> 8) / double(1u << 24)) * 160.0;
            p.setBrush(QColor(232, 236, 248, 35 + (i % 5) * 14));
            p.drawEllipse(QPointF(x, y), 0.9, 0.9);
        }
    }

private:
    blood::BloodClient m_blood;
    design::DonutGauge* m_gauge = nullptr;
    QLabel* m_kernelLbl = nullptr;
    QLabel* m_cpuLbl = nullptr;
    QLabel* m_memLbl = nullptr;
};

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("About Coustom OS");
    AboutWindow win;
    win.show();
    return app.exec();
}
