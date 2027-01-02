#include "../blood.hpp"
#include "../design.hpp"
#include "../icons.hpp"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollArea>
#include <QSet>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

using namespace coustom;

namespace {

QString notesDir() {
    const QString d = QDir::homePath() + "/.local/share/coustom-notes";
    QDir().mkpath(d);
    return d;
}

// Rich handcrafted sidebar note card with active cyan left indicator bar.
class NoteCard : public QPushButton {
public:
    NoteCard(const QString& title, const QString& snippet, const QString& when, bool active, bool pinned)
        : m_title(title), m_snippet(snippet), m_when(when), m_active(active), m_pinned(pinned) {
        setFixedHeight(74);
        setCursor(Qt::PointingHandCursor);
        setStyleSheet("background: transparent; border: none;");
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(rect()).adjusted(1, 1, -2, -1);
        p.setClipRect(rect());

        if (m_active) {
            QLinearGradient bg(r.left(), 0, r.right(), 0);
            bg.setColorAt(0.0, QColor(125, 207, 255, 42));
            bg.setColorAt(1.0, QColor(125, 207, 255, 16));
            p.setBrush(bg);
            p.setPen(QPen(QColor(125, 207, 255, 105), 1.0));
            p.drawRoundedRect(r, 12, 12);

            // Luminous left accent bar
            QLinearGradient bar(0, r.top() + 12, 0, r.bottom() - 12);
            bar.setColorAt(0.0, QColor(design::kAccent));
            bar.setColorAt(1.0, QColor(design::kAccentAlt));
            p.setPen(Qt::NoPen);
            p.setBrush(bar);
            p.drawRoundedRect(QRectF(r.left() + 4, r.top() + 14, 3.0, r.height() - 28), 1.5, 1.5);
        } else {
            p.setBrush(underMouse() ? QColor(255, 255, 255, 14) : QColor(255, 255, 255, 6));
            p.setPen(QPen(QColor(255, 255, 255, underMouse() ? 24 : 10), 1.0));
            p.drawRoundedRect(r, 12, 12);
        }

        const qreal tx = r.left() + 14;
        const qreal tw = r.width() - 34;
        QFont f = p.font();
        f.setPixelSize(13); f.setBold(true); p.setFont(f);
        p.setPen(QColor(design::kFgPrimary));
        const QFontMetrics fmT(f);
        p.drawText(QRectF(tx, r.top() + 10, tw, 18), Qt::AlignLeft | Qt::AlignVCenter,
                   fmT.elidedText(m_title, Qt::ElideRight, qRound(tw)));

        f.setPixelSize(11); f.setBold(false); p.setFont(f);
        p.setPen(QColor(design::kFgSecondary));
        const QFontMetrics fmS(f);
        p.drawText(QRectF(tx, r.top() + 31, tw, 16), Qt::AlignLeft | Qt::AlignVCenter,
                   fmS.elidedText(m_snippet.isEmpty() ? "No additional text" : m_snippet, Qt::ElideRight, qRound(tw)));

        f.setPixelSize(10); p.setFont(f);
        p.setPen(QColor(design::kFgMuted));
        p.drawText(QRectF(tx, r.top() + 50, tw, 14), Qt::AlignLeft | Qt::AlignVCenter, m_when);

        if (m_pinned) {
            f.setPixelSize(12); f.setBold(true); p.setFont(f);
            p.setPen(QColor(design::kAccent));
            p.drawText(QRectF(r.right() - 24, r.top() + 10, 16, 16), Qt::AlignCenter, "★");
        }
    }

private:
    QString m_title, m_snippet, m_when;
    bool m_active = false;
    bool m_pinned = false;
};

class NotesWindow : public QWidget {
public:
    NotesWindow() {
        blood::BloodClient client;
        const auto cfg = client.loadConfig();
        design::applyGlassWindow(this, cfg.accent);
        setWindowTitle("Notes — Coustom OS");
        setWindowIcon(icons::notes(32));
        resize(960, 620);

        auto* root = new QHBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        // Sidebar (L1 navigation rail)
        auto* side = new QWidget();
        side->setObjectName("Sidebar");
        side->setFixedWidth(284);
        auto* sLay = new QVBoxLayout(side);
        sLay->setContentsMargins(14, 18, 14, 14);
        sLay->setSpacing(10);

        auto* head = new QHBoxLayout();
        head->setSpacing(10);
        auto* ico = new QLabel();
        ico->setPixmap(icons::notes(26).pixmap(26, 26));
        head->addWidget(ico);
        auto* brand = new QLabel("Notes");
        brand->setStyleSheet("font-size: 17px; font-weight: 700; color: #e8ecf8;");
        head->addWidget(brand);
        head->addStretch(1);
        auto* newBtn = new QPushButton("+ New");
        newBtn->setObjectName("Primary");
        newBtn->setCursor(Qt::PointingHandCursor);
        connect(newBtn, &QPushButton::clicked, this, [this]() { createNote(); });
        head->addWidget(newBtn);
        sLay->addLayout(head);

        m_search = new QLineEdit();
        m_search->setPlaceholderText("Search notes…");
        m_search->addAction(icons::search(QColor(design::kFgMuted), 14), QLineEdit::LeadingPosition);
        connect(m_search, &QLineEdit::textChanged, this, [this]() { reloadList(); });
        sLay->addWidget(m_search);

        auto* countRow = new QHBoxLayout();
        m_countLbl = new QLabel("NOTES");
        m_countLbl->setObjectName("Overline");
        countRow->addWidget(m_countLbl);
        countRow->addStretch(1);
        sLay->addLayout(countRow);

        auto* listScroll = new QScrollArea();
        listScroll->setWidgetResizable(true);
        listScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* listHost = new QWidget();
        listHost->setStyleSheet("background: transparent;");
        m_listLay = new QVBoxLayout(listHost);
        m_listLay->setContentsMargins(0, 0, 2, 0);
        m_listLay->setSpacing(8);
        m_listLay->setAlignment(Qt::AlignTop);
        listScroll->setWidget(listHost);
        sLay->addWidget(listScroll, 1);

        root->addWidget(side);

        // Centered reading/writing pane (optimal measure maxWidth = 660 px ~ 68 ch)
        auto* mainWrap = new QWidget();
        auto* mwLay = new QVBoxLayout(mainWrap);
        mwLay->setContentsMargins(24, 18, 24, 16);
        mwLay->setSpacing(12);

        // Formatting toolbar
        auto* tbar = new design::GlassCard(12);
        auto* tbLay = new QHBoxLayout(tbar);
        tbLay->setContentsMargins(10, 6, 10, 6);
        tbLay->setSpacing(4);
        auto addFmt = [this, tbLay](const QString& label, const QString& prefix, const QString& suffix = {}) {
            auto* b = new QPushButton(label);
            b->setObjectName("Ghost");
            b->setFixedHeight(28);
            b->setCursor(Qt::PointingHandCursor);
            b->setStyleSheet("QPushButton { background: transparent; color: #b4bdd8; border: none; border-radius: 6px; padding: 0 9px; font-weight: 600; font-size: 12px; }"
                             "QPushButton:hover { background: rgba(125,207,255,34); color: #e8ecf8; }");
            connect(b, &QPushButton::clicked, this, [this, prefix, suffix]() {
                QTextCursor c = m_editor->textCursor();
                const QString sel = c.selectedText();
                c.insertText(prefix + sel + suffix);
                m_editor->setFocus();
            });
            tbLay->addWidget(b);
        };
        addFmt("H1", "# ");
        addFmt("B", "**", "**");
        addFmt("I", "_", "_");
        addFmt("• List", "- ");
        addFmt("☐ Task", "- [ ] ");
        addFmt("`Code`", "`", "`");
        tbLay->addStretch(1);

        auto addModeBtn = [this, tbLay](const QString& label, int mode) {
            auto* b = new QPushButton(label);
            b->setCheckable(true);
            b->setChecked(mode == m_viewMode);
            b->setFixedHeight(28);
            b->setCursor(Qt::PointingHandCursor);
            b->setStyleSheet(
                "QPushButton { background: transparent; color: #9aa3c2; border: 1px solid transparent; border-radius: 6px; padding: 0 9px; font-weight: 600; font-size: 11px; }"
                "QPushButton:checked { background: rgba(125,207,255,38); color: #e8ecf8; border-color: rgba(125,207,255,100); }"
                "QPushButton:hover { background: rgba(125,207,255,22); color: #e8ecf8; }");
            connect(b, &QPushButton::clicked, this, [this, mode]() { setViewMode(mode); });
            tbLay->addWidget(b);
            m_modeBtns.push_back(b);
        };
        addModeBtn("Edit", 0);
        addModeBtn("Split", 1);
        addModeBtn("Preview", 2);

        m_pinBtn = new QPushButton("☆ Pin");
        m_pinBtn->setFixedHeight(28);
        m_pinBtn->setCursor(Qt::PointingHandCursor);
        m_pinBtn->setStyleSheet("QPushButton { background: transparent; color: #b4bdd8; border: none; border-radius: 6px; padding: 0 9px; font-weight: 600; font-size: 12px; }"
                                "QPushButton:hover { background: rgba(125,207,255,34); color: #e8ecf8; }");
        connect(m_pinBtn, &QPushButton::clicked, this, [this]() { togglePinCurrent(); });
        tbLay->addWidget(m_pinBtn);

        auto* exportBtn = new QPushButton("Export");
        exportBtn->setFixedHeight(28);
        exportBtn->setCursor(Qt::PointingHandCursor);
        exportBtn->setStyleSheet("QPushButton { background: transparent; color: #b4bdd8; border: none; border-radius: 6px; padding: 0 9px; font-weight: 600; font-size: 12px; }"
                                 "QPushButton:hover { background: rgba(125,207,255,34); color: #e8ecf8; }");
        connect(exportBtn, &QPushButton::clicked, this, [this]() { exportCurrent(); });
        tbLay->addWidget(exportBtn);

        auto* delBtn = new QPushButton("Delete");
        delBtn->setObjectName("Danger");
        delBtn->setFixedHeight(28);
        delBtn->setCursor(Qt::PointingHandCursor);
        delBtn->setStyleSheet("padding: 0 12px; font-size: 12px;");
        connect(delBtn, &QPushButton::clicked, this, [this]() { deleteCurrent(); });
        tbLay->addWidget(delBtn);
        mwLay->addWidget(tbar);

        // Elevated paper reading surface
        auto* paper = new design::GlassCard(16);
        auto* pLay = new QVBoxLayout(paper);
        pLay->setContentsMargins(28, 22, 28, 18);
        pLay->setSpacing(10);

        m_titleEdit = new QLineEdit();
        m_titleEdit->setPlaceholderText("Note title…");
        m_titleEdit->setStyleSheet("font-size: 23px; font-weight: 700; color: #e8ecf8; background: transparent; border: none; padding: 0;");
        connect(m_titleEdit, &QLineEdit::textEdited, this, [this]() {
            if (m_viewMode != 0) renderPreview();
            scheduleSave();
        });
        pLay->addWidget(m_titleEdit);

        auto* div = new QFrame();
        div->setFixedHeight(1);
        div->setStyleSheet("background: rgba(255,255,255,18); border: none;");
        pLay->addWidget(div);

        auto* contentRow = new QHBoxLayout();
        contentRow->setSpacing(18);

        m_editor = new QPlainTextEdit();
        m_editor->setPlaceholderText("Start writing your thoughts, ideas, or Blood snippets…");
        m_editor->setStyleSheet("background: transparent; border: none; font-size: 14px; color: #dce3f5; padding: 4px 0;");
        connect(m_editor, &QPlainTextEdit::textChanged, this, [this]() {
            updateStats();
            if (m_viewMode != 0) renderPreview();
            if (!m_loading) scheduleSave();
        });
        contentRow->addWidget(m_editor, 1);

        m_preview = new QTextBrowser();
        m_preview->setOpenExternalLinks(false);
        m_preview->setOpenLinks(false);
        m_preview->setStyleSheet("QTextBrowser { background: rgba(10,13,22,120); border: 1px solid rgba(255,255,255,14); border-radius: 10px; color: #dce3f5; padding: 12px; font-size: 14px; }");
        m_preview->document()->setDefaultStyleSheet(
            "h1, h2, h3 { color: #e8ecf8; margin-top: 10px; }"
            "code { background-color: #1c2235; color: #7dcfff; padding: 2px 4px; }"
            "pre { background-color: #101524; color: #dce3f5; padding: 8px; }"
            "a { color: #7dcfff; }"
            "blockquote { color: #9aa3c2; margin-left: 12px; }");
        m_preview->hide();
        contentRow->addWidget(m_preview, 1);

        pLay->addLayout(contentRow, 1);

        mwLay->addWidget(paper, 1);

        // Status footer with live dot
        auto* foot = new QHBoxLayout();
        m_statsLbl = new QLabel("0 words  ·  0 chars");
        m_statsLbl->setObjectName("Muted");
        foot->addWidget(m_statsLbl);
        foot->addStretch(1);
        m_saveDot = new QLabel("●");
        m_saveDot->setStyleSheet("color: #73daca; font-size: 10px;");
        foot->addWidget(m_saveDot);
        m_saveLbl = new QLabel("Saved");
        m_saveLbl->setObjectName("Muted");
        foot->addWidget(m_saveLbl);
        mwLay->addLayout(foot);

        root->addWidget(mainWrap, 1);

        m_saveTimer = new QTimer(this);
        m_saveTimer->setSingleShot(true);
        m_saveTimer->setInterval(450);
        connect(m_saveTimer, &QTimer::timeout, this, [this]() { saveCurrent(); });

        loadPins();
        ensureSeedNote();
        reloadList();
        if (!m_paths.isEmpty()) openPath(m_paths.first());
    }

private:
    QString pinsFile() const { return QDir(notesDir()).filePath(".pins.json"); }

