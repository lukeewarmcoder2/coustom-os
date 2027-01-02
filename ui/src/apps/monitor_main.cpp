#include "../blood.hpp"
#include "../design.hpp"
#include "../icons.hpp"

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <algorithm>
#include <csignal>
#include <unistd.h>

using namespace coustom;

namespace {

struct CpuSample { quint64 idle = 0; quint64 total = 0; };

CpuSample readCpuSample() {
    QFile f("/proc/stat");
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QStringList parts = QString::fromUtf8(f.readLine()).simplified().split(' ');
    if (parts.size() < 5 || parts[0] != "cpu") return {};
    quint64 total = 0;
    for (int i = 1; i < parts.size(); ++i) total += parts[i].toULongLong();
    const quint64 idle = parts[4].toULongLong() + (parts.size() > 5 ? parts[5].toULongLong() : 0);
    return {idle, total};
}

struct MemSample { int totalMib = 0; int usedMib = 0; double pct = 0.0; };

MemSample readMemSample() {
    QFile f("/proc/meminfo");
    if (!f.open(QIODevice::ReadOnly)) return {};
    quint64 totalKb = 0, availKb = 0;
    const QByteArray raw = f.readAll();  // /proc reports size 0, so avoid atEnd().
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
    const quint64 h = secs / 3600, m = (secs % 3600) / 60;
    return h > 0 ? QStringLiteral("%1h %2m").arg(h).arg(m) : QStringLiteral("%1m %2s").arg(m).arg(secs % 60);
}

QString readLoadStr() {
    QFile f("/proc/loadavg");
    if (!f.open(QIODevice::ReadOnly)) return "--";
    const QStringList p = QString::fromUtf8(f.readLine()).simplified().split(' ');
    return p.size() >= 3 ? p.mid(0, 3).join("  ") : "--";
}

struct ProcRow { int pid = 0; QString name; QString state; double memMib = 0.0; quint64 ticks = 0; double cpuPct = 0.0; };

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
        for (const QByteArray& ln : st.readAll().split('\n')) {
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
                if (fields.size() > 13) row.ticks = fields[11].toULongLong() + fields[12].toULongLong();
            }
        }
        if (!row.name.isEmpty()) out.push_back(row);
    }
    return out;
}

// Inline proportional RAM micro-bar delegate so memory hogs stand out instantly.
class RamBarDelegate : public QStyledItemDelegate {
public:
    explicit RamBarDelegate(double* maxRam, QObject* parent = nullptr)
        : QStyledItemDelegate(parent), m_maxRam(maxRam) {}

    void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& idx) const override {
        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        if (opt.state & QStyle::State_Selected) p->fillRect(opt.rect, QColor(125, 207, 255, 42));
        const double val = idx.data(Qt::UserRole).toDouble();
        const double denom = qMax(1.0, *m_maxRam);
        const double frac = qBound(0.0, val / denom, 1.0);
        const QRectF bar(opt.rect.left() + 8, opt.rect.bottom() - 6, (opt.rect.width() - 16) * frac, 3.0);
        p->setPen(Qt::NoPen);
        p->setBrush(QColor(255, 255, 255, 18));
        p->drawRoundedRect(QRectF(opt.rect.left() + 8, opt.rect.bottom() - 6, opt.rect.width() - 16, 3.0), 1.5, 1.5);
        QLinearGradient g(bar.left(), 0, bar.right(), 0);
        g.setColorAt(0.0, QColor(design::kAccent));
        g.setColorAt(1.0, frac > 0.7 ? QColor(design::kDanger) : QColor(design::kAccentAlt));
        p->setBrush(g);
        p->drawRoundedRect(bar, 1.5, 1.5);

        p->setPen(QColor(design::kFgPrimary));
        p->drawText(opt.rect.adjusted(8, -2, -8, -6), Qt::AlignRight | Qt::AlignVCenter, idx.data().toString());
        p->restore();
    }

private:
    double* m_maxRam = nullptr;
};

