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
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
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

class NotesWindow : public QWidget {
public:
    NotesWindow() {
        blood::BloodClient client;
        const auto cfg = client.loadConfig();
        setStyleSheet(design::appStyleSheet(cfg.accent));
        setWindowTitle("Notes — Coustom OS");
        setWindowIcon(icons::notes(32));
        resize(900, 580);

        auto* root = new QHBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        // Sidebar
        auto* side = new QWidget();
        side->setObjectName("Sidebar");
        side->setFixedWidth(252);
        auto* sLay = new QVBoxLayout(side);
        sLay->setContentsMargins(14, 16, 14, 14);
        sLay->setSpacing(10);

        auto* head = new QHBoxLayout();
        auto* ico = new QLabel();
        ico->setPixmap(icons::notes(22).pixmap(22, 22));
        head->addWidget(ico);
        auto* brand = new QLabel("Notes");
        brand->setObjectName("CardTitle");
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

        m_list = new QListWidget();
        connect(m_list, &QListWidget::currentRowChanged, this, [this](int row) { openRow(row); });
        sLay->addWidget(m_list, 1);

        root->addWidget(side);

        // Editor pane
        auto* main = new QWidget();
        auto* mLay = new QVBoxLayout(main);
        mLay->setContentsMargins(24, 20, 24, 12);
        mLay->setSpacing(10);

        auto* topRow = new QHBoxLayout();
        m_titleEdit = new QLineEdit();
        m_titleEdit->setPlaceholderText("Note title…");
        m_titleEdit->setStyleSheet("font-size: 18px; font-weight: 700; background: transparent; border: none; padding: 2px 0;");
        connect(m_titleEdit, &QLineEdit::textEdited, this, [this]() { scheduleSave(); });
        topRow->addWidget(m_titleEdit, 1);

        auto* delBtn = new QPushButton("Delete");
        delBtn->setObjectName("Danger");
        delBtn->setCursor(Qt::PointingHandCursor);
        connect(delBtn, &QPushButton::clicked, this, [this]() { deleteCurrent(); });
        topRow->addWidget(delBtn);
        mLay->addLayout(topRow);

        auto* div = new QFrame();
        div->setObjectName("Divider");
        mLay->addWidget(div);

        m_editor = new QPlainTextEdit();
        m_editor->setPlaceholderText("Start writing…");
        m_editor->setStyleSheet("background: transparent; border: none; font-size: 14px; line-height: 1.5;");
        connect(m_editor, &QPlainTextEdit::textChanged, this, [this]() {
            updateStats();
            if (!m_loading) scheduleSave();
        });
        mLay->addWidget(m_editor, 1);

        auto* foot = new QHBoxLayout();
        m_statsLbl = new QLabel("0 words  ·  0 chars");
        m_statsLbl->setObjectName("Muted");
        m_saveLbl = new QLabel("Saved");
        m_saveLbl->setObjectName("Muted");
        foot->addWidget(m_statsLbl);
        foot->addStretch(1);
        foot->addWidget(m_saveLbl);
        mLay->addLayout(foot);

        root->addWidget(main, 1);

        m_saveTimer = new QTimer(this);
        m_saveTimer->setSingleShot(true);
        m_saveTimer->setInterval(450);
        connect(m_saveTimer, &QTimer::timeout, this, [this]() { saveCurrent(); });

        ensureSeedNote();
        reloadList();
        if (m_list->count() > 0) m_list->setCurrentRow(0);
    }

private:
    void ensureSeedNote() {
        QDir d(notesDir());
        if (!d.entryList({"*.md"}, QDir::Files).isEmpty()) return;
        QSaveFile f(d.filePath("welcome.md"));
        if (f.open(QIODevice::WriteOnly)) {
            f.write("# Welcome to Coustom OS Notes\n\nEverything saves automatically to ~/.local/share/coustom-notes/.\n\nTry writing a quick checklist or snippet here.\n");
            f.commit();
        }
    }

