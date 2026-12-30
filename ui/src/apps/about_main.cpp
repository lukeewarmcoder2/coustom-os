#include "../blood.hpp"
#include "../design.hpp"
#include "../icons.hpp"

#include <QApplication>
#include <QFile>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QSysInfo>
#include <QVBoxLayout>
#include <QWidget>
#include <cstring>
#include <unistd.h>

using namespace coustom;

namespace {

int readMemValue(const char* key) {
    QFile f("/proc/meminfo");
    if (!f.open(QIODevice::ReadOnly)) return 0;
    const QByteArray raw = f.readAll();  // /proc files report size 0, so avoid atEnd().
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
        setFixedSize(520, 440);

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(28, 28, 28, 24);
        root->setSpacing(18);

        // Hero banner
        auto* hero = new QHBoxLayout();
        hero->setSpacing(16);
        auto* logo = new QLabel();
        logo->setPixmap(icons::brandMark(64).pixmap(64, 64));
        hero->addWidget(logo);

        auto* hv = new QVBoxLayout();
        hv->setSpacing(4);
        auto* title = new QLabel("Coustom OS");
        title->setStyleSheet("font-size: 26px; font-weight: 700; color: #e4e8f7;");
        hv->addWidget(title);
        auto* sub = new QLabel("Version 0.1.0  ·  Midnight Aurora Edition");
        sub->setObjectName("Muted");
        hv->addWidget(sub);
        hero->addLayout(hv, 1);
        root->addLayout(hero);

        // Spec card
        auto* card = new QFrame();
        card->setObjectName("Card");
        auto* cLay = new QVBoxLayout(card);
        cLay->setContentsMargins(20, 16, 20, 16);
        cLay->setSpacing(10);

        auto addRow = [cLay](const QString& k, const QString& v, QLabel** ptr = nullptr) {
            auto* r = new QHBoxLayout();
            auto* kl = new QLabel(k);
            kl->setObjectName("Muted");
            kl->setFixedWidth(120);
            auto* vl = new QLabel(v);
            vl->setStyleSheet("font-weight: 600;");
            r->addWidget(kl);
            r->addWidget(vl, 1);
            cLay->addLayout(r);
            if (ptr) *ptr = vl;
        };

        const int total = readMemValue("MemTotal:");
        const int avail = readMemValue("MemAvailable:");
        const int used = qMax(0, total - avail);

        addRow("Base System", "Debian Bookworm (amd64)");
        addRow("Kernel", QSysInfo::kernelVersion(), &m_kernelLbl);
        addRow("CPU Threads", QString::number(qMax(1L, sysconf(_SC_NPROCESSORS_ONLN))), &m_cpuLbl);
        addRow("Memory", QStringLiteral("%1 / %2 MiB").arg(used).arg(total), &m_memLbl);
        addRow("Shell / Apps", "C++20 / Qt6 (Midnight Glass)");
        addRow("Toolchain", "Blood 0.0.26 + 5 Native Helpers");

        m_memBar = new QProgressBar();
        m_memBar->setTextVisible(false);
        m_memBar->setValue(total > 0 ? qBound(0, static_cast<int>(100.0 * used / total), 100) : 0);
        cLay->addSpacing(4);
        cLay->addWidget(m_memBar);

        root->addWidget(card);
        root->addStretch(1);

        // Quick action row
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
                m_memLbl->setText(QStringLiteral("%1 / %2 MiB").arg(info.memUsedMib).arg(info.memTotalMib));
                m_memBar->setValue(qBound(0, static_cast<int>(100.0 * info.memUsedMib / info.memTotalMib), 100));
            }
        });
        m_blood.refreshSysInfo();
    }

private:
    blood::BloodClient m_blood;
    QLabel* m_kernelLbl = nullptr;
    QLabel* m_cpuLbl = nullptr;
    QLabel* m_memLbl = nullptr;
    QProgressBar* m_memBar = nullptr;
};

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("About Coustom OS");
    AboutWindow win;
    win.show();
    return app.exec();
}