// Pill badge delegate for process state (Running / Sleeping / Zombie).
class StatePillDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& idx) const override {
        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        if (opt.state & QStyle::State_Selected) p->fillRect(opt.rect, QColor(125, 207, 255, 42));
        const QString code = idx.data().toString();
        QString label = "Sleep";
        QColor fg("#8b95b8"), bg(255, 255, 255, 16);
        if (code == "R") { label = "Run"; fg = QColor(design::kOk); bg = QColor(115, 218, 202, 34); }
        else if (code == "Z" || code == "T") { label = code == "Z" ? "Zombie" : "Stop"; fg = QColor(design::kDanger); bg = QColor(247, 118, 142, 34); }
        else if (code == "D") { label = "I/O"; fg = QColor(design::kWarn); bg = QColor(224, 175, 104, 34); }

        const QRectF pill(opt.rect.center().x() - 28, opt.rect.center().y() - 10, 56, 20);
        p->setPen(Qt::NoPen);
        p->setBrush(bg);
        p->drawRoundedRect(pill, 10, 10);
        QFont f = p->font(); f.setPixelSize(11); f.setBold(true); p->setFont(f);
        p->setPen(fg);
        p->drawText(pill, Qt::AlignCenter, label);
        p->restore();
    }
};

// Handcrafted cockpit KPI card combining DonutGauge + cubic-Bezier sparkline history.
class CockpitCard : public design::GlassCard {
public:
    CockpitCard(const QString& title, const QColor& baseColor)
        : design::GlassCard(16), m_base(baseColor), m_color(baseColor) {
        setMinimumHeight(148);
        auto* lay = new QHBoxLayout(this);
        lay->setContentsMargins(16, 14, 16, 12);
        lay->setSpacing(12);

        m_gauge = new design::DonutGauge(78, 7);
        m_gauge->setColors(baseColor, QColor(design::kAccentAlt));
        lay->addWidget(m_gauge, 0, Qt::AlignVCenter);

        auto* right = new QVBoxLayout();
        right->setSpacing(2);
        auto* t = new QLabel(title.toUpper());
        t->setObjectName("Overline");
        right->addWidget(t);
        m_bigLbl = new QLabel("--");
        m_bigLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 20px; font-weight: 700;").arg(baseColor.name()));
        right->addWidget(m_bigLbl);
        m_subLbl = new QLabel();
        m_subLbl->setObjectName("Muted");
        right->addWidget(m_subLbl);
        right->addStretch(1);
        lay->addLayout(right, 1);
    }

