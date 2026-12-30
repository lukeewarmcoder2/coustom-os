#include "../blood.hpp"
#include "../design.hpp"
#include "../icons.hpp"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeDatabase>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QStorageInfo>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QWidget>
#include <algorithm>

using namespace coustom;

namespace {

QString formatBytes(qint64 bytes) {
    if (bytes < 0) return "--";
    constexpr double k = 1024.0;
    const char* units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double v = static_cast<double>(bytes);
    int idx = 0;
    while (v >= k && idx < 4) {
        v /= k;
        ++idx;
    }
    return idx == 0 ? QStringLiteral("%1 B").arg(bytes)
                    : QStringLiteral("%1 %2").arg(v, 0, 'f', 1).arg(units[idx]);
}

bool copyPathRecursive(const QString& src, const QString& dst) {
    QFileInfo info(src);
    if (info.isDir()) {
        QDir dstDir(dst);
        if (!dstDir.mkpath(".")) return false;
        QDir srcDir(src);
        for (const auto& entry : srcDir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot)) {
            if (!copyPathRecursive(entry.filePath(), dstDir.filePath(entry.fileName()))) return false;
        }
        return true;
    }
    if (QFile::exists(dst)) QFile::remove(dst);
    return QFile::copy(src, dst);
}

class FilesWindow : public QWidget {
public:
    explicit FilesWindow(const QString& startPath) {
        blood::BloodClient client;
        const auto cfg = client.loadConfig();
        setStyleSheet(design::appStyleSheet(cfg.accent));
        setWindowTitle("Files — Coustom OS");
        setWindowIcon(icons::files(32));
        resize(980, 620);

        auto* root = new QHBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        // --- Frosted Sidebar ---
        auto* side = new QWidget();
        side->setObjectName("Sidebar");
        side->setFixedWidth(212);
        auto* sLay = new QVBoxLayout(side);
        sLay->setContentsMargins(12, 16, 12, 16);
        sLay->setSpacing(4);

        auto* brandRow = new QHBoxLayout();
        auto* brandIco = new QLabel();
        brandIco->setPixmap(icons::files(22).pixmap(22, 22));
        brandRow->addWidget(brandIco);
        auto* brandTxt = new QLabel("Files");
        brandTxt->setObjectName("CardTitle");
        brandRow->addWidget(brandTxt);
        brandRow->addStretch(1);
        sLay->addLayout(brandRow);
        sLay->addSpacing(12);

        auto* placesLbl = new QLabel("PLACES");
        placesLbl->setObjectName("Overline");
        placesLbl->setContentsMargins(8, 0, 0, 4);
        sLay->addWidget(placesLbl);

        const QString home = QDir::homePath();
        const QList<QPair<QString, QString>> places = {
            {"Home", home},
            {"Desktop", home + "/Desktop"},
            {"Documents", home + "/Documents"},
            {"Downloads", home + "/Downloads"},
            {"Pictures", home + "/Pictures"},
            {"Music", home + "/Music"},
            {"Root (/)", "/"},
        };
        for (const auto& [label, path] : places) {
            auto* b = new QPushButton(label);
            b->setObjectName("NavItem");
            b->setCheckable(true);
            b->setCursor(Qt::PointingHandCursor);
            connect(b, &QPushButton::clicked, this, [this, path]() {
                if (!QDir(path).exists()) QDir().mkpath(path);
                navigate(path);
            });
            sLay->addWidget(b);
            m_placeButtons.push_back({b, path});
        }

        sLay->addStretch(1);

        // Disk usage card
        auto* diskCard = new QFrame();
        diskCard->setObjectName("Card");
        auto* dLay = new QVBoxLayout(diskCard);
        dLay->setContentsMargins(12, 10, 12, 10);
        dLay->setSpacing(6);
        auto* dHead = new QLabel("Storage");
        dHead->setObjectName("Overline");
        dLay->addWidget(dHead);
        m_diskBar = new QProgressBar();
        m_diskBar->setTextVisible(false);
        m_diskBar->setFixedHeight(6);
        dLay->addWidget(m_diskBar);
        m_diskLbl = new QLabel();
        m_diskLbl->setObjectName("Muted");
        dLay->addWidget(m_diskLbl);
        sLay->addWidget(diskCard);

        root->addWidget(side);

        // --- Main Pane ---
        auto* main = new QWidget();
        auto* mLay = new QVBoxLayout(main);
        mLay->setContentsMargins(0, 0, 0, 0);
        mLay->setSpacing(0);

        auto* bar = new QFrame();
        bar->setObjectName("Toolbar");
        auto* tLay = new QHBoxLayout(bar);
        tLay->setContentsMargins(14, 10, 14, 10);
        tLay->setSpacing(8);

        m_backBtn = makeToolBtn("←", "Back");
        m_fwdBtn = makeToolBtn("→", "Forward");
        m_upBtn = makeToolBtn("↑", "Parent Folder");
        connect(m_backBtn, &QPushButton::clicked, this, [this]() { goBack(); });
        connect(m_fwdBtn, &QPushButton::clicked, this, [this]() { goForward(); });
        connect(m_upBtn, &QPushButton::clicked, this, [this]() {
            QDir d(m_current);
            if (d.cdUp()) navigate(d.absolutePath());
        });
        tLay->addWidget(m_backBtn);
        tLay->addWidget(m_fwdBtn);
        tLay->addWidget(m_upBtn);

        m_pathEdit = new QLineEdit();
        m_pathEdit->setPlaceholderText("Path…");
        connect(m_pathEdit, &QLineEdit::returnPressed, this, [this]() {
            const QString target = m_pathEdit->text().trimmed();
            if (QDir(target).exists()) navigate(QDir(target).absolutePath());
            else m_pathEdit->setText(m_current);
        });
        tLay->addWidget(m_pathEdit, 1);

        m_filter = new QLineEdit();
        m_filter->setPlaceholderText("Filter…");
        m_filter->setFixedWidth(152);
        m_filter->addAction(icons::search(QColor(design::kFgMuted), 14), QLineEdit::LeadingPosition);
        connect(m_filter, &QLineEdit::textChanged, this, [this]() { refresh(); });
        tLay->addWidget(m_filter);

        auto* newBtn = new QPushButton("+ Folder");
        newBtn->setObjectName("Primary");
        newBtn->setCursor(Qt::PointingHandCursor);
        connect(newBtn, &QPushButton::clicked, this, [this]() { createFolder(); });
        tLay->addWidget(newBtn);

        auto* termBtn = new QPushButton("Terminal");
        termBtn->setCursor(Qt::PointingHandCursor);
        connect(termBtn, &QPushButton::clicked, this, [this]() {
            QProcess::startDetached("lxterminal", {"--working-directory=" + m_current});
        });
        tLay->addWidget(termBtn);

        mLay->addWidget(bar);

        // Table view inside padded container
        auto* bodyWrap = new QWidget();
        auto* bLay = new QVBoxLayout(bodyWrap);
        bLay->setContentsMargins(16, 14, 16, 14);
        m_table = new QTableWidget(0, 4);
        m_table->setHorizontalHeaderLabels({"Name", "Size", "Modified", "Type"});
        m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_table->setSelectionMode(QAbstractItemView::SingleSelection);
        m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_table->setAlternatingRowColors(true);
        m_table->verticalHeader()->hide();
        m_table->setShowGrid(false);
        m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        m_table->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int row, int) { openRow(row); });
        connect(m_table, &QTableWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
            showContextMenu(pos);
        });
        bLay->addWidget(m_table);
        mLay->addWidget(bodyWrap, 1);

        auto* status = new QFrame();
        status->setObjectName("StatusBar");
        auto* stLay = new QHBoxLayout(status);
        stLay->setContentsMargins(16, 6, 16, 6);
        m_statusLbl = new QLabel();
        m_statusLbl->setObjectName("Muted");
        m_clipLbl = new QLabel();
        m_clipLbl->setObjectName("Muted");
        stLay->addWidget(m_statusLbl);
        stLay->addStretch(1);
        stLay->addWidget(m_clipLbl);
        mLay->addWidget(status);

        root->addWidget(main, 1);

        navigate(QDir(startPath).exists() ? QDir(startPath).absolutePath() : home);
    }