    void loadPins() {
        m_pins.clear();
        QFile f(pinsFile());
        if (!f.open(QIODevice::ReadOnly)) return;
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        if (!doc.isArray()) return;
        for (const QJsonValue& v : doc.array()) {
            const QString s = v.toString();
            if (!s.isEmpty()) m_pins.insert(s);
        }
    }

    void savePins() const {
        QJsonArray arr;
        for (const QString& s : m_pins) arr.push_back(s);
        QSaveFile f(pinsFile());
        if (f.open(QIODevice::WriteOnly)) {
            f.write(QJsonDocument(arr).toJson(QJsonDocument::Compact));
            f.commit();
        }
    }

    bool isPinned(const QString& path) const {
        return m_pins.contains(QFileInfo(path).fileName());
    }

    void updatePinButton() {
        if (!m_pinBtn) return;
        const bool pinned = !m_currentPath.isEmpty() && isPinned(m_currentPath);
        m_pinBtn->setText(pinned ? "★ Pinned" : "☆ Pin");
        m_pinBtn->setStyleSheet(pinned
            ? "QPushButton { background: rgba(125,207,255,32); color: #7dcfff; border: 1px solid rgba(125,207,255,95); border-radius: 6px; padding: 0 9px; font-weight: 600; font-size: 12px; }"
            : "QPushButton { background: transparent; color: #b4bdd8; border: none; border-radius: 6px; padding: 0 9px; font-weight: 600; font-size: 12px; }"
              "QPushButton:hover { background: rgba(125,207,255,34); color: #e8ecf8; }");
    }