    void push(double pct, const QString& gaugeText, const QString& bigText, const QString& subText) {
        const double v = qBound(0.0, pct, 100.0);
        m_values.push_back(v);
        if (m_values.size() > 36) m_values.removeFirst();
        m_color = design::loadColor(v, m_base);
        m_gauge->setColors(m_color, QColor(design::kAccentAlt));
        m_gauge->setValue(v, gaugeText);
        m_bigLbl->setText(bigText);
        m_bigLbl->setStyleSheet(QStringLiteral("color: %1; font-size: 19px; font-weight: 700;").arg(m_color.name()));
        m_subLbl->setText(subText);
        update();
    }

protected:
    void paintEvent(QPaintEvent* ev) override {
        design::GlassCard::paintEvent(ev);
        if (m_values.size() < 2) return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF plot = QRectF(rect()).adjusted(108, 78, -16, -14);
        if (plot.width() <= 16 || plot.height() <= 16) return;

        p.setPen(QPen(QColor(255, 255, 255, 16), 1.0, Qt::DashLine));
        p.drawLine(QPointF(plot.left(), plot.center().y()), QPointF(plot.right(), plot.center().y()));

        const int n = static_cast<int>(m_values.size());
        QVector<QPointF> pts;
        pts.reserve(n);
        for (int i = 0; i < n; ++i) {
            const qreal x = plot.left() + plot.width() * (static_cast<qreal>(i) / (n - 1));
            const qreal y = plot.bottom() - (m_values[i] / 100.0) * plot.height();
            pts.push_back(QPointF(x, y));
        }

        QPainterPath line;
        line.moveTo(pts.first());
        for (int i = 1; i < n; ++i) {
            const QPointF p0 = pts[i - 1], p1 = pts[i];
            const qreal cx = (p0.x() + p1.x()) * 0.5;
            line.cubicTo(QPointF(cx, p0.y()), QPointF(cx, p1.y()), p1);
        }
        QPainterPath fill = line;
        fill.lineTo(pts.last().x(), plot.bottom());
        fill.lineTo(pts.first().x(), plot.bottom());
        fill.closeSubpath();

        QLinearGradient grad(0, plot.top(), 0, plot.bottom());
        QColor c0 = m_color; c0.setAlpha(72);
        QColor c1 = m_color; c1.setAlpha(0);
        grad.setColorAt(0.0, c0);
        grad.setColorAt(1.0, c1);
        p.fillPath(fill, grad);
        p.setPen(QPen(m_color, 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(line);
        p.setPen(Qt::NoPen);
        p.setBrush(m_color);
        p.drawEllipse(pts.last(), 2.8, 2.8);
    }

private:
    QColor m_base;
    QColor m_color;
    QVector<double> m_values;
    design::DonutGauge* m_gauge = nullptr;
    QLabel* m_bigLbl = nullptr;
    QLabel* m_subLbl = nullptr;
};

class MonitorWindow : public QWidget {
public:
    MonitorWindow() {
        blood::BloodClient client;
        const auto cfg = client.loadConfig();
        design::applyGlassWindow(this, cfg.accent);
        setWindowTitle("System Monitor — Coustom OS");
        setWindowIcon(icons::monitor(32));
        resize(980, 650);

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(22, 20, 22, 18);
        root->setSpacing(16);

        auto* head = new QHBoxLayout();
        head->setSpacing(10);
        auto* ico = new QLabel();
        ico->setPixmap(icons::monitor(30).pixmap(30, 30));
        head->addWidget(ico);
        auto* title = new QLabel("System Monitor");
        title->setObjectName("Title");
        head->addWidget(title);
        head->addStretch(1);
        m_metaLbl = new QLabel();
        m_metaLbl->setStyleSheet("color: #b4bdd8; font-size: 12px; background: rgba(255,255,255,10); border: 1px solid rgba(255,255,255,20); border-radius: 10px; padding: 4px 12px;");
        head->addWidget(m_metaLbl);
        root->addLayout(head);

        auto* cards = new QHBoxLayout();
        cards->setSpacing(14);
        m_cpuCard = new CockpitCard("CPU", QColor(design::kAccent));
        m_memCard = new CockpitCard("Memory", QColor(design::kAccentAlt));
        m_loadCard = new CockpitCard("Load", QColor(design::kOk));
        cards->addWidget(m_cpuCard);
        cards->addWidget(m_memCard);
        cards->addWidget(m_loadCard);
        root->addLayout(cards);

        auto* ctrl = new QHBoxLayout();
        ctrl->setSpacing(8);
        auto* procTitle = new QLabel("ACTIVE PROCESSES");
        procTitle->setObjectName("Overline");
        ctrl->addWidget(procTitle);

        auto addStatePill = [this, ctrl](const QString& label, const QString& key) {
            auto* b = new QPushButton(label);
            b->setCheckable(true);
            b->setChecked(key == m_stateFilter);
            b->setCursor(Qt::PointingHandCursor);
            b->setStyleSheet(
                "QPushButton { background: rgba(255,255,255,10); color: #9aa3c2; border: 1px solid rgba(255,255,255,18); border-radius: 8px; padding: 4px 10px; font-size: 11px; font-weight: 600; }"
                "QPushButton:checked { background: rgba(125,207,255,44); color: #e8ecf8; border-color: rgba(125,207,255,130); }"
                "QPushButton:hover { background: rgba(125,207,255,26); }");
            connect(b, &QPushButton::clicked, this, [this, key]() {
                m_stateFilter = key;
                for (const auto& [btn, k] : m_statePills) btn->setChecked(k == m_stateFilter);
                updateTable();
            });
            ctrl->addWidget(b);
            m_statePills.push_back({b, key});
        };
        addStatePill("All", "all");
        addStatePill("Running", "R");
        addStatePill("Sleeping", "S");

        ctrl->addStretch(1);
        m_search = new QLineEdit();
        m_search->setPlaceholderText("Filter processes…");
        m_search->setFixedWidth(200);
        m_search->addAction(icons::search(QColor(design::kFgMuted), 14), QLineEdit::LeadingPosition);
        connect(m_search, &QLineEdit::textChanged, this, [this]() { updateTable(); });
        ctrl->addWidget(m_search);

        m_intervalBox = new QComboBox();
        m_intervalBox->addItem("1.0s", 1000);
        m_intervalBox->addItem("1.5s", 1500);
        m_intervalBox->addItem("3.0s", 3000);
        m_intervalBox->addItem("5.0s", 5000);
        m_intervalBox->setCurrentIndex(1);
        m_intervalBox->setFixedWidth(74);
        connect(m_intervalBox, &QComboBox::currentIndexChanged, this, [this]() {
            if (m_timer) m_timer->setInterval(m_intervalBox->currentData().toInt());
        });
        ctrl->addWidget(m_intervalBox);

        m_pauseBtn = new QPushButton("Pause");
        m_pauseBtn->setCheckable(true);
        m_pauseBtn->setCursor(Qt::PointingHandCursor);
        connect(m_pauseBtn, &QPushButton::toggled, this, [this](bool paused) {
            m_paused = paused;
            m_pauseBtn->setText(paused ? "Resume" : "Pause");
            if (!paused) sample();
        });
        ctrl->addWidget(m_pauseBtn);

        auto* killBtn = new QPushButton("End Task");
        killBtn->setObjectName("Danger");
        killBtn->setCursor(Qt::PointingHandCursor);
        connect(killBtn, &QPushButton::clicked, this, [this]() { killSelected(SIGTERM); });
        ctrl->addWidget(killBtn);

        auto* forceBtn = new QPushButton("Force Kill");
        forceBtn->setCursor(Qt::PointingHandCursor);
        forceBtn->setToolTip("Send SIGKILL immediately");
        connect(forceBtn, &QPushButton::clicked, this, [this]() { killSelected(SIGKILL); });
        ctrl->addWidget(forceBtn);
        root->addLayout(ctrl);

        m_table = new QTableWidget(0, 5);
        m_table->setHorizontalHeaderLabels({"PID", "PROCESS", "STATE", "CPU %", "MEMORY"});
        m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_table->setSelectionMode(QAbstractItemView::SingleSelection);
        m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_table->setAlternatingRowColors(true);
        m_table->verticalHeader()->hide();
        m_table->setShowGrid(false);
        auto* hdr = m_table->horizontalHeader();
        hdr->setSectionResizeMode(1, QHeaderView::Stretch);
        hdr->setSectionsClickable(true);
        hdr->setSortIndicatorShown(true);
        hdr->setSortIndicator(m_sortCol, Qt::DescendingOrder);
        connect(hdr, &QHeaderView::sectionClicked, this, [this](int col) {
            if (m_sortCol == col) {
                m_sortAsc = !m_sortAsc;
            } else {
                m_sortCol = col;
                m_sortAsc = (col <= 2);
            }
            m_table->horizontalHeader()->setSortIndicator(
                m_sortCol, m_sortAsc ? Qt::AscendingOrder : Qt::DescendingOrder);
            updateTable();
        });
        m_table->setColumnWidth(0, 74);
        m_table->setColumnWidth(2, 86);
        m_table->setColumnWidth(3, 82);
        m_table->setColumnWidth(4, 150);
        m_table->setItemDelegateForColumn(2, new StatePillDelegate(m_table));
        m_table->setItemDelegateForColumn(4, new RamBarDelegate(&m_maxRam, m_table));
        root->addWidget(m_table, 1);

        m_prevCpu = readCpuSample();
        sample();
        // Second immediate sample after 150ms so sparkline starts alive right away!
        QTimer::singleShot(150, this, [this]() { sample(); });

        m_timer = new QTimer(this);
        m_timer->setInterval(1500);
        connect(m_timer, &QTimer::timeout, this, [this]() {
            if (!m_paused) sample();
        });
        m_timer->start();
    }

private:
    void sample() {
        CpuSample cur{};
        MemSample mem{};
        QString load;
        QString up;
        QVector<ProcRow> list;
        bool usedBlood = false;

        const QString bloodBin = QStringLiteral("/usr/local/bin/coustom-monitor-data");
        if (QFileInfo::exists(bloodBin)) {
            QProcess proc;
            proc.start(bloodBin, {"--json", "--limit", "60"});
            if (proc.waitForFinished(2500) && proc.exitCode() == 0) {
                const QJsonObject obj = QJsonDocument::fromJson(proc.readAllStandardOutput()).object();
                if (obj.contains("mem_total_mib")) {
                    usedBlood = true;
                    cur.total = static_cast<quint64>(obj["cpu_total"].toDouble());
                    cur.idle = static_cast<quint64>(obj["cpu_idle"].toDouble());
                    mem.totalMib = obj["mem_total_mib"].toInt();
                    mem.usedMib = obj["mem_used_mib"].toInt();
                    mem.pct = obj["mem_pct"].toDouble();
                    load = obj["load_1m"].toString() + "  " + obj["load_5m"].toString() + "  " + obj["load_15m"].toString();
                    const quint64 secs = static_cast<quint64>(obj["uptime_s"].toDouble());
                    const quint64 h = secs / 3600, m = (secs % 3600) / 60;
                    up = h > 0 ? QStringLiteral("%1h %2m").arg(h).arg(m) : QStringLiteral("%1m %2s").arg(m).arg(secs % 60);
                    for (const auto& v : obj["procs"].toArray()) {
                        const QJsonObject o = v.toObject();
                        list.push_back({o["pid"].toInt(), o["name"].toString(), o["state"].toString(),
                                        o["mem_mib"].toDouble(), static_cast<quint64>(o["ticks"].toDouble()), 0.0});
                    }
                }
            }
        }
        if (!usedBlood) {
            cur = readCpuSample();
            mem = readMemSample();
            load = readLoadStr();
            up = readUptimeStr();
            list = readProcesses();
        }

        const quint64 dTotal = cur.total > m_prevCpu.total ? cur.total - m_prevCpu.total : 0;
        const quint64 dIdle = cur.idle > m_prevCpu.idle ? cur.idle - m_prevCpu.idle : 0;
        const double cpuPct = dTotal ? 100.0 * (dTotal - dIdle) / dTotal : 0.0;
        m_prevCpu = cur;

        const double load1 = load.section(' ', 0, 0).toDouble();
        const int cpus = qMax(1, static_cast<int>(sysconf(_SC_NPROCESSORS_ONLN)));
        const double loadPct = qMin(100.0, 100.0 * load1 / cpus);

        m_cpuCard->push(cpuPct, QStringLiteral("%1%").arg(qRound(cpuPct)),
                        QStringLiteral("%1%").arg(cpuPct, 0, 'f', 1), QStringLiteral("%1 cores online").arg(cpus));
        m_memCard->push(mem.pct, QStringLiteral("%1%").arg(qRound(mem.pct)),
                        QStringLiteral("%1 MiB").arg(mem.usedMib), QStringLiteral("of %1 MiB").arg(mem.totalMib));
        m_loadCard->push(loadPct, QStringLiteral("%1").arg(load1, 0, 'f', 1),
                         QStringLiteral("%1").arg(load1, 0, 'f', 2), QStringLiteral("Up %1").arg(up));
        m_metaLbl->setText(QStringLiteral("Load %1  ·  Uptime %2").arg(load, up));

        for (auto& row : list) {
            const quint64 prev = m_prevProcTicks.value(row.pid, row.ticks);
            if (dTotal && row.ticks >= prev) row.cpuPct = 100.0 * (row.ticks - prev) / dTotal * cpus;
            m_prevProcTicks.insert(row.pid, row.ticks);
        }
        std::sort(list.begin(), list.end(), [](const ProcRow& a, const ProcRow& b) {
            if (a.memMib != b.memMib) return a.memMib > b.memMib;
            return a.pid < b.pid;
        });
        m_maxRam = list.isEmpty() ? 1.0 : qMax(1.0, list.first().memMib);
        m_procs = list;
        updateTable();
    }

    void updateTable() {
        const QString q = m_search->text().trimmed().toLower();
        QVector<ProcRow> shown;
        for (const auto& r : m_procs) {
            if (m_stateFilter == "R" && !r.state.startsWith('R')) continue;
            if (m_stateFilter == "S" && r.state.startsWith('R')) continue;
            if (!q.isEmpty() && !r.name.toLower().contains(q) && !QString::number(r.pid).contains(q)) continue;
            shown.push_back(r);
        }
        std::sort(shown.begin(), shown.end(), [this](const ProcRow& a, const ProcRow& b) {
            int cmp = 0;
            switch (m_sortCol) {
                case 0: cmp = (a.pid < b.pid) ? -1 : (a.pid > b.pid ? 1 : 0); break;
                case 1: cmp = a.name.compare(b.name, Qt::CaseInsensitive); break;
                case 2: cmp = a.state.compare(b.state, Qt::CaseInsensitive); break;
                case 3: cmp = (a.cpuPct < b.cpuPct) ? -1 : (a.cpuPct > b.cpuPct ? 1 : 0); break;
                default: cmp = (a.memMib < b.memMib) ? -1 : (a.memMib > b.memMib ? 1 : 0); break;
            }
            if (cmp == 0) cmp = (a.pid < b.pid) ? -1 : (a.pid > b.pid ? 1 : 0);
            return m_sortAsc ? (cmp < 0) : (cmp > 0);
        });
        if (shown.size() > 60) shown.resize(60);
        m_table->setRowCount(static_cast<int>(shown.size()));
        for (int i = 0; i < shown.size(); ++i) {
            const auto& r = shown[i];
            auto* pidIt = new QTableWidgetItem(QString::number(r.pid));
            pidIt->setForeground(QColor(design::kFgMuted));
            pidIt->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            auto* nameIt = new QTableWidgetItem(r.name);
            auto* stIt = new QTableWidgetItem(r.state);
            auto* cpuIt = new QTableWidgetItem(QStringLiteral("%1%").arg(r.cpuPct, 0, 'f', 1));
            cpuIt->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            if (r.cpuPct >= 10.0) cpuIt->setForeground(QColor(design::kWarn));
            auto* memIt = new QTableWidgetItem(QStringLiteral("%1 MiB").arg(r.memMib, 0, 'f', 1));
            memIt->setData(Qt::UserRole, r.memMib);
            m_table->setItem(i, 0, pidIt);
            m_table->setItem(i, 1, nameIt);
            m_table->setItem(i, 2, stIt);
            m_table->setItem(i, 3, cpuIt);
            m_table->setItem(i, 4, memIt);
            m_table->setRowHeight(i, 34);
        }
    }

    void killSelected(int sig) {
        const int row = m_table->currentRow();
        if (row < 0) return;
        const int pid = m_table->item(row, 0)->text().toInt();
        const QString name = m_table->item(row, 1)->text();
        if (pid <= 1) return;
        const bool force = (sig == SIGKILL);
        const QString prompt = force
            ? QStringLiteral("Force kill %1 (PID %2) with SIGKILL?\nUnsaved data will be lost.").arg(name).arg(pid)
            : QStringLiteral("Send SIGTERM to %1 (PID %2)?").arg(name).arg(pid);
        if (QMessageBox::question(this, force ? "Force Kill" : "End Task", prompt,
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
        if (::kill(pid, sig) != 0) QMessageBox::warning(this, "Process Signal", "Could not signal process.");
    }

    CpuSample m_prevCpu;
    QHash<int, quint64> m_prevProcTicks;
    QVector<ProcRow> m_procs;
    QVector<QPair<QPushButton*, QString>> m_statePills;
    double m_maxRam = 1.0;
    int m_sortCol = 4;
    bool m_sortAsc = false;
    bool m_paused = false;
    QString m_stateFilter = "all";
    QTimer* m_timer = nullptr;
    QComboBox* m_intervalBox = nullptr;
    QPushButton* m_pauseBtn = nullptr;
    CockpitCard* m_cpuCard = nullptr;
    CockpitCard* m_memCard = nullptr;
    CockpitCard* m_loadCard = nullptr;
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