private:
    QPushButton* makeToolBtn(const QString& text, const QString& tip) {
        auto* b = new QPushButton(text);
        b->setFixedSize(34, 32);
        b->setToolTip(tip);
        b->setCursor(Qt::PointingHandCursor);
        b->setStyleSheet("padding: 0;");
        return b;
    }

    void navigate(const QString& path, bool pushHist = true) {
        m_current = QDir(path).absolutePath();
        if (pushHist) {
            while (m_histIdx + 1 < m_history.size()) m_history.removeLast();
            m_history.push_back(m_current);
            m_histIdx = static_cast<int>(m_history.size()) - 1;
        }
        m_pathEdit->setText(m_current);
        m_backBtn->setEnabled(m_histIdx > 0);
        m_fwdBtn->setEnabled(m_histIdx + 1 < m_history.size());
        for (const auto& [btn, p] : m_placeButtons) {
            btn->setChecked(QDir(p).absolutePath() == m_current);
        }
        updateStorage();
        refresh();
    }

    void goBack() {
        if (m_histIdx > 0) {
            --m_histIdx;
            navigate(m_history[m_histIdx], false);
        }
    }

    void goForward() {
        if (m_histIdx + 1 < m_history.size()) {
            ++m_histIdx;
            navigate(m_history[m_histIdx], false);
        }
    }

    void updateStorage() {
        QStorageInfo st(m_current);
        if (st.isValid() && st.bytesTotal() > 0) {
            const int pct = static_cast<int>(100.0 * (st.bytesTotal() - st.bytesAvailable()) / st.bytesTotal());
            m_diskBar->setValue(qBound(0, pct, 100));
            m_diskLbl->setText(QStringLiteral("%1 free of %2")
                                   .arg(formatBytes(st.bytesAvailable()), formatBytes(st.bytesTotal())));
        } else {
            m_diskBar->setValue(0);
            m_diskLbl->setText("Unavailable");
        }
    }

    void refresh() {
        QDir dir(m_current);
        const QString filt = m_filter->text().trimmed().toLower();
        QFileInfoList entries = dir.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot,
                                                  QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
        m_entries.clear();
        for (const auto& info : entries) {
            if (!filt.isEmpty() && !info.fileName().toLower().contains(filt)) continue;
            m_entries.push_back(info);
        }

        QMimeDatabase mime;
        m_table->setRowCount(static_cast<int>(m_entries.size()));
        for (int i = 0; i < m_entries.size(); ++i) {
            const auto& info = m_entries[i];
            auto* nameItem = new QTableWidgetItem(info.fileName());
            nameItem->setIcon(info.isDir() ? icons::files(20)
                                           : icons::editor(20));
            auto* sizeItem = new QTableWidgetItem(info.isDir() ? "—" : formatBytes(info.size()));
            sizeItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            auto* modItem = new QTableWidgetItem(info.lastModified().toString("yyyy-MM-dd HH:mm"));
            const QString kind = info.isDir() ? "Folder" : mime.mimeTypeForFile(info).comment();
            auto* typeItem = new QTableWidgetItem(kind.isEmpty() ? "File" : kind);
            m_table->setItem(i, 0, nameItem);
            m_table->setItem(i, 1, sizeItem);
            m_table->setItem(i, 2, modItem);
            m_table->setItem(i, 3, typeItem);
            m_table->setRowHeight(i, 34);
        }

        m_statusLbl->setText(QStringLiteral("%1 item%2  ·  %3")
                                 .arg(m_entries.size())
                                 .arg(m_entries.size() == 1 ? "" : "s")
                                 .arg(m_current));
        m_clipLbl->setText(m_clipPath.isEmpty()
            ? ""
            : QStringLiteral("%1: %2").arg(m_clipCut ? "Cut" : "Copied", QFileInfo(m_clipPath).fileName()));
    }

    QFileInfo selectedInfo() const {
        const int row = m_table->currentRow();
        if (row < 0 || row >= m_entries.size()) return {};
        return m_entries[row];
    }

    void openRow(int row) {
        if (row < 0 || row >= m_entries.size()) return;
        const auto& info = m_entries[row];
        if (info.isDir()) navigate(info.absoluteFilePath());
        else QProcess::startDetached("xdg-open", {info.absoluteFilePath()});
    }

    void createFolder() {
        bool ok = false;
        const QString name = QInputDialog::getText(this, "New Folder", "Folder name:", QLineEdit::Normal, "New Folder", &ok);
        if (!ok || name.trimmed().isEmpty()) return;
        if (!QDir(m_current).mkdir(name.trimmed())) {
            QMessageBox::warning(this, "New Folder", "Could not create folder.");
        }
        refresh();
    }

    void showContextMenu(const QPoint& pos) {
        QMenu menu(this);
        const QFileInfo info = selectedInfo();
        if (info.exists()) {
            connect(menu.addAction("Open"), &QAction::triggered, this, [this]() { openRow(m_table->currentRow()); });
            menu.addSeparator();
            connect(menu.addAction("Copy"), &QAction::triggered, this, [this, info]() {
                m_clipPath = info.absoluteFilePath();
                m_clipCut = false;
                refresh();
            });
            connect(menu.addAction("Cut"), &QAction::triggered, this, [this, info]() {
                m_clipPath = info.absoluteFilePath();
                m_clipCut = true;
                refresh();
            });
            connect(menu.addAction("Rename…"), &QAction::triggered, this, [this, info]() {
                bool ok = false;
                const QString n = QInputDialog::getText(this, "Rename", "New name:", QLineEdit::Normal, info.fileName(), &ok);
                if (!ok || n.trimmed().isEmpty() || n == info.fileName()) return;
                const QString dst = QDir(m_current).filePath(n.trimmed());
                if (!QFile::rename(info.absoluteFilePath(), dst)) {
                    QMessageBox::warning(this, "Rename", "Could not rename item.");
                }
                refresh();
            });
            connect(menu.addAction("Delete"), &QAction::triggered, this, [this, info]() {
                const auto reply = QMessageBox::question(
                    this, "Delete", QStringLiteral("Permanently delete \"%1\"?").arg(info.fileName()),
                    QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
                if (reply != QMessageBox::Yes) return;
                bool ok = info.isDir() ? QDir(info.absoluteFilePath()).removeRecursively()
                                       : QFile::remove(info.absoluteFilePath());
                if (!ok) QMessageBox::warning(this, "Delete", "Could not delete item.");
                refresh();
            });
            menu.addSeparator();
        }
        QAction* pasteAct = menu.addAction("Paste");
        pasteAct->setEnabled(!m_clipPath.isEmpty() && QFileInfo::exists(m_clipPath));
        connect(pasteAct, &QAction::triggered, this, [this]() {
            const QString base = QFileInfo(m_clipPath).fileName();
            const QString dst = QDir(m_current).filePath(base);
            if (dst == m_clipPath && m_clipCut) { m_clipPath.clear(); refresh(); return; }
            bool ok = false;
            if (m_clipCut) {
                ok = QFile::rename(m_clipPath, dst);
                if (!ok) {
                    ok = copyPathRecursive(m_clipPath, dst);
                    if (ok) {
                        if (QFileInfo(m_clipPath).isDir()) QDir(m_clipPath).removeRecursively();
                        else QFile::remove(m_clipPath);
                    }
                }
                if (ok) m_clipPath.clear();
            } else {
                ok = copyPathRecursive(m_clipPath, dst);
            }
            if (!ok) QMessageBox::warning(this, "Paste", "Paste failed.");
            refresh();
        });
        connect(menu.addAction("New Folder…"), &QAction::triggered, this, [this]() { createFolder(); });
        connect(menu.addAction("Open Terminal Here"), &QAction::triggered, this, [this]() {
            QProcess::startDetached("lxterminal", {"--working-directory=" + m_current});
        });
        menu.exec(m_table->viewport()->mapToGlobal(pos));
    }

    QString m_current;
    QStringList m_history;
    int m_histIdx = -1;
    QVector<QFileInfo> m_entries;
    QVector<QPair<QPushButton*, QString>> m_placeButtons;
    QLineEdit* m_pathEdit = nullptr;
    QLineEdit* m_filter = nullptr;
    QPushButton* m_backBtn = nullptr;
    QPushButton* m_fwdBtn = nullptr;
    QPushButton* m_upBtn = nullptr;
    QTableWidget* m_table = nullptr;
    QProgressBar* m_diskBar = nullptr;
    QLabel* m_diskLbl = nullptr;
    QLabel* m_statusLbl = nullptr;
    QLabel* m_clipLbl = nullptr;
    QString m_clipPath;
    bool m_clipCut = false;
};

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("Files");
    const QString start = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QDir::homePath();
    FilesWindow win(start);
    win.show();
    return app.exec();
}