    void togglePinCurrent() {
        if (m_currentPath.isEmpty()) return;
        const QString key = QFileInfo(m_currentPath).fileName();
        if (m_pins.contains(key)) m_pins.remove(key);
        else m_pins.insert(key);
        savePins();
        updatePinButton();
        reloadList();
    }

    void setViewMode(int mode) {
        m_viewMode = mode;
        for (int i = 0; i < m_modeBtns.size(); ++i) m_modeBtns[i]->setChecked(i == mode);
        m_editor->setVisible(mode == 0 || mode == 1);
        m_preview->setVisible(mode == 1 || mode == 2);
        if (mode != 0) renderPreview();
    }

    void renderPreview() {
        if (!m_preview) return;
        const QString title = m_titleEdit->text().trimmed();
        const QString md = (title.isEmpty() ? QString() : ("# " + title + "\n\n")) + m_editor->toPlainText();
        m_preview->setMarkdown(md);
    }

    void exportCurrent() {
        if (m_currentPath.isEmpty()) return;
        const QString suggested = QDir::homePath() + "/" + (m_titleEdit->text().trimmed().isEmpty() ? "note" : m_titleEdit->text().trimmed().replace('/', '-')) + ".md";
        const QString outPath = QFileDialog::getSaveFileName(
            this, "Export Note", suggested, "Markdown (*.md);;HTML (*.html)");
        if (outPath.isEmpty()) return;
        const QString title = m_titleEdit->text().trimmed().isEmpty() ? "Untitled Note" : m_titleEdit->text().trimmed();
        const QString md = "# " + title + "\n\n" + m_editor->toPlainText();
        QByteArray outBytes;
        if (outPath.endsWith(".html", Qt::CaseInsensitive)) {
            QTextDocument doc;
            doc.setMarkdown(md);
            outBytes = doc.toHtml().toUtf8();
        } else {
            outBytes = md.toUtf8();
        }
        QSaveFile f(outPath);
        if (!f.open(QIODevice::WriteOnly) || f.write(outBytes) < 0 || !f.commit()) {
            QMessageBox::warning(this, "Export Note", "Could not write exported file.");
        }
    }
    void ensureSeedNote() {
        QDir d(notesDir());
        if (!d.entryList({"*.md"}, QDir::Files).isEmpty()) return;
        QSaveFile f(d.filePath("welcome.md"));
        if (f.open(QIODevice::WriteOnly)) {
            f.write("# Welcome to Coustom OS Notes\n\nEverything saves atomically to ~/.local/share/coustom-notes/.\n\n- Try the Markdown toolbar above\n- Click + New to start a fresh note\n- Use Search to filter across every line\n");
            f.commit();
        }
    }

