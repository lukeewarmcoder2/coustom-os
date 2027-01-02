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
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeDatabase>
#include <QPainter>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QShortcut>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

using namespace coustom;

namespace {

QString formatBytes(qint64 bytes) {
    if (bytes < 0) return "--";
    constexpr double k = 1024.0;
    const char* units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double v = static_cast<double>(bytes);
    int idx = 0;
    while (v >= k && idx < 4) { v /= k; ++idx; }
    return idx == 0 ? QStringLiteral("%1 B").arg(bytes)
                    : QStringLiteral("%1 %2").arg(v, 0, 'f', 1).arg(units[idx]);
}

// Handcrafted colored squircle badge icon for sidebar places & file extensions.
QIcon tinyBadge(const QColor& c1, const QColor& c2, const QString& glyph, int size = 20) {
    QPixmap pm(size * 2, size * 2);
    pm.fill(Qt::transparent);
    pm.setDevicePixelRatio(2.0);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRectF r(1, 1, size - 2, size - 2);
    QLinearGradient g(0, 0, size, size);
    g.setColorAt(0.0, c1);
    g.setColorAt(1.0, c2);
    p.setPen(QPen(QColor(255, 255, 255, 65), 0.75));
    p.setBrush(g);
    const qreal rad = size * design::kSquircleRatio;
    p.drawRoundedRect(r, rad, rad);
    QFont f = p.font();
    f.setBold(true);
    f.setPixelSize(glyph.size() > 2 ? qRound(size * 0.30) : qRound(size * 0.42));
    p.setFont(f);
    p.setPen(QColor("#f5f7ff"));
    p.drawText(r, Qt::AlignCenter, glyph);
    return QIcon(pm);
}

QIcon fileIconFor(const QFileInfo& info) {
    if (info.isDir()) return icons::files(22);
    const QString ext = info.suffix().toLower();
    if (ext == "bl" || ext == "cpp" || ext == "hpp" || ext == "c" || ext == "h" || ext == "rs")
        return tinyBadge(QColor("#7c4dff"), QColor("#3f2b75"), ext.toUpper().left(2), 22);
    if (ext == "py") return tinyBadge(QColor("#4c9eff"), QColor("#2a5496"), "PY", 22);
    if (ext == "sh" || ext == "bash") return tinyBadge(QColor("#2ac3de"), QColor("#185a6b"), "SH", 22);
    if (ext == "md" || ext == "txt" || ext == "log") return tinyBadge(QColor("#6b8ef2"), QColor("#2d437a"), "MD", 22);
    if (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "webp" || ext == "svg")
        return tinyBadge(QColor("#73daca"), QColor("#1d6f6a"), "IM", 22);
    if (ext == "iso" || ext == "zip" || ext == "tar" || ext == "gz" || ext == "xz" || ext == "zst")
        return tinyBadge(QColor("#e0af68"), QColor("#8f5d22"), "AR", 22);
    if (ext == "exe" || ext == "msi")
        return tinyBadge(QColor("#4c9eff"), QColor("#20497f"), "EX", 22);
    if (ext == "apk")
        return tinyBadge(QColor("#73daca"), QColor("#1b6b59"), "AP", 22);
    if (ext == "json" || ext == "yaml" || ext == "yml" || ext == "ini" || ext == "conf" || ext == "xml")
        return tinyBadge(QColor("#f7768e"), QColor("#7c2f44"), "CF", 22);
    return tinyBadge(QColor("#445075"), QColor("#252d46"), "•", 22);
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

QString trashBaseDir() {
    QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (data.isEmpty()) data = QDir::homePath() + "/.local/share";
    return data + "/Trash";
}

QString trashFilesDir() { return trashBaseDir() + "/files"; }
QString trashInfoDir() { return trashBaseDir() + "/info"; }

bool moveOrCopyRemove(const QString& src, const QString& dst) {
    if (QFile::rename(src, dst)) return true;
    if (!copyPathRecursive(src, dst)) return false;
    return QFileInfo(src).isDir() ? QDir(src).removeRecursively() : QFile::remove(src);
}

bool moveToTrash(const QFileInfo& info, QString* errOut = nullptr) {
    if (!info.exists()) return false;
    QDir().mkpath(trashFilesDir());
    QDir().mkpath(trashInfoDir());

    const QString origName = info.fileName();
    QString targetName = origName;
    int n = 2;
    while (QFileInfo::exists(QDir(trashFilesDir()).filePath(targetName)) ||
           QFileInfo::exists(QDir(trashInfoDir()).filePath(targetName + ".trashinfo"))) {
        targetName = QStringLiteral("%1 (%2)").arg(origName).arg(n++);
    }
    const QString dstPath = QDir(trashFilesDir()).filePath(targetName);
    const QString infoPath = QDir(trashInfoDir()).filePath(targetName + ".trashinfo");

    if (!moveOrCopyRemove(info.absoluteFilePath(), dstPath)) {
        if (errOut) *errOut = QStringLiteral("Could not move item to Trash.");
        return false;
    }

    QFile meta(infoPath);
    if (meta.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        const QByteArray encPath = QUrl::toPercentEncoding(info.absoluteFilePath(), "/");
        const QByteArray ts = QDateTime::currentDateTime().toString("yyyy-MM-ddTHH:mm:ss").toUtf8();
        meta.write("[Trash Info]\nPath=" + encPath + "\nDeletionDate=" + ts + "\n");
        meta.close();
    }
    return true;
}

bool restoreFromTrash(const QFileInfo& info, QString* errOut = nullptr) {
    const QString infoPath = QDir(trashInfoDir()).filePath(info.fileName() + ".trashinfo");
    QFile meta(infoPath);
    QString destPath;
    if (meta.open(QIODevice::ReadOnly)) {
        for (const QByteArray& raw : meta.readAll().split('\n')) {
            if (raw.startsWith("Path=")) {
                destPath = QString::fromUtf8(QByteArray::fromPercentEncoding(raw.mid(5).trimmed()));
                break;
            }
        }
    }
    if (destPath.isEmpty()) destPath = QDir(QDir::homePath()).filePath(info.fileName());
    QDir().mkpath(QFileInfo(destPath).absolutePath());
    if (QFileInfo::exists(destPath)) {
        if (errOut) *errOut = QStringLiteral("Destination already exists: %1").arg(destPath);
        return false;
    }
    if (!moveOrCopyRemove(info.absoluteFilePath(), destPath)) {
        if (errOut) *errOut = QStringLiteral("Could not restore item.");
        return false;
    }
    QFile::remove(infoPath);
    return true;
}

bool isPreviewImage(const QFileInfo& info) {
    static const QStringList exts = {"png", "jpg", "jpeg", "webp", "bmp", "gif", "svg"};
    return exts.contains(info.suffix().toLower());
}

bool isPreviewText(const QFileInfo& info, const QMimeDatabase& mime) {
    const QString mt = mime.mimeTypeForFile(info).name();
    if (mt.startsWith("text/")) return true;
    static const QStringList exts = {
        "blood", "bl", "cpp", "hpp", "c", "h", "rs", "py", "sh", "bash", "js", "ts",
        "json", "yaml", "yml", "toml", "ini", "conf", "xml", "md", "txt", "log", "css",
        "html", "sql", "makefile", "desktop", "trashinfo",
    };
    return exts.contains(info.suffix().toLower()) ||
           exts.contains(info.fileName().toLower());
}

class FilesWindow : public QWidget {
public:
    explicit FilesWindow(const QString& startPath) {
        blood::BloodClient client;
        const auto cfg = client.loadConfig();
        design::applyGlassWindow(this, cfg.accent);
        setWindowTitle("Files — Coustom OS");
        setWindowIcon(icons::files(32));
        resize(1020, 650);

        auto* root = new QHBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        // --- Sidebar (L1 navigation rail) ---
        auto* side = new QWidget();
        side->setObjectName("Sidebar");
        side->setFixedWidth(224);
        auto* sLay = new QVBoxLayout(side);
        sLay->setContentsMargins(14, 18, 14, 16);
        sLay->setSpacing(4);

        auto* brandRow = new QHBoxLayout();
        brandRow->setSpacing(10);
        auto* brandIco = new QLabel();
        brandIco->setPixmap(icons::files(28).pixmap(28, 28));
        brandRow->addWidget(brandIco);
        auto* brandTxt = new QLabel("Files");
        brandTxt->setStyleSheet("font-size: 17px; font-weight: 700; color: #e8ecf8;");
        brandRow->addWidget(brandTxt);
        brandRow->addStretch(1);
        sLay->addLayout(brandRow);
        sLay->addSpacing(14);

        auto* placesLbl = new QLabel("FAVORITES");
        placesLbl->setObjectName("Overline");
        placesLbl->setContentsMargins(8, 0, 0, 6);
        sLay->addWidget(placesLbl);

        const QString home = QDir::homePath();
        struct PlaceSpec { QString label; QString path; QColor c1; QColor c2; QString g; };
        const QVector<PlaceSpec> places = {
            {"Home",      home,                "#7dcfff", "#3366cc", "H"},
            {"Desktop",   home + "/Desktop",   "#7aa2f7", "#3d4fa8", "D"},
            {"Documents", home + "/Documents", "#c0a3f9", "#5c3b9c", "T"},
            {"Downloads", home + "/Downloads", "#73daca", "#1d7a6e", "↓"},
            {"Pictures",  home + "/Pictures",  "#e0af68", "#9c6322", "P"},
            {"Music",     home + "/Music",     "#f7768e", "#8e304e", "♪"},
            {"Trash",     trashFilesDir(),     "#f7768e", "#5b2a3e", "×"},
            {"Root (/)",  "/",                 "#667091", "#313850", "/"},
        };
        for (const auto& sp : places) {
            auto* b = new QPushButton("  " + sp.label);
            b->setObjectName("NavItem");
            b->setIcon(tinyBadge(sp.c1, sp.c2, sp.g, 20));
            b->setIconSize(QSize(20, 20));
            b->setCheckable(true);
            b->setCursor(Qt::PointingHandCursor);
            const QString target = sp.path;
            connect(b, &QPushButton::clicked, this, [this, target]() {
                if (!QDir(target).exists()) QDir().mkpath(target);
                navigate(target);
            });
            sLay->addWidget(b);
            m_placeButtons.push_back({b, sp.path});
        }

        sLay->addStretch(1);

        // Handcrafted elevated Storage Gauge Card
        auto* diskCard = new design::GlassCard(14);
        auto* dLay = new QVBoxLayout(diskCard);
        dLay->setContentsMargins(14, 12, 14, 12);
        dLay->setSpacing(6);
        auto* dTop = new QHBoxLayout();
        auto* dHead = new QLabel("STORAGE");
        dHead->setObjectName("Overline");
        dTop->addWidget(dHead);
        dTop->addStretch(1);
        m_diskPctLbl = new QLabel("--");
        m_diskPctLbl->setStyleSheet("color: #7dcfff; font-size: 11px; font-weight: 700;");
        dTop->addWidget(m_diskPctLbl);
        dLay->addLayout(dTop);
        m_diskBar = new QProgressBar();
        m_diskBar->setTextVisible(false);
        m_diskBar->setFixedHeight(7);
        dLay->addWidget(m_diskBar);
        m_diskLbl = new QLabel();
        m_diskLbl->setObjectName("Muted");
        dLay->addWidget(m_diskLbl);
        sLay->addWidget(diskCard);

        root->addWidget(side);

        // --- Main Pane (L2 canvas) ---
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

        // Recessed Breadcrumb Bar (click any segment!)
        auto* crumbFrame = new QFrame();
        crumbFrame->setStyleSheet(
            "QFrame { background: #0a0d16; border: 1px solid rgba(255,255,255,24); border-radius: 9px; }");
        m_crumbLayout = new QHBoxLayout(crumbFrame);
        m_crumbLayout->setContentsMargins(8, 2, 8, 2);
        m_crumbLayout->setSpacing(2);
        tLay->addWidget(crumbFrame, 1);

        m_filter = new QLineEdit();
        m_filter->setPlaceholderText("Filter…");
        m_filter->setFixedWidth(156);
        m_filter->addAction(icons::search(QColor(design::kFgMuted), 14), QLineEdit::LeadingPosition);
        connect(m_filter, &QLineEdit::textChanged, this, [this]() { refresh(); });
        tLay->addWidget(m_filter);

        m_hiddenBtn = new QPushButton("Hidden");
        m_hiddenBtn->setCheckable(true);
        m_hiddenBtn->setToolTip("Show hidden files (Ctrl+H)");
        m_hiddenBtn->setCursor(Qt::PointingHandCursor);
        connect(m_hiddenBtn, &QPushButton::toggled, this, [this](bool checked) {
            m_showHidden = checked;
            refresh();
        });
        tLay->addWidget(m_hiddenBtn);

        m_previewBtn = new QPushButton("Preview");
        m_previewBtn->setCheckable(true);
        m_previewBtn->setToolTip("Toggle preview pane (Space)");
        m_previewBtn->setCursor(Qt::PointingHandCursor);
        connect(m_previewBtn, &QPushButton::toggled, this, [this](bool checked) {
            m_previewCard->setVisible(checked);
            if (checked) updatePreview();
        });
        tLay->addWidget(m_previewBtn);

        m_emptyTrashBtn = new QPushButton("Empty Trash");
        m_emptyTrashBtn->setObjectName("Danger");
        m_emptyTrashBtn->setCursor(Qt::PointingHandCursor);
        m_emptyTrashBtn->hide();
        connect(m_emptyTrashBtn, &QPushButton::clicked, this, [this]() { emptyTrash(); });
        tLay->addWidget(m_emptyTrashBtn);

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

        // Content area
        auto* bodyWrap = new QWidget();
        auto* bLay = new QVBoxLayout(bodyWrap);
        bLay->setContentsMargins(18, 14, 18, 12);
        bLay->setSpacing(10);

        auto* splitRow = new QHBoxLayout();
        splitRow->setSpacing(12);

        m_table = new QTableWidget(0, 4);
        m_table->setHorizontalHeaderLabels({"NAME", "SIZE", "MODIFIED", "KIND"});
        m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_table->setSelectionMode(QAbstractItemView::SingleSelection);
        m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_table->setAlternatingRowColors(true);
        m_table->verticalHeader()->hide();
        m_table->setShowGrid(false);
        m_table->setIconSize(QSize(22, 22));
        m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        m_table->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int row, int) { openRow(row); });
        connect(m_table, &QTableWidget::currentCellChanged, this, [this](int, int, int, int) { updateInspector(); });
        connect(m_table, &QTableWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
            showContextMenu(pos);
        });
        splitRow->addWidget(m_table, 1);