    void reloadList() {
        const QString q = m_search->text().trimmed().toLower();
        QDir d(notesDir());
        const QFileInfoList files = d.entryInfoList({"*.md"}, QDir::Files, QDir::Time);
        m_paths.clear();
        const QString prev = m_currentPath;
        m_list->blockSignals(true);
        m_list->clear();
        int keepRow = -1;
        for (const auto& info : files) {
            QFile f(info.absoluteFilePath());
            QString text;
            if (f.open(QIODevice::ReadOnly)) text = QString::fromUtf8(f.readAll());
            const QString firstLine = text.section('\n', 0, 0).remove(QRegularExpression("^#+\\s*")).trimmed();
            const QString title = firstLine.isEmpty() ? info.baseName() : firstLine;
            if (!q.isEmpty() && !title.toLower().contains(q) && !text.toLower().contains(q)) continue;
            if (info.absoluteFilePath() == prev) keepRow = static_cast<int>(m_paths.size());
            m_paths.push_back(info.absoluteFilePath());
            auto* item = new QListWidgetItem(title + "\n" + info.lastModified().toString("MMM d, HH:mm"));
            m_list->addItem(item);
        }
        if (keepRow >= 0) m_list->setCurrentRow(keepRow);
        m_list->blockSignals(false);
    }

    void openRow(int row) {
        if (row < 0 || row >= m_paths.size()) return;
        saveCurrent();
        m_loading = true;
        m_currentPath = m_paths[row];
        QFile f(m_currentPath);
        QString raw;
        if (f.open(QIODevice::ReadOnly)) raw = QString::fromUtf8(f.readAll());
        const qsizetype nl = raw.indexOf('\n');
        QString title = (nl >= 0 ? raw.left(nl) : raw).remove(QRegularExpression("^#+\\s*")).trimmed();
        QString body = (nl >= 0 ? raw.mid(nl + 1) : QString()).trimmed();
        m_titleEdit->setText(title);
        m_editor->setPlainText(body);
        m_saveLbl->setText("Saved");
        updateStats();
        m_loading = false;
    }

    void createNote() {
        saveCurrent();
        const QString path = QDir(notesDir()).filePath(
            QStringLiteral("note-%1.md").arg(QDateTime::currentMSecsSinceEpoch()));
        QSaveFile f(path);
        if (f.open(QIODevice::WriteOnly)) {
            f.write("# Untitled Note\n\n");
            f.commit();
        }
        m_currentPath = path;
        reloadList();
        if (m_list->count() > 0) m_list->setCurrentRow(0);
        m_titleEdit->selectAll();
        m_titleEdit->setFocus();
    }

    void scheduleSave() {
        m_dirty = true;
        m_saveLbl->setText("Saving…");
        m_saveTimer->start();
    }

    void saveCurrent() {
        if (!m_dirty || m_currentPath.isEmpty()) return;
        const QString title = m_titleEdit->text().trimmed().isEmpty() ? "Untitled Note" : m_titleEdit->text().trimmed();
        const QString out = "# " + title + "\n\n" + m_editor->toPlainText();
        QSaveFile f(m_currentPath);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(out.toUtf8());
            if (f.commit()) {
                m_dirty = false;
                m_saveLbl->setText("Saved " + QTime::currentTime().toString("HH:mm"));
                reloadList();
            }
        }
    }

    void deleteCurrent() {
        if (m_currentPath.isEmpty()) return;
        const auto ans = QMessageBox::question(
            this, "Delete Note", "Delete this note permanently?",
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (ans != QMessageBox::Yes) return;
        QFile::remove(m_currentPath);
        m_currentPath.clear();
        m_dirty = false;
        m_titleEdit->clear();
        m_loading = true;
        m_editor->clear();
        m_loading = false;
        reloadList();
        if (m_list->count() > 0) m_list->setCurrentRow(0);
    }

    void updateStats() {
        const QString t = m_editor->toPlainText();
        const qsizetype words = t.trimmed().isEmpty() ? 0 : t.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts).size();
        const qsizetype lines = t.isEmpty() ? 0 : t.count('\n') + 1;
        m_statsLbl->setText(QStringLiteral("%1 words  ·  %2 chars  ·  %3 lines").arg(words).arg(t.size()).arg(lines));
    }

    QLineEdit* m_search = nullptr;
    QListWidget* m_list = nullptr;
    QLineEdit* m_titleEdit = nullptr;
    QPlainTextEdit* m_editor = nullptr;
    QLabel* m_statsLbl = nullptr;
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