    void reloadList() {
        while (QLayoutItem* item = m_listLay->takeAt(0)) {
            if (QWidget* w = item->widget()) w->deleteLater();
            delete item;
        }
        const QString q = m_search->text().trimmed();
        struct NoteMeta { QString path, title, snippet, when; bool pinned; };
        QVector<NoteMeta> items;

        bool usedBlood = false;
        const QString bloodBin = QStringLiteral("/usr/local/bin/coustom-notes-index");
        if (QFileInfo::exists(bloodBin)) {
            QStringList args = {"--dir", notesDir(), "list"};
            if (!q.isEmpty()) args << "--query" << q;
            QProcess proc;
            proc.start(bloodBin, args);
            if (proc.waitForFinished(2500) && proc.exitCode() == 0) {
                const QJsonDocument doc = QJsonDocument::fromJson(proc.readAllStandardOutput());
                if (doc.isArray()) {
                    usedBlood = true;
                    for (const auto& v : doc.array()) {
                        const QJsonObject o = v.toObject();
                        const QString path = o["path"].toString();
                        const qint64 modS = static_cast<qint64>(o["modified_s"].toDouble());
                        items.push_back({path, o["title"].toString(), o["snippet"].toString(),
                                         QDateTime::fromSecsSinceEpoch(modS).toString("MMM d  ·  HH:mm"),
                                         isPinned(path)});
                    }
                }
            }
        }
        if (!usedBlood) {
            const QString ql = q.toLower();
            QDir d(notesDir());
            const QFileInfoList files = d.entryInfoList({"*.md"}, QDir::Files, QDir::Time);
            for (const auto& info : files) {
                QFile f(info.absoluteFilePath());
                QString text;
                if (f.open(QIODevice::ReadOnly)) text = QString::fromUtf8(f.readAll());
                const QStringList lines = text.split('\n');
                const QString title = lines.value(0).remove(QRegularExpression("^#+\\s*")).trimmed();
                QString snippet;
                for (int i = 1; i < lines.size(); ++i) {
                    const QString cand = lines[i].trimmed();
                    if (!cand.isEmpty()) { snippet = cand; break; }
                }
                const QString shownTitle = title.isEmpty() ? info.baseName() : title;
                if (!ql.isEmpty() && !shownTitle.toLower().contains(ql) && !text.toLower().contains(ql)) continue;
                const QString path = info.absoluteFilePath();
                items.push_back({path, shownTitle, snippet,
                                 info.lastModified().toString("MMM d  ·  HH:mm"),
                                 isPinned(path)});
            }
        }

        std::stable_sort(items.begin(), items.end(), [](const NoteMeta& a, const NoteMeta& b) {
            return a.pinned && !b.pinned;
        });

        m_paths.clear();
        for (const auto& it : items) {
            m_paths.push_back(it.path);
            auto* card = new NoteCard(it.title, it.snippet, it.when, it.path == m_currentPath, it.pinned);
            const QString target = it.path;
            connect(card, &QPushButton::clicked, this, [this, target]() { openPath(target); });
            m_listLay->addWidget(card);
        }
        m_countLbl->setText(QStringLiteral("%1 NOTE%2").arg(m_paths.size()).arg(m_paths.size() == 1 ? "" : "S"));
    }

