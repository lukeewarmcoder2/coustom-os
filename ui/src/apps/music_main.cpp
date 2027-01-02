#include "../blood.hpp"
#include "../design.hpp"
#include "../icons.hpp"

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileDialog>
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
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSlider>
#include <QSocketNotifier>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <QProcess>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

using namespace coustom;

namespace {

constexpr std::array<int, 6> kEqFreqs = {60, 230, 910, 3000, 6000, 14000};
constexpr std::array<const char*, 6> kEqLabels = {"60 Hz", "230 Hz", "910 Hz", "3 kHz", "6 kHz", "14 kHz"};
constexpr int kMaxUndoSnapshots = 32;

struct TrackInfo {
    QString path;
    QString title;
    QString artist;
    QString folder;
};

struct LyricLine {
    double timeSec = 0.0;
    QString text;
};

bool isAudioFile(const QFileInfo& info) {
    static const QSet<QString> exts = {
        "mp3", "flac", "ogg", "opus", "wav", "m4a", "aac", "wma", "aiff", "wv", "ape",
    };
    return info.isFile() && exts.contains(info.suffix().toLower());
}

TrackInfo makeTrackInfo(const QString& path) {
    const QFileInfo info(path);
    QString stem = info.completeBaseName();
    stem.remove(QRegularExpression("^\\d{1,3}\\s*[-._)]\\s*"));
    QString artist = info.dir().dirName();
    QString title = stem;
    const qsizetype sep = stem.indexOf(" - ");
    if (sep > 0 && sep + 3 < stem.size()) {
        artist = stem.left(sep).trimmed();
        title = stem.mid(sep + 3).trimmed();
    }
    return {info.absoluteFilePath(), title.isEmpty() ? info.fileName() : title, artist, info.dir().dirName()};
}

QString fmtTime(double secs) {
    if (!std::isfinite(secs) || secs < 0.0) return "0:00";
    const int total = static_cast<int>(std::floor(secs));
    const int m = total / 60;
    const int s = total % 60;
    return QStringLiteral("%1:%2").arg(m).arg(s, 2, 10, QChar('0'));
}

QString stateDir() {
    QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (base.isEmpty()) base = QDir::homePath() + "/.local/share";
    const QString d = base + "/coustom-music";
    QDir().mkpath(d);
    return d;
}

QString stateFile() {
    return QDir(stateDir()).filePath("state.json");
}

QString sidecarLrcPath(const QString& audioPath) {
    const QFileInfo info(audioPath);
    const QString base = QDir(info.absolutePath()).filePath(info.completeBaseName());
    if (QFileInfo::exists(base + ".lrc")) return base + ".lrc";
    if (QFileInfo::exists(base + ".LRC")) return base + ".LRC";
    return {};
}

// Parses standard offline .lrc files (supports multiple timestamps per line).
QVector<LyricLine> parseLrc(const QString& lrcPath) {
    QVector<LyricLine> lines;
    if (lrcPath.isEmpty()) return lines;
    QFile f(lrcPath);
    if (!f.open(QIODevice::ReadOnly)) return lines;
    static const QRegularExpression tagRe("\\[(\\d{1,3}):(\\d{2})(?:[.:](\\d{1,3}))?\\]");
    const QString content = QString::fromUtf8(f.readAll());
    for (const QString& raw : content.split('\n')) {
        const QString line = raw.trimmed();
        if (line.isEmpty()) continue;
        QVector<double> times;
        qsizetype lastEnd = 0;
        auto it = tagRe.globalMatch(line);
        while (it.hasNext()) {
            const auto m = it.next();
            const int mins = m.captured(1).toInt();
            const int secs = m.captured(2).toInt();
            double frac = 0.0;
            const QString fStr = m.captured(3);
            if (!fStr.isEmpty()) {
                frac = fStr.toDouble() / std::pow(10.0, static_cast<double>(fStr.size()));
            }
            times.push_back(mins * 60.0 + secs + frac);
            lastEnd = m.capturedEnd();
        }
        if (times.isEmpty()) continue;
        const QString text = line.mid(lastEnd).trimmed();
        for (double t : times) {
            lines.push_back({t, text.isEmpty() ? QStringLiteral("♪") : text});
        }
    }
    std::sort(lines.begin(), lines.end(), [](const LyricLine& a, const LyricLine& b) {
        return a.timeSec < b.timeSec;
    });
    return lines;
}

QString makeRuntimeDir() {
    QString base = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (base.isEmpty()) base = QDir::tempPath();
    const QString dir = QStringLiteral("%1/coustom-music-%2").arg(base).arg(static_cast<qulonglong>(::getuid()));
    ::mkdir(dir.toUtf8().constData(), 0700);
    ::chmod(dir.toUtf8().constData(), 0700);
    return dir;
}

QString makePrivateSocketPath() {
    return QStringLiteral("%1/mpv-%2.sock").arg(makeRuntimeDir()).arg(static_cast<qulonglong>(::getpid()));
}

QString nowPlayingFilePath() {
    return makeRuntimeDir() + "/now-playing.json";
}

class ArtBadge : public QWidget {
public:
    explicit ArtBadge(int sz = 52) : m_size(sz) {
        setFixedSize(sz, sz);
    }
    void setPlaying(bool p) {
        if (m_playing == p) return;
        m_playing = p;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        if (m_playing) {
            QRadialGradient glow(rect().center(), m_size * 0.55);
            glow.setColorAt(0.0, QColor(125, 207, 255, 110));
            glow.setColorAt(1.0, QColor(125, 207, 255, 0));
            p.setPen(Qt::NoPen);
            p.setBrush(glow);
            p.drawEllipse(rect());
        }
        const int inner = m_size - 8;
        const QPixmap pm = icons::music(inner).pixmap(inner, inner);
        p.drawPixmap(4, 4, pm);
    }

private:
    int m_size;
    bool m_playing = false;
};

class MusicWindow : public QWidget {
public:
    MusicWindow(const QStringList& initialPaths) {
        blood::BloodClient client;
        const auto cfg = client.loadConfig();
        design::applyGlassWindow(this, cfg.accent);
        setWindowTitle("Music — Coustom OS");
        setWindowIcon(icons::music(32));
        resize(1060, 680);

        m_mpvBin = QStandardPaths::findExecutable("mpv");
        m_sockPath = makePrivateSocketPath();

        loadState();
        for (const QString& p : initialPaths) {
            const QFileInfo fi(p);
            if (fi.isDir() && !m_folders.contains(fi.absoluteFilePath())) {
                m_folders.push_back(fi.absoluteFilePath());
            } else if (isAudioFile(fi) && !m_extraFiles.contains(fi.absoluteFilePath())) {
                m_extraFiles.push_back(fi.absoluteFilePath());
            }
        }

        buildUi();
        rescanLibrary();
        refreshSidebar();
        refreshTrackView();
        refreshQueueView();
        updateNowPlayingUi();

        if (!m_mpvBin.isEmpty()) {
            startMpv();
        } else {
            m_statusLbl->setText("Install mpv to enable audio playback (library, playlists & lyrics remain offline-ready).");
        }
    }

