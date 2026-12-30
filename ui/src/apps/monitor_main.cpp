#include "../blood.hpp"
#include "../design.hpp"
#include "../icons.hpp"

#include <QApplication>
#include <QFile>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <QDir>
#include <QHash>
#include <algorithm>
#include <csignal>
#include <unistd.h>

using namespace coustom;

namespace {

struct CpuSample {
    quint64 idle = 0;
    quint64 total = 0;
};

CpuSample readCpuSample() {
    QFile f("/proc/stat");
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QString line = QString::fromUtf8(f.readLine());
    const QStringList parts = line.simplified().split(' ');
    if (parts.size() < 5 || parts[0] != "cpu") return {};
    quint64 total = 0;
    for (int i = 1; i < parts.size(); ++i) total += parts[i].toULongLong();
    const quint64 idle = parts[4].toULongLong() + (parts.size() > 5 ? parts[5].toULongLong() : 0);
    return {idle, total};
}

struct MemSample {
    int totalMib = 0;
    int usedMib = 0;
    double pct = 0.0;
};

MemSample readMemSample() {
    QFile f("/proc/meminfo");
    if (!f.open(QIODevice::ReadOnly)) return {};
    quint64 totalKb = 0, availKb = 0;
    const QByteArray raw = f.readAll();  // /proc files report size 0, so avoid atEnd().
    for (const QByteArray& ln : raw.split('\n')) {
        if (ln.startsWith("MemTotal:")) totalKb = ln.mid(9).trimmed().split(' ')[0].toULongLong();
        else if (ln.startsWith("MemAvailable:")) availKb = ln.mid(13).trimmed().split(' ')[0].toULongLong();
    }
    if (!totalKb) return {};
    const quint64 usedKb = totalKb > availKb ? totalKb - availKb : 0;
    return {static_cast<int>(totalKb / 1024), static_cast<int>(usedKb / 1024), 100.0 * usedKb / totalKb};
}

QString readUptimeStr() {
    QFile f("/proc/uptime");
    if (!f.open(QIODevice::ReadOnly)) return "--";
    const quint64 secs = static_cast<quint64>(QString::fromUtf8(f.readLine()).split(' ')[0].toDouble());
    const quint64 h = secs / 3600;
    const quint64 m = (secs % 3600) / 60;
    return h > 0 ? QStringLiteral("%1h %2m").arg(h).arg(m) : QStringLiteral("%1m %2s").arg(m).arg(secs % 60);
}

QString readLoadStr() {
    QFile f("/proc/loadavg");
    if (!f.open(QIODevice::ReadOnly)) return "--";
    const QStringList p = QString::fromUtf8(f.readLine()).simplified().split(' ');
    return p.size() >= 3 ? p.mid(0, 3).join("  ") : "--";
}

struct ProcRow {
    int pid = 0;
    QString name;
    QString state;
    double memMib = 0.0;
    quint64 ticks = 0;
    double cpuPct = 0.0;
};

QVector<ProcRow> readProcesses() {
    QVector<ProcRow> out;
    QDir proc("/proc");
    for (const QString& entry : proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool ok = false;
        const int pid = entry.toInt(&ok);
        if (!ok) continue;
        QFile st("/proc/" + entry + "/status");
        if (!st.open(QIODevice::ReadOnly)) continue;
        ProcRow row;
        row.pid = pid;
        const QByteArray rawSt = st.readAll();
        for (const QByteArray& ln : rawSt.split('\n')) {
            if (ln.startsWith("Name:")) row.name = QString::fromUtf8(ln.mid(5).trimmed());
            else if (ln.startsWith("State:")) row.state = QString::fromUtf8(ln.mid(6).trimmed()).section(' ', 0, 0);
            else if (ln.startsWith("VmRSS:")) row.memMib = ln.mid(6).trimmed().split(' ')[0].toDouble() / 1024.0;
        }
        QFile stat("/proc/" + entry + "/stat");
        if (stat.open(QIODevice::ReadOnly)) {
            const QByteArray s = stat.readAll();
            const qsizetype rp = s.lastIndexOf(')');
            if (rp > 0) {
                const QList<QByteArray> fields = s.mid(rp + 2).split(' ');
                if (fields.size() > 13) {
                    row.ticks = fields[11].toULongLong() + fields[12].toULongLong();
                }
            }
        }
        if (!row.name.isEmpty()) out.push_back(row);
    }
    return out;
}

class SparklineCard : public QFrame {
public:
    SparklineCard(const QString& title, const QColor& color) : m_title(title), m_color(color) {
        setObjectName("Card");
        setMinimumHeight(136);
        auto* lay = new QVBoxLayout(this);
        lay->setContentsMargins(16, 14, 16, 12);
        lay->setSpacing(2);

        auto* top = new QHBoxLayout();
        auto* t = new QLabel(title.toUpper());
        t->setObjectName("Overline");
        top->addWidget(t);
        top->addStretch(1);
        m_valueLbl = new QLabel("--");
        m_valueLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 20px; font-weight: 700;").arg(color.name()));
        top->addWidget(m_valueLbl);
        lay->addLayout(top);

        m_subLbl = new QLabel();
        m_subLbl->setObjectName("Muted");
        lay->addWidget(m_subLbl);
        lay->addStretch(1);
    }