        // Collapsible quick preview pane (images, text/code, metadata).
        m_previewCard = new design::GlassCard(14);
        m_previewCard->setFixedWidth(286);
        auto* pLay = new QVBoxLayout(m_previewCard);
        pLay->setContentsMargins(14, 14, 14, 14);
        pLay->setSpacing(10);
        auto* pHead = new QLabel("PREVIEW");
        pHead->setObjectName("Overline");
        pLay->addWidget(pHead);
        m_prevNameLbl = new QLabel();
        m_prevNameLbl->setWordWrap(true);
        m_prevNameLbl->setStyleSheet("font-weight: 700; color: #e8ecf8; font-size: 13px;");
        pLay->addWidget(m_prevNameLbl);
        m_prevImgLbl = new QLabel();
        m_prevImgLbl->setAlignment(Qt::AlignCenter);
        m_prevImgLbl->setMinimumHeight(140);
        m_prevImgLbl->setStyleSheet("background: rgba(10,13,22,180); border-radius: 10px; border: 1px solid rgba(255,255,255,14);");
        pLay->addWidget(m_prevImgLbl);
        m_prevText = new QPlainTextEdit();
        m_prevText->setReadOnly(true);
        m_prevText->setStyleSheet("background: rgba(10,13,22,200); color: #dce3f5; border: 1px solid rgba(255,255,255,16); border-radius: 10px; font-family: monospace; font-size: 11px; padding: 6px;");
        m_prevText->hide();
        pLay->addWidget(m_prevText, 1);
        m_prevMetaLbl = new QLabel();
        m_prevMetaLbl->setWordWrap(true);
        m_prevMetaLbl->setObjectName("Muted");
        pLay->addWidget(m_prevMetaLbl);
        pLay->addStretch(0);
        m_previewCard->hide();
        splitRow->addWidget(m_previewCard);