    ~MusicWindow() override {
        QFile::remove(nowPlayingFilePath());
        saveState();
        stopMpv();
    }

private:
    void buildUi() {
        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        auto* upper = new QHBoxLayout();
        upper->setSpacing(0);

        // --- Sidebar ---
        auto* side = new QWidget();
        side->setObjectName("Sidebar");
        side->setFixedWidth(236);
        auto* sLay = new QVBoxLayout(side);
        sLay->setContentsMargins(14, 18, 14, 14);
        sLay->setSpacing(6);

        auto* brandRow = new QHBoxLayout();
        brandRow->setSpacing(10);
        auto* brandIco = new QLabel();
        brandIco->setPixmap(icons::music(26).pixmap(26, 26));
        brandRow->addWidget(brandIco);
        auto* brandLbl = new QLabel("Music");
        brandLbl->setStyleSheet("font-size: 17px; font-weight: 700; color: #e8ecf8;");
        brandRow->addWidget(brandLbl);
        brandRow->addStretch(1);
        auto* privPill = new QLabel("OFFLINE");
        privPill->setStyleSheet("color: #73daca; background: rgba(115,218,202,24); border: 1px solid rgba(115,218,202,85); border-radius: 6px; padding: 2px 6px; font-size: 9px; font-weight: 700;");
        privPill->setToolTip("Zero telemetry, zero streaming accounts, strictly local files.");
        brandRow->addWidget(privPill);
        sLay->addLayout(brandRow);
        sLay->addSpacing(10);

        auto* libOver = new QLabel("LIBRARY");
        libOver->setObjectName("Overline");
        libOver->setContentsMargins(8, 2, 0, 2);
        sLay->addWidget(libOver);

        m_navList = new QListWidget();
        m_navList->setStyleSheet(
            "QListWidget { background: transparent; border: none; outline: none; }"
            "QListWidget::item { padding: 8px 10px; border-radius: 9px; color: #b4bdd8; font-weight: 600; }"
            "QListWidget::item:selected { background: rgba(125,207,255,36); color: #e8ecf8; }"
            "QListWidget::item:hover { background: rgba(255,255,255,14); }");
        connect(m_navList, &QListWidget::currentRowChanged, this, [this](int row) {
            if (row < 0 || row >= m_navKeys.size()) return;
            m_activeNav = m_navKeys[row];
            if (m_activeNav == "lyrics") m_stack->setCurrentIndex(2);
            else if (m_activeNav == "eq") m_stack->setCurrentIndex(3);
            else if (m_activeNav == "queue") {
                refreshQueueView();
                m_stack->setCurrentIndex(1);
            } else {
                refreshTrackView();
                m_stack->setCurrentIndex(0);
            }
        });
        sLay->addWidget(m_navList, 1);

        auto* addPlBtn = new QPushButton("+ New Playlist");
        addPlBtn->setCursor(Qt::PointingHandCursor);
        connect(addPlBtn, &QPushButton::clicked, this, [this]() { createPlaylist(); });
        sLay->addWidget(addPlBtn);

        auto* addDirBtn = new QPushButton("+ Add Music Folder");
        addDirBtn->setCursor(Qt::PointingHandCursor);
        connect(addDirBtn, &QPushButton::clicked, this, [this]() { addFolder(); });
        sLay->addWidget(addDirBtn);

        auto* addFileBtn = new QPushButton("+ Add Audio Files");
        addFileBtn->setCursor(Qt::PointingHandCursor);
        connect(addFileBtn, &QPushButton::clicked, this, [this]() { addFiles(); });
        sLay->addWidget(addFileBtn);

        upper->addWidget(side);

        // --- Main Pane ---
        auto* mainWrap = new QWidget();
        auto* mLay = new QVBoxLayout(mainWrap);
        mLay->setContentsMargins(18, 16, 18, 10);
        mLay->setSpacing(12);

        m_stack = new QStackedWidget();

        // Page 0: Tracks table (Library / Favorites / Playlist)
        auto* trackPage = new QWidget();
        auto* tpLay = new QVBoxLayout(trackPage);
        tpLay->setContentsMargins(0, 0, 0, 0);
        tpLay->setSpacing(10);

        auto* tHead = new QHBoxLayout();
        m_viewTitleLbl = new QLabel("All Tracks");
        m_viewTitleLbl->setStyleSheet("font-size: 20px; font-weight: 700; color: #e8ecf8;");
        tHead->addWidget(m_viewTitleLbl);
        m_viewCountLbl = new QLabel();
        m_viewCountLbl->setObjectName("Muted");
        tHead->addWidget(m_viewCountLbl);
        tHead->addStretch(1);

        m_search = new QLineEdit();
        m_search->setPlaceholderText("Filter tracks…");
        m_search->setFixedWidth(210);
        m_search->addAction(icons::search(QColor(design::kFgMuted), 14), QLineEdit::LeadingPosition);
        connect(m_search, &QLineEdit::textChanged, this, [this]() { refreshTrackView(); });
        tHead->addWidget(m_search);

        auto* playAllBtn = new QPushButton("Play All");
        playAllBtn->setObjectName("Primary");
        playAllBtn->setCursor(Qt::PointingHandCursor);
        connect(playAllBtn, &QPushButton::clicked, this, [this]() { playVisibleTracks(0); });
        tHead->addWidget(playAllBtn);

        m_delPlBtn = new QPushButton("Delete Playlist");
        m_delPlBtn->setObjectName("Danger");
        m_delPlBtn->setCursor(Qt::PointingHandCursor);
        m_delPlBtn->hide();
        connect(m_delPlBtn, &QPushButton::clicked, this, [this]() { deleteActivePlaylist(); });
        tHead->addWidget(m_delPlBtn);

        auto* rescanBtn = new QPushButton("Rescan");
        rescanBtn->setCursor(Qt::PointingHandCursor);
        connect(rescanBtn, &QPushButton::clicked, this, [this]() {
            rescanLibrary();
            refreshTrackView();
        });
        tHead->addWidget(rescanBtn);
        tpLay->addLayout(tHead);

        m_trackTable = new QTableWidget(0, 4);
        m_trackTable->setHorizontalHeaderLabels({"TITLE", "ARTIST", "FOLDER", "FAV"});
        m_trackTable->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_trackTable->setSelectionMode(QAbstractItemView::SingleSelection);
        m_trackTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_trackTable->setAlternatingRowColors(true);
        m_trackTable->verticalHeader()->hide();
        m_trackTable->setShowGrid(false);
        m_trackTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        m_trackTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        m_trackTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        m_trackTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Fixed);
        m_trackTable->setColumnWidth(3, 46);
        m_trackTable->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(m_trackTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int col) {
            if (col == 3) {
                toggleFavoriteAtRow(row);
            } else {
                playVisibleTracks(row);
            }
        });
        connect(m_trackTable, &QTableWidget::cellClicked, this, [this](int row, int col) {
            if (col == 3) toggleFavoriteAtRow(row);
        });
        connect(m_trackTable, &QTableWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
            showTrackMenu(pos);
        });
        tpLay->addWidget(m_trackTable, 1);
        m_stack->addWidget(trackPage);

        // Page 1: Queue with Undo
        auto* qPage = new QWidget();
        auto* qpLay = new QVBoxLayout(qPage);
        qpLay->setContentsMargins(0, 0, 0, 0);
        qpLay->setSpacing(10);

        auto* qHead = new QHBoxLayout();
        auto* qTitle = new QLabel("Up Next Queue");
        qTitle->setStyleSheet("font-size: 20px; font-weight: 700; color: #e8ecf8;");
        qHead->addWidget(qTitle);
        qHead->addStretch(1);

        m_undoBtn = new QPushButton("Undo");
        m_undoBtn->setEnabled(false);
        m_undoBtn->setCursor(Qt::PointingHandCursor);
        connect(m_undoBtn, &QPushButton::clicked, this, [this]() { undoQueue(); });
        qHead->addWidget(m_undoBtn);

        auto* qUpBtn = new QPushButton("↑");
        qUpBtn->setFixedWidth(34);
        qUpBtn->setToolTip("Move selected up");
        connect(qUpBtn, &QPushButton::clicked, this, [this]() { moveQueueItem(-1); });
        qHead->addWidget(qUpBtn);

        auto* qDnBtn = new QPushButton("↓");
        qDnBtn->setFixedWidth(34);
        qDnBtn->setToolTip("Move selected down");
        connect(qDnBtn, &QPushButton::clicked, this, [this]() { moveQueueItem(1); });
        qHead->addWidget(qDnBtn);

        auto* qRemBtn = new QPushButton("Remove");
        connect(qRemBtn, &QPushButton::clicked, this, [this]() { removeQueueItem(); });
        qHead->addWidget(qRemBtn);

        auto* qShufBtn = new QPushButton("Shuffle Queue");
        connect(qShufBtn, &QPushButton::clicked, this, [this]() { shuffleQueue(); });
        qHead->addWidget(qShufBtn);

        auto* qClrBtn = new QPushButton("Clear");
        qClrBtn->setObjectName("Danger");
        connect(qClrBtn, &QPushButton::clicked, this, [this]() { clearQueue(); });
        qHead->addWidget(qClrBtn);
        qpLay->addLayout(qHead);

        m_queueList = new QListWidget();
        m_queueList->setStyleSheet(
            "QListWidget { background: rgba(14,18,31,190); border: 1px solid rgba(255,255,255,16); border-radius: 12px; padding: 6px; }"
            "QListWidget::item { padding: 9px 12px; border-radius: 8px; color: #dce3f5; }"
            "QListWidget::item:selected { background: rgba(125,207,255,40); color: #e8ecf8; }");
        connect(m_queueList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem*) {
            const int idx = m_queueList->currentRow();
            if (idx >= 0 && idx < m_queue.size()) playQueueIndex(idx);
        });
        qpLay->addWidget(m_queueList, 1);
        m_stack->addWidget(qPage);

        // Page 2: Offline Synced .lrc Lyrics
        auto* lyrPage = new QWidget();
        auto* lpLay = new QVBoxLayout(lyrPage);
        lpLay->setContentsMargins(0, 0, 0, 0);
        lpLay->setSpacing(10);

        auto* lHead = new QHBoxLayout();
        auto* lTitle = new QLabel("Synced Lyrics");
        lTitle->setStyleSheet("font-size: 20px; font-weight: 700; color: #e8ecf8;");
        lHead->addWidget(lTitle);
        lHead->addStretch(1);
        m_lrcInfoLbl = new QLabel("Offline sidecar .lrc only");
        m_lrcInfoLbl->setObjectName("Muted");
        lHead->addWidget(m_lrcInfoLbl);
        lpLay->addLayout(lHead);

        m_lyricsList = new QListWidget();
        m_lyricsList->setStyleSheet(
            "QListWidget { background: rgba(14,18,31,190); border: 1px solid rgba(255,255,255,16); border-radius: 14px; padding: 14px; font-size: 16px; }"
            "QListWidget::item { padding: 8px 14px; border-radius: 8px; color: #8b95b8; }"
            "QListWidget::item:selected { background: rgba(125,207,255,26); color: #7dcfff; font-weight: 700; }");
        connect(m_lyricsList, &QListWidget::itemClicked, this, [this](QListWidgetItem*) {
            const int row = m_lyricsList->currentRow();
            if (row >= 0 && row < m_lyrics.size()) seekTo(m_lyrics[row].timeSec);
        });
        lpLay->addWidget(m_lyricsList, 1);
        m_stack->addWidget(lyrPage);

        // Page 3: 6-Band Equalizer
        auto* eqPage = new QWidget();
        auto* eqLay = new QVBoxLayout(eqPage);
        eqLay->setContentsMargins(0, 0, 0, 0);
        eqLay->setSpacing(14);

        auto* eqHead = new QHBoxLayout();
        auto* eqTitle = new QLabel("6-Band Equalizer");
        eqTitle->setStyleSheet("font-size: 20px; font-weight: 700; color: #e8ecf8;");
        eqHead->addWidget(eqTitle);
        eqHead->addStretch(1);

        auto* presetBox = new QComboBox();
        presetBox->addItems({"Custom", "Flat", "Bass Boost", "Vocal", "Night", "Bright"});
        connect(presetBox, &QComboBox::currentTextChanged, this, [this](const QString& name) {
            if (name == "Flat") applyEqPreset({0, 0, 0, 0, 0, 0});
            else if (name == "Bass Boost") applyEqPreset({6, 4, 1, 0, 1, 2});
            else if (name == "Vocal") applyEqPreset({-2, -1, 3, 4, 2, 0});
            else if (name == "Night") applyEqPreset({3, 2, 0, -2, -3, -3});
            else if (name == "Bright") applyEqPreset({-1, 0, 1, 3, 5, 6});
        });
        eqHead->addWidget(presetBox);
        eqLay->addLayout(eqHead);

        auto* eqCard = new design::GlassCard(16);
        auto* bandsRow = new QHBoxLayout(eqCard);
        bandsRow->setContentsMargins(24, 26, 24, 22);
        bandsRow->setSpacing(16);

        for (int i = 0; i < 6; ++i) {
            auto* col = new QVBoxLayout();
            col->setAlignment(Qt::AlignHCenter);
            col->setSpacing(8);

            auto* dbLbl = new QLabel(QStringLiteral("%1 dB").arg(m_eqGains[i]));
            dbLbl->setStyleSheet("color: #7dcfff; font-size: 12px; font-weight: 700;");
            dbLbl->setAlignment(Qt::AlignCenter);
            col->addWidget(dbLbl);

            auto* sl = new QSlider(Qt::Vertical);
            sl->setRange(-12, 12);
            sl->setValue(m_eqGains[i]);
            sl->setMinimumHeight(210);
            connect(sl, &QSlider::valueChanged, this, [this, i, dbLbl](int val) {
                m_eqGains[i] = val;
                dbLbl->setText(QStringLiteral("%1%2 dB").arg(val > 0 ? "+" : "").arg(val));
                applyEqualizer();
            });
            col->addWidget(sl, 1, Qt::AlignHCenter);

            auto* fLbl = new QLabel(kEqLabels[i]);
            fLbl->setObjectName("Muted");
            fLbl->setAlignment(Qt::AlignCenter);
            col->addWidget(fLbl);

            bandsRow->addLayout(col, 1);
            m_eqSliders[i] = sl;
            m_eqDbLabels[i] = dbLbl;
        }
        eqLay->addWidget(eqCard, 1);
        auto* eqNote = new QLabel("Applied live via mpv audio filters (disabled automatically at Flat 0 dB for zero CPU overhead).");
        eqNote->setObjectName("Muted");
        eqLay->addWidget(eqNote);
        m_stack->addWidget(eqPage);

        mLay->addWidget(m_stack, 1);
        upper->addWidget(mainWrap, 1);
        root->addLayout(upper, 1);

        // --- Bottom Player Bar ---
        auto* bar = new QFrame();
        bar->setStyleSheet("QFrame { background: rgba(10,13,22,238); border-top: 1px solid rgba(255,255,255,20); }");
        auto* bLay = new QHBoxLayout(bar);
        bLay->setContentsMargins(16, 10, 16, 10);
        bLay->setSpacing(14);

        m_art = new ArtBadge(50);
        bLay->addWidget(m_art);

        auto* metaCol = new QVBoxLayout();
        metaCol->setSpacing(2);
        m_nowTitleLbl = new QLabel("Nothing playing");
        m_nowTitleLbl->setStyleSheet("font-size: 13px; font-weight: 700; color: #e8ecf8; border: none; background: transparent;");
        metaCol->addWidget(m_nowTitleLbl);
        m_nowArtistLbl = new QLabel("Pick a local track from your library");
        m_nowArtistLbl->setStyleSheet("font-size: 11px; color: #8b95b8; border: none; background: transparent;");
        metaCol->addWidget(m_nowArtistLbl);
        m_statusLbl = new QLabel();
        m_statusLbl->setStyleSheet("font-size: 10px; color: #e0af68; border: none; background: transparent;");
        metaCol->addWidget(m_statusLbl);
        auto* metaWrap = new QWidget();
        metaWrap->setFixedWidth(250);
        metaWrap->setStyleSheet("background: transparent; border: none;");
        metaWrap->setLayout(metaCol);
        bLay->addWidget(metaWrap);

        // Center controls + seek slider
        auto* centerCol = new QVBoxLayout();
        centerCol->setSpacing(4);
        auto* btnRow = new QHBoxLayout();
        btnRow->setAlignment(Qt::AlignCenter);
        btnRow->setSpacing(8);

        m_shufBtn = new QPushButton("⤮");
        m_shufBtn->setCheckable(true);
        m_shufBtn->setChecked(m_shuffle);
        m_shufBtn->setFixedSize(32, 30);
        m_shufBtn->setToolTip("Shuffle");
        connect(m_shufBtn, &QPushButton::toggled, this, [this](bool on) { m_shuffle = on; });
        btnRow->addWidget(m_shufBtn);

        auto* prevBtn = new QPushButton("⏮");
        prevBtn->setFixedSize(34, 30);
        connect(prevBtn, &QPushButton::clicked, this, [this]() { playPrev(); });
        btnRow->addWidget(prevBtn);

        m_playBtn = new QPushButton("▶");
        m_playBtn->setObjectName("Primary");
        m_playBtn->setFixedSize(42, 34);
        m_playBtn->setStyleSheet("font-size: 15px; border-radius: 17px; padding: 0;");
        connect(m_playBtn, &QPushButton::clicked, this, [this]() { togglePause(); });
        btnRow->addWidget(m_playBtn);

        auto* nextBtn = new QPushButton("⏭");
        nextBtn->setFixedSize(34, 30);
        connect(nextBtn, &QPushButton::clicked, this, [this]() { playNext(false); });
        btnRow->addWidget(nextBtn);

        m_repBtn = new QPushButton(repeatLabel());
        m_repBtn->setFixedSize(54, 30);
        m_repBtn->setToolTip("Repeat mode");
        connect(m_repBtn, &QPushButton::clicked, this, [this]() {
            m_repeatMode = (m_repeatMode + 1) % 3;
            m_repBtn->setText(repeatLabel());
        });
        btnRow->addWidget(m_repBtn);
        centerCol->addLayout(btnRow);

        auto* seekRow = new QHBoxLayout();
        seekRow->setSpacing(8);
        m_posLbl = new QLabel("0:00");
        m_posLbl->setStyleSheet("color: #8b95b8; font-size: 11px; border: none; background: transparent;");
        m_posLbl->setFixedWidth(36);
        seekRow->addWidget(m_posLbl);

        m_seekSlider = new QSlider(Qt::Horizontal);
        m_seekSlider->setRange(0, 1000);
        connect(m_seekSlider, &QSlider::sliderPressed, this, [this]() { m_seeking = true; });
        connect(m_seekSlider, &QSlider::sliderReleased, this, [this]() {
            m_seeking = false;
            if (m_duration > 0.0) {
                seekTo(m_duration * (m_seekSlider->value() / 1000.0));
            }
        });
        seekRow->addWidget(m_seekSlider, 1);

        m_durLbl = new QLabel("0:00");
        m_durLbl->setStyleSheet("color: #8b95b8; font-size: 11px; border: none; background: transparent;");
        m_durLbl->setFixedWidth(36);
        seekRow->addWidget(m_durLbl);
        centerCol->addLayout(seekRow);
        bLay->addLayout(centerCol, 1);

        // Right volume
        auto* volWrap = new QHBoxLayout();
        volWrap->setSpacing(6);
        m_muteBtn = new QPushButton("Vol");
        m_muteBtn->setFixedSize(44, 28);
        connect(m_muteBtn, &QPushButton::clicked, this, [this]() { toggleMute(); });
        volWrap->addWidget(m_muteBtn);

        m_volSlider = new QSlider(Qt::Horizontal);
        m_volSlider->setRange(0, 100);
        m_volSlider->setValue(m_volume);
        m_volSlider->setFixedWidth(108);
        connect(m_volSlider, &QSlider::valueChanged, this, [this](int val) {
            m_volume = val;
            sendCmd(QJsonArray{"set_property", "volume", m_volume});
        });
        volWrap->addWidget(m_volSlider);
        bLay->addLayout(volWrap);

        root->addWidget(bar);
    }

    QString repeatLabel() const {
        if (m_repeatMode == 1) return "All";
        if (m_repeatMode == 2) return "One";
        return "Off";
    }

    // --- Local state persistence ---
    void loadState() {
        const QString defaultMusic = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
        if (!defaultMusic.isEmpty()) m_folders.push_back(defaultMusic);
        else m_folders.push_back(QDir::homePath() + "/Music");

        QFile f(stateFile());
        if (!f.open(QIODevice::ReadOnly)) return;
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        if (o.contains("folders")) {
            m_folders.clear();
            for (const auto& v : o["folders"].toArray()) {
                const QString s = v.toString();
                if (!s.isEmpty() && !m_folders.contains(s)) m_folders.push_back(s);
            }
        }
        for (const auto& v : o["extra_files"].toArray()) {
            const QString s = v.toString();
            if (!s.isEmpty() && QFileInfo::exists(s)) m_extraFiles.push_back(s);
        }
        for (const auto& v : o["favorites"].toArray()) m_favorites.insert(v.toString());
        const QJsonObject pls = o["playlists"].toObject();
        for (auto it = pls.begin(); it != pls.end(); ++it) {
            QStringList tracks;
            for (const auto& v : it.value().toArray()) tracks.push_back(v.toString());
            m_playlists.insert(it.key(), tracks);
        }
        const QJsonArray eq = o["eq"].toArray();
        for (int i = 0; i < 6 && i < eq.size(); ++i) m_eqGains[i] = qBound(-12, eq[i].toInt(0), 12);
        m_volume = qBound(0, o["volume"].toInt(80), 100);
        m_repeatMode = qBound(0, o["repeat"].toInt(0), 2);
        m_shuffle = o["shuffle"].toBool(false);
    }

    void saveState() const {
        QJsonObject o;
        QJsonArray folders, extras, favs, eq;
        for (const QString& s : m_folders) folders.push_back(s);
        for (const QString& s : m_extraFiles) extras.push_back(s);
        for (const QString& s : m_favorites) favs.push_back(s);
        for (int g : m_eqGains) eq.push_back(g);
        QJsonObject pls;
        for (auto it = m_playlists.begin(); it != m_playlists.end(); ++it) {
            QJsonArray arr;
            for (const QString& p : it.value()) arr.push_back(p);
            pls.insert(it.key(), arr);
        }
        o["folders"] = folders;
        o["extra_files"] = extras;
        o["favorites"] = favs;
        o["playlists"] = pls;
        o["eq"] = eq;
        o["volume"] = m_volume;
        o["repeat"] = m_repeatMode;
        o["shuffle"] = m_shuffle;

        QSaveFile f(stateFile());
        if (f.open(QIODevice::WriteOnly)) {
            f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
            f.commit();
        }
    }

    // --- Library & Playlists ---
    void rescanLibrary() {
        m_library.clear();
        m_byPath.clear();
        QSet<QString> seen;

        auto addPath = [this, &seen](const QString& path) {
            const QFileInfo fi(path);
            if (!isAudioFile(fi)) return;
            const QString abs = fi.absoluteFilePath();
            if (seen.contains(abs)) return;
            seen.insert(abs);
            const TrackInfo t = makeTrackInfo(abs);
            m_byPath.insert(abs, t);
            m_library.push_back(t);
        };

        bool usedBlood = false;
        const QString bloodBin = QStringLiteral("/usr/local/bin/coustom-music-index");
        if (QFileInfo::exists(bloodBin) && !m_folders.isEmpty()) {
            QStringList args = {"scan"};
            for (const QString& folder : m_folders) {
                if (QDir(folder).exists()) args << folder;
            }
            if (args.size() > 1) {
                args << "--json";
                QProcess proc;
                proc.start(bloodBin, args);
                if (proc.waitForFinished(4000) && proc.exitCode() == 0) {
                    const QJsonDocument doc = QJsonDocument::fromJson(proc.readAllStandardOutput());
                    if (doc.isArray()) {
                        usedBlood = true;
                        for (const auto& v : doc.array()) {
                            const QJsonObject o = v.toObject();
                            const QString abs = o["path"].toString();
                            if (abs.isEmpty() || seen.contains(abs)) continue;
                            seen.insert(abs);
                            TrackInfo t{abs, o["title"].toString(), o["artist"].toString(), o["folder"].toString()};
                            m_byPath.insert(abs, t);
                            m_library.push_back(t);
                        }
                    }
                }
            }
        }
        if (!usedBlood) {
            for (const QString& folder : m_folders) {
                if (!QDir(folder).exists()) continue;
                QDirIterator it(folder, QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
                while (it.hasNext()) addPath(it.next());
            }
        }
        for (const QString& file : m_extraFiles) addPath(file);

        std::sort(m_library.begin(), m_library.end(), [](const TrackInfo& a, const TrackInfo& b) {
            const int ac = a.artist.compare(b.artist, Qt::CaseInsensitive);
            if (ac != 0) return ac < 0;
            return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
        });
    }

    void refreshSidebar() {
        const QString prev = m_activeNav;
        m_navList->blockSignals(true);
        m_navList->clear();
        m_navKeys.clear();

        auto addNav = [this](const QString& key, const QString& label) {
            m_navKeys.push_back(key);
            m_navList->addItem(label);
        };
        addNav("all", "All Tracks");
        addNav("favorites", "Favorites");
        addNav("queue", "Queue (Undo)");
        addNav("lyrics", "Synced Lyrics");
        addNav("eq", "Equalizer");

        QStringList names = m_playlists.keys();
        names.sort(Qt::CaseInsensitive);
        for (const QString& name : names) {
            addNav("pl:" + name, "♪  " + name);
        }

        const int idx = qMax(0, static_cast<int>(m_navKeys.indexOf(prev)));
        m_navList->setCurrentRow(idx);
        m_activeNav = m_navKeys[idx];
        m_navList->blockSignals(false);
    }

    QVector<TrackInfo> activeSourceTracks() const {
        if (m_activeNav == "favorites") {
            QVector<TrackInfo> out;
            for (const TrackInfo& t : m_library) {
                if (m_favorites.contains(t.path)) out.push_back(t);
            }
            return out;
        }
        if (m_activeNav.startsWith("pl:")) {
            const QString name = m_activeNav.mid(3);
            QVector<TrackInfo> out;
            for (const QString& p : m_playlists.value(name)) {
                auto it = m_byPath.constFind(p);
                if (it != m_byPath.constEnd()) out.push_back(it.value());
                else if (QFileInfo::exists(p)) out.push_back(makeTrackInfo(p));
            }
            return out;
        }
        return m_library;
    }

    void refreshTrackView() {
        const bool isPl = m_activeNav.startsWith("pl:");
        m_delPlBtn->setVisible(isPl);
        if (m_activeNav == "favorites") m_viewTitleLbl->setText("Favorites");
        else if (isPl) m_viewTitleLbl->setText(m_activeNav.mid(3));
        else m_viewTitleLbl->setText("All Tracks");

        const QString q = m_search->text().trimmed().toLower();
        m_visibleTracks.clear();
        for (const TrackInfo& t : activeSourceTracks()) {
            if (!q.isEmpty() &&
                !t.title.toLower().contains(q) &&
                !t.artist.toLower().contains(q) &&
                !t.folder.toLower().contains(q)) {
                continue;
            }
            m_visibleTracks.push_back(t);
        }
        m_viewCountLbl->setText(QStringLiteral("  %1 track%2")
            .arg(m_visibleTracks.size())
            .arg(m_visibleTracks.size() == 1 ? "" : "s"));

        m_trackTable->setRowCount(static_cast<int>(m_visibleTracks.size()));
        for (int i = 0; i < m_visibleTracks.size(); ++i) {
            const TrackInfo& t = m_visibleTracks[i];
            const bool playing = (t.path == m_currentPath);
            auto* titleIt = new QTableWidgetItem(playing ? ("▶  " + t.title) : t.title);
            if (playing) titleIt->setForeground(QColor(design::kAccent));
            auto* artistIt = new QTableWidgetItem(t.artist);
            artistIt->setForeground(QColor(design::kFgSecondary));
            auto* folderIt = new QTableWidgetItem(t.folder);
            folderIt->setForeground(QColor(design::kFgMuted));
            auto* favIt = new QTableWidgetItem(m_favorites.contains(t.path) ? "★" : "☆");
            favIt->setTextAlignment(Qt::AlignCenter);
            favIt->setForeground(m_favorites.contains(t.path) ? QColor(design::kAccent) : QColor(design::kFgMuted));
            m_trackTable->setItem(i, 0, titleIt);
            m_trackTable->setItem(i, 1, artistIt);
            m_trackTable->setItem(i, 2, folderIt);
            m_trackTable->setItem(i, 3, favIt);
            m_trackTable->setRowHeight(i, 34);
        }
    }

    void toggleFavoriteAtRow(int row) {
        if (row < 0 || row >= m_visibleTracks.size()) return;
        const QString p = m_visibleTracks[row].path;
        if (m_favorites.contains(p)) m_favorites.remove(p);
        else m_favorites.insert(p);
        refreshTrackView();
    }

    void createPlaylist() {
        bool ok = false;
        const QString name = QInputDialog::getText(this, "New Playlist", "Playlist name:", QLineEdit::Normal, "", &ok).trimmed();
        if (!ok || name.isEmpty()) return;
        if (!m_playlists.contains(name)) m_playlists.insert(name, {});
        m_activeNav = "pl:" + name;
        refreshSidebar();
        refreshTrackView();
        m_stack->setCurrentIndex(0);
    }

    void deleteActivePlaylist() {
        if (!m_activeNav.startsWith("pl:")) return;
        const QString name = m_activeNav.mid(3);
        if (QMessageBox::question(this, "Delete Playlist",
                QStringLiteral("Delete playlist \"%1\"? (Audio files are untouched.)").arg(name),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
        m_playlists.remove(name);
        m_activeNav = "all";
        refreshSidebar();
        refreshTrackView();
    }

    void addFolder() {
        const QString dir = QFileDialog::getExistingDirectory(this, "Add Music Folder", QDir::homePath());
        if (dir.isEmpty()) return;
        if (!m_folders.contains(dir)) m_folders.push_back(dir);
        rescanLibrary();
        refreshTrackView();
    }

    void addFiles() {
        const QStringList files = QFileDialog::getOpenFileNames(
            this, "Add Audio Files", QDir::homePath(),
            "Audio Files (*.mp3 *.flac *.ogg *.opus *.wav *.m4a *.aac *.aiff *.wma)");
        if (files.isEmpty()) return;
        for (const QString& f : files) {
            if (!m_extraFiles.contains(f)) m_extraFiles.push_back(f);
        }
        rescanLibrary();
        refreshTrackView();
    }

    void showTrackMenu(const QPoint& pos) {
        const int row = m_trackTable->currentRow();
        if (row < 0 || row >= m_visibleTracks.size()) return;
        const TrackInfo t = m_visibleTracks[row];
        QMenu menu(this);
        connect(menu.addAction("Play Now"), &QAction::triggered, this, [this, row]() { playVisibleTracks(row); });
        connect(menu.addAction("Add to Queue"), &QAction::triggered, this, [this, t]() {
            pushUndo();
            m_queue.push_back(t.path);
            refreshQueueView();
        });
        connect(menu.addAction(m_favorites.contains(t.path) ? "Remove Favorite" : "Add to Favorites"),
                &QAction::triggered, this, [this, row]() { toggleFavoriteAtRow(row); });

        if (!m_playlists.isEmpty()) {
            QMenu* plMenu = menu.addMenu("Add to Playlist");
            for (const QString& name : m_playlists.keys()) {
                connect(plMenu->addAction(name), &QAction::triggered, this, [this, name, t]() {
                    auto& list = m_playlists[name];
                    if (!list.contains(t.path)) list.push_back(t.path);
                });
            }
        }
        if (m_activeNav.startsWith("pl:")) {
            const QString plName = m_activeNav.mid(3);
            connect(menu.addAction("Remove from Playlist"), &QAction::triggered, this, [this, plName, t]() {
                m_playlists[plName].removeAll(t.path);
                refreshTrackView();
            });
        }
        menu.exec(m_trackTable->viewport()->mapToGlobal(pos));
    }

    // --- Queue with Undo ---
    void pushUndo() {
        m_undoStack.push_back(m_queue);
        if (m_undoStack.size() > kMaxUndoSnapshots) m_undoStack.removeFirst();
        m_undoBtn->setEnabled(true);
    }

    void undoQueue() {
        if (m_undoStack.isEmpty()) return;
        m_queue = m_undoStack.takeLast();
        m_undoBtn->setEnabled(!m_undoStack.isEmpty());
        m_queueIndex = m_currentPath.isEmpty() ? -1 : static_cast<int>(m_queue.indexOf(m_currentPath));
        refreshQueueView();
    }

    void refreshQueueView() {
        m_queueList->clear();
        for (int i = 0; i < m_queue.size(); ++i) {
            const QString& p = m_queue[i];
            const TrackInfo t = m_byPath.contains(p) ? m_byPath.value(p) : makeTrackInfo(p);
            const QString prefix = (i == m_queueIndex) ? "▶  " : QStringLiteral("%1.  ").arg(i + 1);
            auto* it = new QListWidgetItem(prefix + t.title + "  —  " + t.artist);
            if (i == m_queueIndex) it->setForeground(QColor(design::kAccent));
            m_queueList->addItem(it);
        }
    }

    void moveQueueItem(int delta) {
        const int row = m_queueList->currentRow();
        const int target = row + delta;
        if (row < 0 || target < 0 || target >= m_queue.size()) return;
        pushUndo();
        m_queue.swapItemsAt(row, target);
        if (m_queueIndex == row) m_queueIndex = target;
        else if (m_queueIndex == target) m_queueIndex = row;
        refreshQueueView();
        m_queueList->setCurrentRow(target);
    }

    void removeQueueItem() {
        const int row = m_queueList->currentRow();
        if (row < 0 || row >= m_queue.size()) return;
        pushUndo();
        m_queue.removeAt(row);
        if (row < m_queueIndex) --m_queueIndex;
        else if (row == m_queueIndex) m_queueIndex = -1;
        refreshQueueView();
    }

    void shuffleQueue() {
        if (m_queue.size() < 2) return;
        pushUndo();
        for (int i = static_cast<int>(m_queue.size()) - 1; i > 0; --i) {
            const int j = QRandomGenerator::global()->bounded(i + 1);
            m_queue.swapItemsAt(i, j);
        }
        m_queueIndex = m_currentPath.isEmpty() ? -1 : static_cast<int>(m_queue.indexOf(m_currentPath));
        refreshQueueView();
    }

    void clearQueue() {
        if (m_queue.isEmpty()) return;
        pushUndo();
        m_queue.clear();
        m_queueIndex = -1;
        refreshQueueView();
    }

    void playVisibleTracks(int startRow) {
        if (m_visibleTracks.isEmpty()) return;
        pushUndo();
        m_queue.clear();
        m_queue.reserve(m_visibleTracks.size());
        for (const TrackInfo& t : m_visibleTracks) m_queue.push_back(t.path);
        const int idx = qBound(0, startRow, static_cast<int>(m_queue.size()) - 1);
        playQueueIndex(idx);
    }

    void playQueueIndex(int idx) {
        if (idx < 0 || idx >= m_queue.size()) return;
        const QString path = m_queue[idx];
        if (!QFileInfo::exists(path)) {
            m_statusLbl->setText("File missing: " + QFileInfo(path).fileName());
            return;
        }
        m_queueIndex = idx;
        m_currentPath = path;
        m_position = 0.0;
        m_duration = 0.0;
        m_paused = false;
        m_activeLyricRow = -1;
        loadLyricsFor(path);
        updateNowPlayingUi();
        refreshTrackView();
        refreshQueueView();

        if (!m_mpvBin.isEmpty()) {
            m_statusLbl->clear();
            sendCmd(QJsonArray{"loadfile", path, "replace"});
            sendCmd(QJsonArray{"set_property", "pause", false});
        }
    }

    void playNext(bool fromEof) {
        if (m_queue.isEmpty()) return;
        if (fromEof && m_repeatMode == 2 && m_queueIndex >= 0) {
            playQueueIndex(m_queueIndex);
            return;
        }
        if (m_shuffle && m_queue.size() > 1) {
            int next = m_queueIndex;
            while (next == m_queueIndex) next = QRandomGenerator::global()->bounded(static_cast<int>(m_queue.size()));
            playQueueIndex(next);
            return;
        }
        int next = m_queueIndex + 1;
        if (next >= m_queue.size()) {
            if (m_repeatMode == 1 || !fromEof) next = 0;
            else {
                m_paused = true;
                updateNowPlayingUi();
                return;
            }
        }
        playQueueIndex(next);
    }

    void playPrev() {
        if (m_position > 3.0) {
            seekTo(0.0);
            return;
        }
        if (m_queue.isEmpty()) return;
        int prev = m_queueIndex - 1;
        if (prev < 0) prev = static_cast<int>(m_queue.size()) - 1;
        playQueueIndex(prev);
    }

    void togglePause() {
        if (m_currentPath.isEmpty()) {
            if (!m_queue.isEmpty()) playQueueIndex(0);
            else if (!m_visibleTracks.isEmpty()) playVisibleTracks(0);
            return;
        }
        m_paused = !m_paused;
        sendCmd(QJsonArray{"set_property", "pause", m_paused});
        updateNowPlayingUi();
    }

    void toggleMute() {
        m_muted = !m_muted;
        m_muteBtn->setText(m_muted ? "Muted" : "Vol");
        sendCmd(QJsonArray{"set_property", "mute", m_muted});
    }

    void seekTo(double secs) {
        sendCmd(QJsonArray{"seek", qMax(0.0, secs), "absolute"});
    }

    void writeNowPlaying(bool playing, const QString& title, const QString& artist) const {
        const QString path = nowPlayingFilePath();
        QJsonObject obj;
        obj["playing"] = playing;
        obj["title"] = title;
        obj["artist"] = artist;
        obj["pid"] = static_cast<qint64>(::getpid());
        QSaveFile f(path);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
            if (f.commit()) ::chmod(path.toUtf8().constData(), 0600);
        }
    }

    void updateNowPlayingUi() {
        if (m_currentPath.isEmpty()) {
            m_nowTitleLbl->setText("Nothing playing");
            m_nowArtistLbl->setText("Pick a local track from your library");
            m_playBtn->setText("▶");
            m_art->setPlaying(false);
            writeNowPlaying(false, {}, {});
            return;
        }
        const TrackInfo t = m_byPath.contains(m_currentPath) ? m_byPath.value(m_currentPath) : makeTrackInfo(m_currentPath);
        m_nowTitleLbl->setText(t.title);
        m_nowArtistLbl->setText(t.artist);
        m_playBtn->setText(m_paused ? "▶" : "❚❚");
        m_art->setPlaying(!m_paused);
        writeNowPlaying(!m_paused, t.title, t.artist);
    }

    // --- Offline .lrc Lyrics ---
    void loadLyricsFor(const QString& audioPath) {
        m_lyricsList->clear();
        m_lyrics.clear();
        m_activeLyricRow = -1;
        const QString lrc = sidecarLrcPath(audioPath);
        if (lrc.isEmpty()) {
            m_lrcInfoLbl->setText("No local .lrc sidecar found");
            m_lyricsList->addItem("Place a matching .lrc file beside the track for offline synced lyrics.");
            return;
        }
        bool usedBlood = false;
        const QString bloodBin = QStringLiteral("/usr/local/bin/coustom-music-index");
        if (QFileInfo::exists(bloodBin)) {
            QProcess proc;
            proc.start(bloodBin, {"lrc", lrc, "--json"});
            if (proc.waitForFinished(2500) && proc.exitCode() == 0) {
                const QJsonDocument doc = QJsonDocument::fromJson(proc.readAllStandardOutput());
                if (doc.isArray()) {
                    usedBlood = true;
                    for (const auto& v : doc.array()) {
                        const QJsonObject o = v.toObject();
                        m_lyrics.push_back({o["time_ms"].toDouble() / 1000.0, o["text"].toString()});
                    }
                }
            }
        }
        if (!usedBlood) m_lyrics = parseLrc(lrc);
        m_lrcInfoLbl->setText(QStringLiteral("%1 · %2 lines").arg(QFileInfo(lrc).fileName()).arg(m_lyrics.size()));
        for (const LyricLine& ln : m_lyrics) {
            m_lyricsList->addItem(ln.text);
        }
    }

    void syncLyricHighlight(double posSec) {
        if (m_lyrics.isEmpty()) return;
        // O(log n) lookup for active lyric line
        auto it = std::upper_bound(m_lyrics.begin(), m_lyrics.end(), posSec,
            [](double t, const LyricLine& ln) { return t < ln.timeSec; });
        const int idx = static_cast<int>(it - m_lyrics.begin()) - 1;
        if (idx >= 0 && idx != m_activeLyricRow) {
            m_activeLyricRow = idx;
            m_lyricsList->setCurrentRow(idx);
            m_lyricsList->scrollToItem(m_lyricsList->item(idx), QAbstractItemView::PositionAtCenter);
        }
    }

    // --- 6-Band Equalizer ---
    void applyEqPreset(const std::array<int, 6>& vals) {
        for (int i = 0; i < 6; ++i) {
            m_eqSliders[i]->blockSignals(true);
            m_eqSliders[i]->setValue(vals[i]);
            m_eqSliders[i]->blockSignals(false);
            m_eqGains[i] = vals[i];
            m_eqDbLabels[i]->setText(QStringLiteral("%1%2 dB").arg(vals[i] > 0 ? "+" : "").arg(vals[i]));
        }
        applyEqualizer();
    }

    void applyEqualizer() {
        bool allZero = true;
        QStringList filters;
        for (int i = 0; i < 6; ++i) {
            if (m_eqGains[i] != 0) allZero = false;
            filters.push_back(QStringLiteral("equalizer=f=%1:t=q:w=1.2:g=%2")
                .arg(kEqFreqs[i]).arg(m_eqGains[i]));
        }
        const QString af = allZero ? QString() : QStringLiteral("lavfi=[%1]").arg(filters.join(','));
        sendCmd(QJsonArray{"set_property", "af", af});
    }

    // --- Private AF_UNIX mpv IPC (zero network, zero polling) ---
    void startMpv() {
        ::unlink(m_sockPath.toUtf8().constData());
        m_mpv = new QProcess(this);
        const QStringList args = {
            "--no-config",
            "--load-scripts=no",
            "--no-video",
            "--no-ytdl",
            "--no-terminal",
            "--audio-display=no",
            "--hwdec=no",
            "--idle=yes",
            "--gapless-audio=yes",
            QStringLiteral("--volume=%1").arg(m_volume),
            "--input-ipc-server=" + m_sockPath,
        };
        m_mpv->start(m_mpvBin, args);
        m_connectTries = 0;
        tryConnectIpc();
    }

    void tryConnectIpc() {
        if (m_ipcFd >= 0 || !m_mpv) return;
        const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0) return;
        struct sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        const QByteArray raw = m_sockPath.toUtf8();
        if (static_cast<size_t>(raw.size()) >= sizeof(addr.sun_path)) {
            ::close(fd);
            return;
        }
        std::copy(raw.constBegin(), raw.constEnd(), addr.sun_path);
        if (::connect(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) == 0) {
            m_ipcFd = fd;
            m_notifier = new QSocketNotifier(m_ipcFd, QSocketNotifier::Read, this);
            connect(m_notifier, &QSocketNotifier::activated, this, [this]() { onIpcReadable(); });
            sendCmd(QJsonArray{"observe_property", 1, "time-pos"});
            sendCmd(QJsonArray{"observe_property", 2, "duration"});
            sendCmd(QJsonArray{"observe_property", 3, "pause"});
            applyEqualizer();
            flushPending();
            return;
        }
        ::close(fd);
        if (++m_connectTries < 20) {
            QTimer::singleShot(80, this, [this]() { tryConnectIpc(); });
        } else {
            m_statusLbl->setText("Could not connect to mpv IPC socket.");
        }
    }

    void sendCmd(const QJsonArray& command) {
        QJsonObject msg;
        msg["command"] = command;
        const QByteArray line = QJsonDocument(msg).toJson(QJsonDocument::Compact) + "\n";
        if (m_ipcFd < 0) {
            if (m_pendingCmds.size() < 24) m_pendingCmds.push_back(line);
            return;
        }
        const char* ptr = line.constData();
        ssize_t left = line.size();
        while (left > 0) {
            const ssize_t n = ::write(m_ipcFd, ptr, static_cast<size_t>(left));
            if (n <= 0) break;
            ptr += n;
            left -= n;
        }
    }

    void flushPending() {
        for (const QByteArray& line : m_pendingCmds) {
            const ssize_t n = ::write(m_ipcFd, line.constData(), static_cast<size_t>(line.size()));
            Q_UNUSED(n);
        }
        m_pendingCmds.clear();
    }

    void onIpcReadable() {
        if (m_ipcFd < 0) return;
        char buf[4096];
        const ssize_t n = ::read(m_ipcFd, buf, sizeof(buf));
        if (n <= 0) return;
        m_readBuf.append(buf, n);
        while (true) {
            const qsizetype nl = m_readBuf.indexOf('\n');
            if (nl < 0) break;
            const QByteArray line = m_readBuf.left(nl);
            m_readBuf.remove(0, nl + 1);
            handleIpcLine(line);
        }
    }

    void handleIpcLine(const QByteArray& line) {
        const QJsonObject obj = QJsonDocument::fromJson(line).object();
        const QString ev = obj["event"].toString();
        if (ev == "property-change") {
            const QString name = obj["name"].toString();
            const QJsonValue propVal = obj["data"];
            if (name == "time-pos" && propVal.isDouble()) {
                m_position = propVal.toDouble();
                m_posLbl->setText(fmtTime(m_position));
                if (!m_seeking && m_duration > 0.0) {
                    m_seekSlider->setValue(qBound(0, qRound(1000.0 * m_position / m_duration), 1000));
                }
                syncLyricHighlight(m_position);
            } else if (name == "duration" && propVal.isDouble()) {
                m_duration = propVal.toDouble();
                m_durLbl->setText(fmtTime(m_duration));
            } else if (name == "pause" && propVal.isBool()) {
                m_paused = propVal.toBool();
                updateNowPlayingUi();
            }
        } else if (ev == "end-file" && obj["reason"].toString() == "eof") {
            playNext(true);
        }
    }

    void stopMpv() {
        if (m_notifier) {
            delete m_notifier;
            m_notifier = nullptr;
        }
        if (m_ipcFd >= 0) {
            const QByteArray quit = "{\"command\":[\"quit\"]}\n";
            const ssize_t n = ::write(m_ipcFd, quit.constData(), static_cast<size_t>(quit.size()));
            Q_UNUSED(n);
            ::close(m_ipcFd);
            m_ipcFd = -1;
        }
        if (m_mpv) {
            if (!m_mpv->waitForFinished(600)) {
                m_mpv->terminate();
                if (!m_mpv->waitForFinished(400)) m_mpv->kill();
            }
            delete m_mpv;
            m_mpv = nullptr;
        }
        ::unlink(m_sockPath.toUtf8().constData());
    }

    // State
    QString m_mpvBin;
    QString m_sockPath;
    QProcess* m_mpv = nullptr;
    QSocketNotifier* m_notifier = nullptr;
    int m_ipcFd = -1;
    int m_connectTries = 0;
    QByteArray m_readBuf;
    QVector<QByteArray> m_pendingCmds;

    QStringList m_folders;
    QStringList m_extraFiles;
    QVector<TrackInfo> m_library;
    QHash<QString, TrackInfo> m_byPath;
    QVector<TrackInfo> m_visibleTracks;
    QSet<QString> m_favorites;
    QHash<QString, QStringList> m_playlists;
    QStringList m_queue;
    QVector<QStringList> m_undoStack;
    int m_queueIndex = -1;
    QString m_currentPath;
    QVector<LyricLine> m_lyrics;
    int m_activeLyricRow = -1;
    std::array<int, 6> m_eqGains = {0, 0, 0, 0, 0, 0};

    double m_position = 0.0;
    double m_duration = 0.0;
    int m_volume = 80;
    int m_repeatMode = 0;  // 0=off, 1=all, 2=one
    bool m_shuffle = false;
    bool m_muted = false;
    bool m_paused = true;
    bool m_seeking = false;
    QString m_activeNav = "all";
    QStringList m_navKeys;

    // UI
    QListWidget* m_navList = nullptr;
    QStackedWidget* m_stack = nullptr;
    QLabel* m_viewTitleLbl = nullptr;
    QLabel* m_viewCountLbl = nullptr;
    QLineEdit* m_search = nullptr;
    QPushButton* m_delPlBtn = nullptr;
    QTableWidget* m_trackTable = nullptr;
    QListWidget* m_queueList = nullptr;
    QPushButton* m_undoBtn = nullptr;
    QListWidget* m_lyricsList = nullptr;
    QLabel* m_lrcInfoLbl = nullptr;
    std::array<QSlider*, 6> m_eqSliders{};
    std::array<QLabel*, 6> m_eqDbLabels{};
    ArtBadge* m_art = nullptr;
    QLabel* m_nowTitleLbl = nullptr;
    QLabel* m_nowArtistLbl = nullptr;
    QLabel* m_statusLbl = nullptr;
    QPushButton* m_shufBtn = nullptr;
    QPushButton* m_playBtn = nullptr;
    QPushButton* m_repBtn = nullptr;
    QLabel* m_posLbl = nullptr;
    QLabel* m_durLbl = nullptr;
    QSlider* m_seekSlider = nullptr;
    QPushButton* m_muteBtn = nullptr;
    QSlider* m_volSlider = nullptr;
};

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("Music");
    QStringList args;
    for (int i = 1; i < argc; ++i) args.push_back(QString::fromLocal8Bit(argv[i]));
    MusicWindow win(args);
    win.show();
    return app.exec();
}