    void openPath(const QString& path) {
        if (!path.isEmpty() && path == m_currentPath && !m_loading) return;
        saveCurrent();
        m_loading = true;
        m_currentPath = path;
        QFile f(m_currentPath);
        QString raw;
        if (f.open(QIODevice::ReadOnly)) raw = QString::fromUtf8(f.readAll());
        const qsizetype nl = raw.indexOf('\n');
        m_titleEdit->setText((nl >= 0 ? raw.left(nl) : raw).remove(QRegularExpression("^#+\\s*")).trimmed());
        m_editor->setPlainText((nl >= 0 ? raw.mid(nl + 1) : QString()).trimmed());
        m_saveDot->setStyleSheet("color: #73daca; font-size: 10px;");
        m_saveLbl->setText("Saved");
        updatePinButton();
        updateStats();
        if (m_viewMode != 0) renderPreview();
        m_loading = false;
        reloadList();
    }

    void createNote() {
        saveCurrent();
        const QString path = QDir(notesDir()).filePath(QStringLiteral("note-%1.md").arg(QDateTime::currentMSecsSinceEpoch()));
        QSaveFile f(path);
        if (f.open(QIODevice::WriteOnly)) { f.write("# Untitled Note\n\n"); f.commit(); }
        openPath(path);
        m_titleEdit->selectAll();
        m_titleEdit->setFocus();
    }