        bLay->addLayout(splitRow, 1);

        auto* hiddenSc = new QShortcut(QKeySequence("Ctrl+H"), this);
        connect(hiddenSc, &QShortcut::activated, m_hiddenBtn, &QPushButton::toggle);
        auto* previewSc = new QShortcut(QKeySequence(Qt::Key_Space), this);
        connect(previewSc, &QShortcut::activated, this, [this]() {
            if (!m_filter->hasFocus()) m_previewBtn->toggle();
        });

        // Live Inspector Card strip at bottom
        auto* inspector = new design::GlassCard(12);
        auto* iLay = new QHBoxLayout(inspector);
        iLay->setContentsMargins(14, 9, 14, 9);
        iLay->setSpacing(12);
        m_inspIcon = new QLabel();
        m_inspIcon->setFixedSize(26, 26);
        iLay->addWidget(m_inspIcon);
        m_inspTitle = new QLabel();
        m_inspTitle->setStyleSheet("font-weight: 600; color: #e8ecf8;");
        iLay->addWidget(m_inspTitle);
        m_inspMeta = new QLabel();
        m_inspMeta->setObjectName("Muted");
        iLay->addWidget(m_inspMeta, 1);
        m_clipLbl = new QLabel();
        m_clipLbl->setStyleSheet("color: #7dcfff; font-size: 12px; font-weight: 600;");
        iLay->addWidget(m_clipLbl);
        bLay->addWidget(inspector);