    void push(double pct, const QString& valueText, const QString& subText) {
        m_values.push_back(qBound(0.0, pct, 100.0));
        if (m_values.size() > 40) m_values.removeFirst();
        m_valueLbl->setText(valueText);
        m_subLbl->setText(subText);
        update();
    }

protected:
    void paintEvent(QPaintEvent* ev) override {
        QFrame::paintEvent(ev);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF plot = QRectF(rect()).adjusted(14, 62, -14, -12);
        if (plot.width() <= 10 || plot.height() <= 10) return;

        // Horizontal reference grid at 25%, 50%, 75%
        p.setPen(QPen(QColor(255, 255, 255, 18), 1.0, Qt::DashLine));
        for (int i = 1; i <= 3; ++i) {
            const qreal gy = plot.top() + plot.height() * (i / 4.0);
            p.drawLine(QPointF(plot.left(), gy), QPointF(plot.right(), gy));
        }

        if (m_values.size() < 2) return;
        const int n = static_cast<int>(m_values.size());
        QVector<QPointF> pts;
        pts.reserve(n);
        for (int i = 0; i < n; ++i) {
            const qreal x = plot.left() + plot.width() * (static_cast<qreal>(i) / (n - 1));
            const qreal y = plot.bottom() - (m_values[i] / 100.0) * plot.height();
            pts.push_back(QPointF(x, y));
        }

        // Smooth cubic Bezier path
        QPainterPath line;
        line.moveTo(pts.first());
        for (int i = 1; i < n; ++i) {
            const QPointF p0 = pts[i - 1];
            const QPointF p1 = pts[i];
            const qreal cx = (p0.x() + p1.x()) * 0.5;
            line.cubicTo(QPointF(cx, p0.y()), QPointF(cx, p1.y()), p1);
        }

        QPainterPath fill = line;
        fill.lineTo(pts.last().x(), plot.bottom());
        fill.lineTo(pts.first().x(), plot.bottom());
        fill.closeSubpath();

        QLinearGradient grad(0, plot.top(), 0, plot.bottom());
        QColor top = m_color; top.setAlpha(72);
        QColor bot = m_color; bot.setAlpha(0);
        grad.setColorAt(0.0, top);
        grad.setColorAt(1.0, bot);
        p.fillPath(fill, grad);

        p.setPen(QPen(m_color, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(line);

        // Glowing live terminal dot
        p.setPen(Qt::NoPen);
        QColor halo = m_color; halo.setAlpha(90);
        p.setBrush(halo);
        p.drawEllipse(pts.last(), 5.5, 5.5);
        p.setBrush(m_color);
        p.drawEllipse(pts.last(), 2.8, 2.8);
    }

private:
    QString m_title;
    QColor m_color;
    QVector<double> m_values;
    QLabel* m_valueLbl = nullptr;
    QLabel* m_subLbl = nullptr;
};

class MonitorWindow : public QWidget {
public:
    MonitorWindow() {
        blood::BloodClient client;
        const auto cfg = client.loadConfig();
        setStyleSheet(design::appStyleSheet(cfg.accent));
        setWindowTitle("System Monitor — Coustom OS");
        setWindowIcon(icons::monitor(32));
        resize(960, 640);

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(20, 18, 20, 18);
        root->setSpacing(16);

        // Header
        auto* head = new QHBoxLayout();
        auto* ico = new QLabel();
        ico->setPixmap(icons::monitor(28).pixmap(28, 28));
        head->addWidget(ico);
        auto* title = new QLabel("System Monitor");
        title->setObjectName("Title");
        head->addWidget(title);
        head->addStretch(1);
        m_metaLbl = new QLabel();
        m_metaLbl->setObjectName("Muted");
        head->addWidget(m_metaLbl);
        root->addLayout(head);

        // 3 KPI sparkline cards
        auto* cards = new QHBoxLayout();
        cards->setSpacing(12);
        m_cpuCard = new SparklineCard("CPU Usage", QColor(design::kAccent));
        m_memCard = new SparklineCard("Memory", QColor(design::kAccentAlt));
        m_loadCard = new SparklineCard("Load Avg", QColor(design::kOk));
        cards->addWidget(m_cpuCard);
        cards->addWidget(m_memCard);
        cards->addWidget(m_loadCard);
        root->addLayout(cards);

        // Process table controls
        auto* ctrl = new QHBoxLayout();
        auto* procTitle = new QLabel("PROCESSES");
        procTitle->setObjectName("Overline");
        ctrl->addWidget(procTitle);
        ctrl->addStretch(1);
        m_search = new QLineEdit();
        m_search->setPlaceholderText("Filter processes…");
        m_search->setFixedWidth(220);
        m_search->addAction(icons::search(QColor(design::kFgMuted), 14), QLineEdit::LeadingPosition);
        connect(m_search, &QLineEdit::textChanged, this, [this]() { updateTable(); });
        ctrl->addWidget(m_search);
        auto* killBtn = new QPushButton("End Task");
        killBtn->setObjectName("Danger");
        killBtn->setCursor(Qt::PointingHandCursor);
        connect(killBtn, &QPushButton::clicked, this, [this]() { killSelected(); });
        ctrl->addWidget(killBtn);
        root->addLayout(ctrl);

        m_table = new QTableWidget(0, 5);
        m_table->setHorizontalHeaderLabels({"PID", "Name", "State", "CPU %", "RAM (MiB)"});
        m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_table->setSelectionMode(QAbstractItemView::SingleSelection);
        m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_table->setAlternatingRowColors(true);
        m_table->verticalHeader()->hide();
        m_table->setShowGrid(false);
        m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        root->addWidget(m_table, 1);

        m_prevCpu = readCpuSample();
        sample();

        auto* timer = new QTimer(this);
        timer->setInterval(1500);
        connect(timer, &QTimer::timeout, this, [this]() { sample(); });
        timer->start();
    }

private:
    void sample() {
        const CpuSample cur = readCpuSample();
        const quint64 dTotal = cur.total > m_prevCpu.total ? cur.total - m_prevCpu.total : 0;
        const quint64 dIdle = cur.idle > m_prevCpu.idle ? cur.idle - m_prevCpu.idle : 0;
        const double cpuPct = dTotal ? 100.0 * (dTotal - dIdle) / dTotal : 0.0;
        m_prevCpu = cur;

        const MemSample mem = readMemSample();
        const QString load = readLoadStr();
        const QString up = readUptimeStr();
        const double load1 = load.section(' ', 0, 0).toDouble();
        const int cpus = qMax(1, static_cast<int>(sysconf(_SC_NPROCESSORS_ONLN)));

        m_cpuCard->push(cpuPct, QStringLiteral("%1%").arg(cpuPct, 0, 'f', 1), QStringLiteral("%1 core(s)").arg(cpus));
        m_memCard->push(mem.pct, QStringLiteral("%1%").arg(mem.pct, 0, 'f', 0),
                        QStringLiteral("%1 / %2 MiB").arg(mem.usedMib).arg(mem.totalMib));
        m_loadCard->push(qMin(100.0, 100.0 * load1 / cpus), QStringLiteral("%1").arg(load1, 0, 'f', 2),
                         QStringLiteral("Up %1").arg(up));
        m_metaLbl->setText(QStringLiteral("Load %1  ·  Uptime %2").arg(load, up));

        QVector<ProcRow> list = readProcesses();
        for (auto& row : list) {
            const quint64 prev = m_prevProcTicks.value(row.pid, row.ticks);
            if (dTotal && row.ticks >= prev) {
                row.cpuPct = 100.0 * (row.ticks - prev) / dTotal * cpus;
            }
            m_prevProcTicks.insert(row.pid, row.ticks);
        }
        std::sort(list.begin(), list.end(), [](const ProcRow& a, const ProcRow& b) {
            if (a.memMib != b.memMib) return a.memMib > b.memMib;
            return a.pid < b.pid;
        });
        m_procs = list;
        updateTable();
    }

    void updateTable() {
        const QString q = m_search->text().trimmed().toLower();
        QVector<ProcRow> shown;
        for (const auto& r : m_procs) {
            if (!q.isEmpty() && !r.name.toLower().contains(q) && !QString::number(r.pid).contains(q)) continue;
            shown.push_back(r);
            if (shown.size() >= 60) break;
        }
        m_table->setRowCount(static_cast<int>(shown.size()));
        for (int i = 0; i < shown.size(); ++i) {
            const auto& r = shown[i];
            auto* pidIt = new QTableWidgetItem(QString::number(r.pid));
            auto* nameIt = new QTableWidgetItem(r.name);
            auto* stIt = new QTableWidgetItem(r.state);
            auto* cpuIt = new QTableWidgetItem(QStringLiteral("%1").arg(r.cpuPct, 0, 'f', 1));
            auto* memIt = new QTableWidgetItem(QStringLiteral("%1").arg(r.memMib, 0, 'f', 1));
            pidIt->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            cpuIt->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            memIt->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_table->setItem(i, 0, pidIt);
            m_table->setItem(i, 1, nameIt);
            m_table->setItem(i, 2, stIt);
            m_table->setItem(i, 3, cpuIt);
            m_table->setItem(i, 4, memIt);
            m_table->setRowHeight(i, 30);
        }
    }

    void killSelected() {
        const int row = m_table->currentRow();
        if (row < 0) return;
        const int pid = m_table->item(row, 0)->text().toInt();
        const QString name = m_table->item(row, 1)->text();
        if (pid <= 1) return;
        const auto ans = QMessageBox::question(
            this, "End Task", QStringLiteral("Send SIGTERM to %1 (PID %2)?").arg(name).arg(pid),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (ans != QMessageBox::Yes) return;
        if (::kill(pid, SIGTERM) != 0) {
            QMessageBox::warning(this, "End Task", "Could not terminate process (permission denied?).");
        }
    }

    CpuSample m_prevCpu;
    QHash<int, quint64> m_prevProcTicks;
    QVector<ProcRow> m_procs;
    SparklineCard* m_cpuCard = nullptr;
    SparklineCard* m_memCard = nullptr;
    SparklineCard* m_loadCard = nullptr;
    QLineEdit* m_search = nullptr;
    QTableWidget* m_table = nullptr;
    QLabel* m_metaLbl = nullptr;
};

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("System Monitor");
    MonitorWindow win;
    win.show();
    return app.exec();
}