    void scheduleSave() {
        m_dirty = true;
        m_saveDot->setStyleSheet("color: #e0af68; font-size: 10px;");
        m_saveLbl->setText("Saving…");
        m_saveTimer->start();
    }

    void saveCurrent() {
        if (!m_dirty || m_currentPath.isEmpty()) return;
        const QString title = m_titleEdit->text().trimmed().isEmpty() ? "Untitled Note" : m_titleEdit->text().trimmed();
        const QByteArray payload = ("# " + title + "\n\n" + m_editor->toPlainText()).toUtf8();
        bool saved = false;
        const QString bloodBin = QStringLiteral("/usr/local/bin/coustom-notes-index");
        if (QFileInfo::exists(bloodBin)) {
            QProcess proc;
            proc.start(bloodBin, {"save", m_currentPath});
            if (proc.waitForStarted(1500)) {
                proc.write(payload);
                proc.closeWriteChannel();
                saved = proc.waitForFinished(2500) && proc.exitCode() == 0;
            }
        }
        if (!saved) {
            QSaveFile f(m_currentPath);
            if (f.open(QIODevice::WriteOnly)) {
                f.write(payload);
                saved = f.commit();
            }
        }
        if (saved) {
            m_dirty = false;
            m_saveDot->setStyleSheet("color: #73daca; font-size: 10px;");
            m_saveLbl->setText("Saved " + QTime::currentTime().toString("HH:mm"));
            reloadList();
        }
    }

    void deleteCurrent() {
        if (m_currentPath.isEmpty()) return;
        if (QMessageBox::question(this, "Delete Note", "Delete this note permanently?",
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
        const QString removedKey = QFileInfo(m_currentPath).fileName();
        QFile::remove(m_currentPath);
        if (m_pins.remove(removedKey)) savePins();
        m_currentPath.clear();
        m_dirty = false;
        m_titleEdit->clear();
        m_loading = true; m_editor->clear(); m_loading = false;
        if (m_viewMode != 0) renderPreview();
        updatePinButton();
        reloadList();
        if (!m_paths.isEmpty()) openPath(m_paths.first());
    }

    void updateStats() {
        const QString t = m_editor->toPlainText();
        const qsizetype words = t.trimmed().isEmpty() ? 0 : t.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts).size();
        const qsizetype lines = t.isEmpty() ? 0 : t.count('\n') + 1;
        m_statsLbl->setText(QStringLiteral("%1 words  ·  %2 chars  ·  %3 lines").arg(words).arg(t.size()).arg(lines));
    }

    QLineEdit* m_search = nullptr;
    QLabel* m_countLbl = nullptr;
    QVBoxLayout* m_listLay = nullptr;
    QLineEdit* m_titleEdit = nullptr;
    QPlainTextEdit* m_editor = nullptr;
    QTextBrowser* m_preview = nullptr;
    QPushButton* m_pinBtn = nullptr;
    QVector<QPushButton*> m_modeBtns;
    QSet<QString> m_pins;
    int m_viewMode = 0;
    QLabel* m_statsLbl = nullptr;
    QLabel* m_saveDot = nullptr;
    QLabel* m_saveLbl = nullptr;
    QTimer* m_saveTimer = nullptr;
    QStringList m_paths;
    QString m_currentPath;
    bool m_loading = false;
    bool m_dirty = false;
};

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("Notes");
    NotesWindow win;
    win.show();
    return app.exec();
}