        mLay->addWidget(bodyWrap, 1);
        root->addWidget(main, 1);

        navigate(QDir(startPath).exists() ? QDir(startPath).absolutePath() : home);
    }

private:
    QPushButton* makeToolBtn(const QString& text, const QString& tip) {
        auto* b = new QPushButton(text);
        b->setFixedSize(34, 32);
        b->setToolTip(tip);
        b->setCursor(Qt::PointingHandCursor);
        b->setStyleSheet("padding: 0; font-size: 14px;");
        return b;
    }

    void rebuildBreadcrumbs() {
        while (QLayoutItem* item = m_crumbLayout->takeAt(0)) {
            if (QWidget* w = item->widget()) w->deleteLater();
            delete item;
        }
        const QStringList parts = m_current.split('/', Qt::SkipEmptyParts);
        QString acc = "/";
        auto addSeg = [this](const QString& label, const QString& target, bool last) {
            auto* btn = new QPushButton(label);
            btn->setCursor(Qt::PointingHandCursor);
            btn->setStyleSheet(QStringLiteral(
                "QPushButton { background: %1; color: %2; border: none; border-radius: 6px; padding: 3px 8px; font-size: 12px; font-weight: %3; }"
                "QPushButton:hover { background: rgba(125,207,255,34); color: #e8ecf8; }")
                .arg(last ? "rgba(125,207,255,32)" : "transparent")
                .arg(last ? "#e8ecf8" : "#8b95b8")
                .arg(last ? "600" : "500"));
            connect(btn, &QPushButton::clicked, this, [this, target]() { navigate(target); });
            m_crumbLayout->addWidget(btn);
        };
        if (parts.isEmpty()) {
            addSeg("/", "/", true);
        } else {
            addSeg("/", "/", false);
            const qsizetype startIdx = qMax<qsizetype>(0, parts.size() - 4);
            for (qsizetype i = 0; i < parts.size(); ++i) {
                acc += (acc == "/" ? "" : "/") + parts[i];
                if (i < startIdx) continue;
                auto* sep = new QLabel("›");
                sep->setStyleSheet("color: #667091; padding: 0 2px;");
                m_crumbLayout->addWidget(sep);
                addSeg(parts[i], acc, i == parts.size() - 1);
            }
        }
        m_crumbLayout->addStretch(1);
    }

    void navigate(const QString& path, bool pushHist = true) {
        m_current = QDir(path).absolutePath();
        if (pushHist) {
            while (m_histIdx + 1 < m_history.size()) m_history.removeLast();
            m_history.push_back(m_current);
            m_histIdx = static_cast<int>(m_history.size()) - 1;
        }
        m_backBtn->setEnabled(m_histIdx > 0);
        m_fwdBtn->setEnabled(m_histIdx + 1 < m_history.size());
        for (const auto& [btn, p] : m_placeButtons) {
            btn->setChecked(QDir(p).absolutePath() == m_current);
        }
        if (m_emptyTrashBtn) m_emptyTrashBtn->setVisible(inTrash());
        rebuildBreadcrumbs();
        updateStorage();
        refresh();
    }

    bool inTrash() const {
        return QDir(m_current).absolutePath() == QDir(trashFilesDir()).absolutePath();
    }

    void goBack() { if (m_histIdx > 0) { --m_histIdx; navigate(m_history[m_histIdx], false); } }
    void goForward() { if (m_histIdx + 1 < m_history.size()) { ++m_histIdx; navigate(m_history[m_histIdx], false); } }

    void updateStorage() {
        QStorageInfo st(m_current);
        if (st.isValid() && st.bytesTotal() > 0) {
            const int pct = static_cast<int>(100.0 * (st.bytesTotal() - st.bytesAvailable()) / st.bytesTotal());
            m_diskBar->setValue(qBound(0, pct, 100));
            m_diskPctLbl->setText(QStringLiteral("%1% used").arg(pct));
            m_diskLbl->setText(QStringLiteral("%1 free of %2")
                                   .arg(formatBytes(st.bytesAvailable()), formatBytes(st.bytesTotal())));
        } else {
            m_diskBar->setValue(0);
            m_diskPctLbl->setText("--");
            m_diskLbl->setText("Unavailable");
        }
    }

    void refresh() {
        const QString filt = m_filter->text().trimmed();
        m_entries.clear();
        m_table->setRowCount(0);

        bool usedBlood = false;
        const QString bloodBin = QStringLiteral("/usr/local/bin/coustom-files-list");
        if (QFileInfo::exists(bloodBin)) {
            QStringList args;
            if (!filt.isEmpty()) args << "--filter" << filt;
            args << m_current;
            QProcess proc;
            proc.start(bloodBin, args);
            if (proc.waitForFinished(2500) && proc.exitCode() == 0) {
                const QJsonDocument doc = QJsonDocument::fromJson(proc.readAllStandardOutput());
                if (doc.isArray()) {
                    usedBlood = true;
                    const QJsonArray arr = doc.array();
                    for (int i = 0; i < arr.size(); ++i) {
                        const QJsonObject o = arr[i].toObject();
                        const QString name = o["name"].toString();
                        if (!m_showHidden && name.startsWith('.')) continue;
                        const int row = m_table->rowCount();
                        m_table->insertRow(row);
                        const QString path = o["path"].toString();
                        const QFileInfo info(path);
                        m_entries.push_back(info);
                        const bool isDir = o["is_dir"].toBool();
                        const qint64 sz = static_cast<qint64>(o["size"].toDouble());
                        const qint64 modS = static_cast<qint64>(o["modified_s"].toDouble());
                        auto* nameItem = new QTableWidgetItem(" " + name);
                        nameItem->setIcon(fileIconFor(info));
                        auto* sizeItem = new QTableWidgetItem(isDir ? "—" : formatBytes(sz));
                        sizeItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                        auto* modItem = new QTableWidgetItem(QDateTime::fromSecsSinceEpoch(modS).toString("MMM d, yyyy  HH:mm"));
                        auto* typeItem = new QTableWidgetItem(o["kind"].toString());
                        typeItem->setForeground(QColor(design::kFgMuted));
                        m_table->setItem(row, 0, nameItem);
                        m_table->setItem(row, 1, sizeItem);
                        m_table->setItem(row, 2, modItem);
                        m_table->setItem(row, 3, typeItem);
                        m_table->setRowHeight(row, 38);
                    }
                }
            }
        }
        if (!usedBlood) {
            QDir dir(m_current);
            const QString fl = filt.toLower();
            QDir::Filters flags = QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot;
            if (m_showHidden) flags |= QDir::Hidden;
            QFileInfoList entries = dir.entryInfoList(flags,
                                                      QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);
            for (const auto& info : entries) {
                if (!fl.isEmpty() && !info.fileName().toLower().contains(fl)) continue;
                m_entries.push_back(info);
            }
            QMimeDatabase mime;
            m_table->setRowCount(static_cast<int>(m_entries.size()));
            for (int i = 0; i < m_entries.size(); ++i) {
                const auto& info = m_entries[i];
                auto* nameItem = new QTableWidgetItem(" " + info.fileName());
                nameItem->setIcon(fileIconFor(info));
                auto* sizeItem = new QTableWidgetItem(info.isDir() ? "—" : formatBytes(info.size()));
                sizeItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                auto* modItem = new QTableWidgetItem(info.lastModified().toString("MMM d, yyyy  HH:mm"));
                const QString kind = info.isDir() ? "Folder" : mime.mimeTypeForFile(info).comment();
                auto* typeItem = new QTableWidgetItem(kind.isEmpty() ? "File" : kind);
                typeItem->setForeground(QColor(design::kFgMuted));
                m_table->setItem(i, 0, nameItem);
                m_table->setItem(i, 1, sizeItem);
                m_table->setItem(i, 2, modItem);
                m_table->setItem(i, 3, typeItem);
                m_table->setRowHeight(i, 38);
            }
        }
        if (!m_entries.isEmpty()) m_table->setCurrentCell(0, 0);
        updateInspector();
        m_clipLbl->setText(m_clipPath.isEmpty()
            ? ""
            : QStringLiteral("%1: %2").arg(m_clipCut ? "Cut" : "Copied", QFileInfo(m_clipPath).fileName()));
    }

    void updateInspector() {
        const QFileInfo info = selectedInfo();
        if (!info.exists()) {
            m_inspIcon->setPixmap(icons::files(24).pixmap(24, 24));
            m_inspTitle->setText(QFileInfo(m_current).fileName().isEmpty() ? "/" : QFileInfo(m_current).fileName());
            m_inspMeta->setText(QStringLiteral("  %1 item%2").arg(m_entries.size()).arg(m_entries.size() == 1 ? "" : "s"));
            if (m_previewCard && m_previewCard->isVisible()) updatePreview();
            return;
        }
        m_inspIcon->setPixmap(fileIconFor(info).pixmap(24, 24));
        m_inspTitle->setText(info.fileName());
        const QString perms = QStringLiteral("%1%2%3")
            .arg(info.isReadable() ? "r" : "-")
            .arg(info.isWritable() ? "w" : "-")
            .arg(info.isExecutable() ? "x" : "-");
        m_inspMeta->setText(QStringLiteral("  ·  %1  ·  %2  ·  Modified %3")
                                .arg(info.isDir() ? "Folder" : formatBytes(info.size()))
                                .arg(perms)
                                .arg(info.lastModified().toString("MMM d, HH:mm")));
        if (m_previewCard && m_previewCard->isVisible()) updatePreview();
    }

    void updatePreview() {
        const QFileInfo info = selectedInfo();
        if (!info.exists()) {
            m_prevNameLbl->setText("No selection");
            m_prevImgLbl->setPixmap(icons::files(48).pixmap(48, 48));
            m_prevImgLbl->show();
            m_prevText->hide();
            m_prevMetaLbl->setText("Select a file to preview.");
            return;
        }
        m_prevNameLbl->setText(info.fileName());
        if (info.isDir()) {
            QDir d(info.absoluteFilePath());
            const auto count = d.entryList(QDir::AllEntries | QDir::NoDotAndDotDot).size();
            m_prevImgLbl->setPixmap(icons::files(56).pixmap(56, 56));
            m_prevImgLbl->show();
            m_prevText->hide();
            m_prevMetaLbl->setText(QStringLiteral("Folder · %1 item%2\nModified %3")
                .arg(count).arg(count == 1 ? "" : "s")
                .arg(info.lastModified().toString("MMM d, yyyy  HH:mm")));
            return;
        }
        if (isPreviewImage(info)) {
            QPixmap pm(info.absoluteFilePath());
            if (!pm.isNull()) {
                m_prevImgLbl->setPixmap(pm.scaled(252, 220, Qt::KeepAspectRatio, Qt::SmoothTransformation));
                m_prevImgLbl->show();
                m_prevText->hide();
                m_prevMetaLbl->setText(QStringLiteral("%1 × %2 px · %3")
                    .arg(pm.width()).arg(pm.height()).arg(formatBytes(info.size())));
                return;
            }
        }
        QMimeDatabase mime;
        if (isPreviewText(info, mime)) {
            QFile f(info.absoluteFilePath());
            if (f.open(QIODevice::ReadOnly)) {
                constexpr qint64 kCap = 32768;
                const QByteArray raw = f.read(kCap);
                m_prevText->setPlainText(QString::fromUtf8(raw));
                m_prevText->show();
                m_prevImgLbl->hide();
                m_prevMetaLbl->setText(QStringLiteral("%1%2")
                    .arg(formatBytes(info.size()),
                         info.size() > kCap ? "  (first 32 KiB)" : ""));
                return;
            }
        }
        m_prevImgLbl->setPixmap(fileIconFor(info).pixmap(56, 56));
        m_prevImgLbl->show();
        m_prevText->hide();
        m_prevMetaLbl->setText(QStringLiteral("%1\n%2\nModified %3")
            .arg(mime.mimeTypeForFile(info).name(),
                 formatBytes(info.size()),
                 info.lastModified().toString("MMM d, yyyy  HH:mm")));
    }

    void emptyTrash() {
        if (QMessageBox::question(this, "Empty Trash",
                "Permanently delete every item in Trash?",
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
        QDir filesDir(trashFilesDir());
        for (const QFileInfo& item : filesDir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden)) {
            if (item.isDir()) QDir(item.absoluteFilePath()).removeRecursively();
            else QFile::remove(item.absoluteFilePath());
        }
        QDir infoDir(trashInfoDir());
        for (const QFileInfo& item : infoDir.entryInfoList(QDir::Files | QDir::Hidden)) {
            QFile::remove(item.absoluteFilePath());
        }
        refresh();
    }

    QFileInfo selectedInfo() const {
        const int row = m_table->currentRow();
        return (row >= 0 && row < m_entries.size()) ? m_entries[row] : QFileInfo();
    }

    void openRow(int row) {
        if (row < 0 || row >= m_entries.size()) return;
        const auto& info = m_entries[row];
        if (info.isDir()) {
            navigate(info.absoluteFilePath());
        } else if (isPreviewImage(info) && QFileInfo::exists("/usr/local/bin/coustom-viewer")) {
            QProcess::startDetached("/usr/local/bin/coustom-viewer", {info.absoluteFilePath()});
        } else if ((info.suffix().compare("exe", Qt::CaseInsensitive) == 0 ||
                    info.suffix().compare("msi", Qt::CaseInsensitive) == 0) &&
                   QFileInfo::exists("/usr/local/bin/coustom-run-exe")) {
            QProcess::startDetached("/usr/local/bin/coustom-run-exe", {info.absoluteFilePath()});
        } else if (info.suffix().compare("apk", Qt::CaseInsensitive) == 0 &&
                   QFileInfo::exists("/usr/local/bin/coustom-run-apk")) {
            QProcess::startDetached("/usr/local/bin/coustom-run-apk", {info.absoluteFilePath()});
        } else {
            QProcess::startDetached("xdg-open", {info.absoluteFilePath()});
        }
    }

    void createFolder() {
        bool ok = false;
        const QString name = QInputDialog::getText(this, "New Folder", "Folder name:", QLineEdit::Normal, "New Folder", &ok);
        if (!ok || name.trimmed().isEmpty()) return;
        if (!QDir(m_current).mkdir(name.trimmed())) QMessageBox::warning(this, "New Folder", "Could not create folder.");
        refresh();
    }

    void showContextMenu(const QPoint& pos) {
        QMenu menu(this);
        const QFileInfo info = selectedInfo();
        if (info.exists()) {
            connect(menu.addAction("Open"), &QAction::triggered, this, [this]() { openRow(m_table->currentRow()); });
            menu.addSeparator();
            connect(menu.addAction("Copy"), &QAction::triggered, this, [this, info]() { m_clipPath = info.absoluteFilePath(); m_clipCut = false; refresh(); });
            connect(menu.addAction("Cut"), &QAction::triggered, this, [this, info]() { m_clipPath = info.absoluteFilePath(); m_clipCut = true; refresh(); });
            connect(menu.addAction("Rename…"), &QAction::triggered, this, [this, info]() {
                bool ok = false;
                const QString n = QInputDialog::getText(this, "Rename", "New name:", QLineEdit::Normal, info.fileName(), &ok);
                if (!ok || n.trimmed().isEmpty() || n == info.fileName()) return;
                if (!QFile::rename(info.absoluteFilePath(), QDir(m_current).filePath(n.trimmed())))
                    QMessageBox::warning(this, "Rename", "Could not rename item.");
                refresh();
            });
            if (inTrash()) {
                connect(menu.addAction("Restore"), &QAction::triggered, this, [this, info]() {
                    QString err;
                    if (!restoreFromTrash(info, &err)) QMessageBox::warning(this, "Restore", err);
                    refresh();
                });
            } else {
                connect(menu.addAction("Move to Trash"), &QAction::triggered, this, [this, info]() {
                    QString err;
                    if (!moveToTrash(info, &err)) QMessageBox::warning(this, "Move to Trash", err);
                    refresh();
                });
            }
            connect(menu.addAction("Delete Permanently"), &QAction::triggered, this, [this, info]() {
                if (QMessageBox::question(this, "Delete", QStringLiteral("Permanently delete \"%1\"?").arg(info.fileName()),
                        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
                bool ok = info.isDir() ? QDir(info.absoluteFilePath()).removeRecursively() : QFile::remove(info.absoluteFilePath());
                if (ok && inTrash()) QFile::remove(QDir(trashInfoDir()).filePath(info.fileName() + ".trashinfo"));
                if (!ok) QMessageBox::warning(this, "Delete", "Could not delete item.");
                refresh();
            });
            menu.addSeparator();
        }
        QAction* pasteAct = menu.addAction("Paste");
        pasteAct->setEnabled(!m_clipPath.isEmpty() && QFileInfo::exists(m_clipPath));
        connect(pasteAct, &QAction::triggered, this, [this]() {
            const QString dst = QDir(m_current).filePath(QFileInfo(m_clipPath).fileName());
            bool ok = false;
            if (m_clipCut) {
                ok = QFile::rename(m_clipPath, dst);
                if (!ok) {
                    ok = copyPathRecursive(m_clipPath, dst);
                    if (ok) { if (QFileInfo(m_clipPath).isDir()) QDir(m_clipPath).removeRecursively(); else QFile::remove(m_clipPath); }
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
    QHBoxLayout* m_crumbLayout = nullptr;
    QLineEdit* m_filter = nullptr;
    QPushButton* m_backBtn = nullptr;
    QPushButton* m_fwdBtn = nullptr;
    QPushButton* m_upBtn = nullptr;
    QPushButton* m_hiddenBtn = nullptr;
    QPushButton* m_previewBtn = nullptr;
    QPushButton* m_emptyTrashBtn = nullptr;
    QTableWidget* m_table = nullptr;
    design::GlassCard* m_previewCard = nullptr;
    QLabel* m_prevNameLbl = nullptr;
    QLabel* m_prevImgLbl = nullptr;
    QPlainTextEdit* m_prevText = nullptr;
    QLabel* m_prevMetaLbl = nullptr;
    QProgressBar* m_diskBar = nullptr;
    QLabel* m_diskPctLbl = nullptr;
    QLabel* m_diskLbl = nullptr;
    QLabel* m_inspIcon = nullptr;
    QLabel* m_inspTitle = nullptr;
    QLabel* m_inspMeta = nullptr;
    QLabel* m_clipLbl = nullptr;
    QString m_clipPath;
    bool m_clipCut = false;
    bool m_showHidden = false;
};

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("Files");
    FilesWindow win(argc > 1 ? QString::fromLocal8Bit(argv[1]) : QDir::homePath());
    win.show();
    return app.exec();
}
