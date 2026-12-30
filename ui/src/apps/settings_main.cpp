#include "../blood.hpp"
#include "../design.hpp"
#include "../icons.hpp"

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLinearGradient>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QWidget>

using namespace coustom;

namespace {

QString findBloodBin(const QString& name) {
    const QString sys = "/usr/local/bin/" + name;
    return QFileInfo::exists(sys) ? sys : QString();
}

QByteArray runSyncJson(const QString& bin, const QStringList& args) {
    if (bin.isEmpty()) return {};
    QProcess p;
    p.start(bin, args);
    if (!p.waitForFinished(4000) || p.exitCode() != 0) return {};
    return p.readAllStandardOutput();
}

class WallpaperPreview : public QFrame {
public:
    WallpaperPreview() {
        setFixedSize(260, 146);
        setStyleSheet("border: 1px solid rgba(255,255,255,34); border-radius: 12px;");
    }
    void setSource(const QString& path) {
        m_path = path;
        m_pm = (!path.isEmpty() && QFileInfo::exists(path)) ? QPixmap(path) : QPixmap();
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        QPainterPath clip;
        clip.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 11, 11);
        p.setClipPath(clip);
        if (!m_pm.isNull()) {
            const QPixmap sc = m_pm.scaled(size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            p.drawPixmap((width() - sc.width()) / 2, (height() - sc.height()) / 2, sc);
        } else {
            QLinearGradient g(0, 0, 0, height());
            g.setColorAt(0.0, QColor("#060913"));
            g.setColorAt(0.55, QColor("#121a35"));
            g.setColorAt(1.0, QColor("#0a0d17"));
            p.fillRect(rect(), g);
            QPainterPath aurora;
            aurora.moveTo(0, height() * 0.58);
            aurora.cubicTo(width() * 0.35, height() * 0.25, width() * 0.65, height() * 0.52, width(), height() * 0.22);
            aurora.lineTo(width(), height() * 0.62);
            aurora.cubicTo(width() * 0.65, height() * 0.72, width() * 0.35, height() * 0.48, 0, height() * 0.78);
            aurora.closeSubpath();
            QLinearGradient ag(0, 0, width(), height());
            ag.setColorAt(0.0, QColor(125, 207, 255, 85));
            ag.setColorAt(0.55, QColor(115, 218, 202, 105));
            ag.setColorAt(1.0, QColor(187, 154, 247, 90));
            p.fillPath(aurora, ag);
            QPainterPath ridge;
            ridge.moveTo(0, height());
            ridge.lineTo(0, height() * 0.76);
            ridge.cubicTo(width() * 0.3, height() * 0.60, width() * 0.6, height() * 0.85, width(), height() * 0.70);
            ridge.lineTo(width(), height());
            ridge.closeSubpath();
            p.fillPath(ridge, QColor("#0c0f1d"));
            p.setPen(QColor(228, 232, 247, 230));
            p.drawText(rect().adjusted(0, 0, 0, -14), Qt::AlignCenter, "Aurora Default");
        }
        p.setClipping(false);
        p.setPen(QPen(QColor(125, 207, 255, 85), 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 11, 11);
    }

private:
    QString m_path;
    QPixmap m_pm;
};

QFrame* makeCard(QVBoxLayout** outLay) {
    auto* card = new QFrame();
    card->setObjectName("Card");
    auto* lay = new QVBoxLayout(card);
    lay->setContentsMargins(20, 16, 20, 16);
    lay->setSpacing(12);
    *outLay = lay;
    return card;
}

class SettingsWindow : public QWidget {
public:
    explicit SettingsWindow(const QString& initialTab) {
        m_cfg = m_blood.loadConfig();
        setStyleSheet(design::appStyleSheet(m_cfg.accent));
        setWindowTitle("Settings — Coustom OS");
        setWindowIcon(icons::settings(32));
        resize(920, 620);

        auto* root = new QHBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        // Sidebar
        auto* side = new QWidget();
        side->setObjectName("Sidebar");
        side->setFixedWidth(220);
        auto* sLay = new QVBoxLayout(side);
        sLay->setContentsMargins(14, 18, 14, 18);
        sLay->setSpacing(4);

        auto* brandRow = new QHBoxLayout();
        auto* bIco = new QLabel();
        bIco->setPixmap(icons::settings(24).pixmap(24, 24));
        brandRow->addWidget(bIco);
        auto* bTxt = new QLabel("Settings");
        bTxt->setObjectName("CardTitle");
        brandRow->addWidget(bTxt);
        brandRow->addStretch(1);
        sLay->addLayout(brandRow);
        sLay->addSpacing(14);

        auto* sec = new QLabel("SYSTEM");
        sec->setObjectName("Overline");
        sec->setContentsMargins(8, 0, 0, 4);
        sLay->addWidget(sec);

        m_stack = new QStackedWidget();
        struct TabDef { QString key; QString label; QIcon icon; QWidget* page; };
        const QVector<TabDef> tabs = {
            {"appearance", "Appearance", icons::brandMark(18), buildAppearancePage()},
            {"display",    "Display",    icons::monitor(18),   buildDisplayPage()},
            {"network",    "Network",    icons::wifi(QColor(design::kAccent), true, true, 18), buildNetworkPage()},
            {"sound",      "Sound",      icons::volume(QColor(design::kAccentAlt), 70, false, true, 18), buildSoundPage()},
            {"about",      "About",      icons::sysinfo(18),   buildAboutPage()},
        };

        int startIdx = 0;
        for (int i = 0; i < tabs.size(); ++i) {
            auto* b = new QPushButton("  " + tabs[i].label);
            b->setObjectName("NavItem");
            b->setIcon(tabs[i].icon);
            b->setIconSize(QSize(18, 18));
            b->setCheckable(true);
            b->setCursor(Qt::PointingHandCursor);
            m_stack->addWidget(tabs[i].page);
            m_navBtns.push_back(b);
            sLay->addWidget(b);
            if (tabs[i].key == initialTab.toLower()) startIdx = i;
            connect(b, &QPushButton::clicked, this, [this, i]() { selectTab(i); });
        }
        sLay->addStretch(1);
        root->addWidget(side);

        auto* contentWrap = new QScrollArea();
        contentWrap->setWidgetResizable(true);
        contentWrap->setWidget(m_stack);
        root->addWidget(contentWrap, 1);

        // Live Blood updates
        connect(&m_blood, &blood::BloodClient::statusUpdated, this, [this](const blood::StatusSnapshot& s) {
            applySound(s.volume);
            applyNetwork(s.network);
        });
        connect(&m_blood, &blood::BloodClient::volumeChanged, this, [this](const blood::VolumeStatus& v) {
            applySound(v);
        });
        connect(&m_blood, &blood::BloodClient::networkChanged, this, [this](const blood::NetworkStatus& n) {
            applyNetwork(n);
        });
        connect(&m_blood, &blood::BloodClient::sysInfoUpdated, this, [this](const blood::SysInfo& info) {
            applyAbout(info);
        });

        selectTab(startIdx);
        m_blood.refreshStatus();
        m_blood.refreshSysInfo();
        refreshDisplay();
        refreshConnections();
    }

private:
    void selectTab(int idx) {
        m_stack->setCurrentIndex(idx);
        for (int i = 0; i < m_navBtns.size(); ++i) m_navBtns[i]->setChecked(i == idx);
    }

    QWidget* wrapPage(const QString& title, const QString& subtitle, QVBoxLayout** bodyOut) {
        auto* page = new QWidget();
        auto* lay = new QVBoxLayout(page);
        lay->setContentsMargins(32, 26, 32, 26);
        lay->setSpacing(16);
        auto* t = new QLabel(title);
        t->setObjectName("Title");
        lay->addWidget(t);
        auto* sub = new QLabel(subtitle);
        sub->setObjectName("Subtitle");
        lay->addWidget(sub);
        *bodyOut = lay;
        return page;
    }

    QWidget* buildAppearancePage() {
        QVBoxLayout* lay = nullptr;
        QWidget* page = wrapPage("Appearance", "Personalize wallpaper, accent color, and typography.", &lay);

        QVBoxLayout* wpLay = nullptr;
        auto* wpCard = makeCard(&wpLay);
        auto* wpTitle = new QLabel("Wallpaper");
        wpTitle->setObjectName("CardTitle");
        wpLay->addWidget(wpTitle);

        auto* row = new QHBoxLayout();
        row->setSpacing(20);
        m_wpPreview = new WallpaperPreview();
        m_wpPreview->setSource(m_cfg.wallpaper);
        row->addWidget(m_wpPreview);

        auto* right = new QVBoxLayout();
        right->setSpacing(10);
        auto* pickBtn = new QPushButton("Choose Image…");
        pickBtn->setObjectName("Primary");
        pickBtn->setCursor(Qt::PointingHandCursor);
        connect(pickBtn, &QPushButton::clicked, this, [this]() {
            const QString p = QFileDialog::getOpenFileName(
                this, "Choose Wallpaper", QDir::homePath(),
                "Images (*.png *.jpg *.jpeg *.bmp *.webp)");
            if (!p.isEmpty()) {
                m_cfg.wallpaper = p;
                m_wpPreview->setSource(p);
                m_blood.setConfigValue("wallpaper", p);
            }
        });
        right->addWidget(pickBtn);

        auto* defBtn = new QPushButton("Use Aurora Default");
        defBtn->setCursor(Qt::PointingHandCursor);
        connect(defBtn, &QPushButton::clicked, this, [this]() {
            m_cfg.wallpaper.clear();
            m_wpPreview->setSource("");
            m_blood.setConfigValue("wallpaper", "");
        });
        right->addWidget(defBtn);

        auto* modeRow = new QHBoxLayout();
        auto* mLbl = new QLabel("Mode");
        mLbl->setObjectName("Muted");
        modeRow->addWidget(mLbl);
        auto* modeBox = new QComboBox();
        modeBox->addItems({"fill", "fit", "stretch", "center", "tile"});
        modeBox->setCurrentText(m_cfg.wallpaperMode);
        connect(modeBox, &QComboBox::currentTextChanged, this, [this](const QString& m) {
            m_blood.setConfigValue("wallpaper_mode", m);
        });
        modeRow->addWidget(modeBox, 1);
        right->addLayout(modeRow);
        right->addStretch(1);
        row->addLayout(right, 1);
        wpLay->addLayout(row);
        lay->addWidget(wpCard);

        QVBoxLayout* accLay = nullptr;
        auto* accCard = makeCard(&accLay);
        auto* accTitle = new QLabel("Accent Color");
        accTitle->setObjectName("CardTitle");
        accLay->addWidget(accTitle);

        auto* swRow = new QHBoxLayout();
        swRow->setSpacing(10);
        const QList<QPair<QString, QString>> swatches = {
            {"Cyan", "#7dcfff"}, {"Violet", "#bb9af7"}, {"Blue", "#7aa2f7"},
            {"Mint", "#73daca"}, {"Amber", "#e0af68"}, {"Rose", "#f7768e"},
        };
        for (const auto& [name, hex] : swatches) {
            auto* sw = new QPushButton();
            sw->setFixedSize(36, 36);
            sw->setToolTip(name);
            sw->setCursor(Qt::PointingHandCursor);
            const bool active = (m_cfg.accent.compare(hex, Qt::CaseInsensitive) == 0);
            sw->setStyleSheet(QStringLiteral(
                "QPushButton { background: %1; border: %2px solid %3; border-radius: 18px; padding: 0; }")
                .arg(hex)
                .arg(active ? 3 : 1)
                .arg(active ? "#ffffff" : "rgba(255,255,255,60)"));
            connect(sw, &QPushButton::clicked, this, [this, hex]() {
                m_cfg.accent = hex;
                m_blood.setConfigValue("accent", hex);
                setStyleSheet(design::appStyleSheet(hex));
            });
            swRow->addWidget(sw);
        }
        swRow->addStretch(1);
        accLay->addLayout(swRow);

        auto* fontRow = new QHBoxLayout();
        auto* fLbl = new QLabel("UI Font Size (pt)");
        fontRow->addWidget(fLbl);
        fontRow->addStretch(1);
        auto* fontSpin = new QSpinBox();
        fontSpin->setRange(8, 16);
        fontSpin->setValue(m_cfg.fontSize);
        connect(fontSpin, &QSpinBox::valueChanged, this, [this](int val) {
            m_blood.setConfigValue("font_size", QString::number(val));
        });
        fontRow->addWidget(fontSpin);
        accLay->addLayout(fontRow);
        lay->addWidget(accCard);
        lay->addStretch(1);
        return page;
    }

    QWidget* buildDisplayPage() {
        QVBoxLayout* lay = nullptr;
        QWidget* page = wrapPage("Display", "Adjust screen resolution powered by coustom-display.", &lay);
        QVBoxLayout* cLay = nullptr;
        auto* card = makeCard(&cLay);
        m_dispInfoLbl = new QLabel("Detecting display…");
        m_dispInfoLbl->setObjectName("CardTitle");
        cLay->addWidget(m_dispInfoLbl);
        auto* row = new QHBoxLayout();
        m_dispCombo = new QComboBox();
        row->addWidget(m_dispCombo, 1);
        auto* applyBtn = new QPushButton("Apply");
        applyBtn->setObjectName("Primary");
        applyBtn->setCursor(Qt::PointingHandCursor);
        connect(applyBtn, &QPushButton::clicked, this, [this]() {
            const QString mode = m_dispCombo->currentText();
            const QString bin = findBloodBin("coustom-display");
            if (!bin.isEmpty() && !mode.isEmpty()) {
                QProcess::startDetached(bin, {"set", mode});
            }
        });
        row->addWidget(applyBtn);
        auto* refBtn = new QPushButton("Refresh");
        connect(refBtn, &QPushButton::clicked, this, [this]() { refreshDisplay(); });
        row->addWidget(refBtn);
        cLay->addLayout(row);
        lay->addWidget(card);
        lay->addStretch(1);
        return page;
    }

    void refreshDisplay() {
        m_dispCombo->clear();
        const QByteArray raw = runSyncJson(findBloodBin("coustom-display"), {"--json"});
        if (raw.isEmpty()) {
            m_dispInfoLbl->setText("coustom-display unavailable");
            return;
        }
        const QJsonObject obj = QJsonDocument::fromJson(raw).object();
        const QString out = obj["output"].toString();
        const QString cur = obj["current"].toString();
        m_dispInfoLbl->setText(out.isEmpty() ? "No display detected" : QStringLiteral("%1  —  %2").arg(out, cur));
        for (const auto& v : obj["modes"].toArray()) {
            const QString m = v.isString() ? v.toString() : v.toObject()["mode"].toString();
            if (!m.isEmpty()) m_dispCombo->addItem(m);
        }
        if (!cur.isEmpty()) m_dispCombo->setCurrentText(cur);
    }

    QWidget* buildNetworkPage() {
        QVBoxLayout* lay = nullptr;
        QWidget* page = wrapPage("Network", "Manage Ethernet and Wi-Fi connections via coustom-status.", &lay);
        QVBoxLayout* cLay = nullptr;
        auto* card = makeCard(&cLay);
        auto* head = new QHBoxLayout();
        m_netStateLbl = new QLabel("Checking…");
        m_netStateLbl->setObjectName("CardTitle");
        head->addWidget(m_netStateLbl);
        head->addStretch(1);
        m_wifiBtn = new QPushButton("Toggle Wi-Fi");
        m_wifiBtn->hide();
        connect(m_wifiBtn, &QPushButton::clicked, this, [this]() {
            m_blood.setWifiEnabled(!m_wifiEnabled);
        });
        head->addWidget(m_wifiBtn);
        cLay->addLayout(head);
        m_netDetailLbl = new QLabel();
        m_netDetailLbl->setObjectName("Muted");
        cLay->addWidget(m_netDetailLbl);
        lay->addWidget(card);

        auto* listHead = new QHBoxLayout();
        auto* lLbl = new QLabel("AVAILABLE NETWORKS");
        lLbl->setObjectName("Overline");
        listHead->addWidget(lLbl);
        listHead->addStretch(1);
        auto* ref = new QPushButton("Rescan");
        connect(ref, &QPushButton::clicked, this, [this]() { refreshConnections(); });
        listHead->addWidget(ref);
        lay->addLayout(listHead);

        m_netList = new QListWidget();
        lay->addWidget(m_netList, 1);
        return page;
    }

    void refreshConnections() {
        m_netList->clear();
        const QByteArray raw = runSyncJson(findBloodBin("coustom-status"), {"connections", "--json"});
        if (raw.isEmpty()) {
            m_netList->addItem("No network list available (NetworkManager inactive or offline).");
            return;
        }
        const QJsonArray arr = QJsonDocument::fromJson(raw).array();
        for (const auto& item : arr) {
            const QJsonObject o = item.toObject();
            const QString name = o["name"].toString();
            const QString kind = o["type"].toString();
            const bool active = o["active"].toBool();
            if (!name.isEmpty()) {
                m_netList->addItem(QStringLiteral("%1  (%2)%3").arg(name, kind, active ? "  — Active" : ""));
            }
        }
        if (m_netList->count() == 0) m_netList->addItem("No connections found.");
    }

    void applyNetwork(const blood::NetworkStatus& n) {
        m_wifiEnabled = n.wifiEnabled;
        if (!n.available) {
            m_netStateLbl->setText("Unavailable");
            m_netDetailLbl->setText(n.detail);
            m_wifiBtn->hide();
            return;
        }
        m_netStateLbl->setText(n.connected ? (n.connType == "ethernet" ? "Connected (Ethernet)" : "Connected") : "Disconnected");
        m_netDetailLbl->setText(n.detail);
        if (n.wifiAvailable) {
            m_wifiBtn->setText(n.wifiEnabled ? "Turn Wi-Fi Off" : "Turn Wi-Fi On");
            m_wifiBtn->show();
        } else {
            m_wifiBtn->hide();
        }
    }

    QWidget* buildSoundPage() {
        QVBoxLayout* lay = nullptr;
        QWidget* page = wrapPage("Sound", "Output volume and mute state powered by coustom-status.", &lay);
        QVBoxLayout* cLay = nullptr;
        auto* card = makeCard(&cLay);
        auto* head = new QHBoxLayout();
        auto* t = new QLabel("Master Output");
        t->setObjectName("CardTitle");
        head->addWidget(t);
        head->addStretch(1);
        m_volPctLbl = new QLabel("--");
        m_volPctLbl->setStyleSheet("color: #7dcfff; font-size: 20px; font-weight: 700;");
        head->addWidget(m_volPctLbl);
        cLay->addLayout(head);

        m_volSlider = new QSlider(Qt::Horizontal);
        m_volSlider->setRange(0, 100);
        connect(m_volSlider, &QSlider::valueChanged, this, [this](int val) {
            if (m_volUpdating) return;
            m_volPctLbl->setText(QStringLiteral("%1%").arg(val));
            m_blood.setVolume(val, m_volControl);
        });
        cLay->addWidget(m_volSlider);

        auto* row = new QHBoxLayout();
        m_muteBtn = new QPushButton("Mute");
        connect(m_muteBtn, &QPushButton::clicked, this, [this]() { m_blood.toggleMute(m_volControl); });
        row->addWidget(m_muteBtn);
        row->addStretch(1);
        cLay->addLayout(row);

        m_volDetailLbl = new QLabel();
        m_volDetailLbl->setObjectName("Muted");
        cLay->addWidget(m_volDetailLbl);
        lay->addWidget(card);
        lay->addStretch(1);
        return page;
    }

    void applySound(const blood::VolumeStatus& v) {
        m_volUpdating = true;
        m_volControl = v.control.isEmpty() ? "Master" : v.control;
        m_volSlider->setEnabled(v.available);
        m_muteBtn->setEnabled(v.available);
        if (!v.available) {
            m_volPctLbl->setText("--");
            m_muteBtn->setText("Unavailable");
            m_volDetailLbl->setText(v.detail);
        } else {
            m_volSlider->setValue(v.percent);
            m_volPctLbl->setText(v.muted ? "Muted" : QStringLiteral("%1%").arg(v.percent));
            m_muteBtn->setText(v.muted ? "Unmute" : "Mute");
            m_volDetailLbl->setText(QStringLiteral("Control: %1").arg(m_volControl));
        }
        m_volUpdating = false;
    }

    QWidget* buildAboutPage() {
        QVBoxLayout* lay = nullptr;
        QWidget* page = wrapPage("About Coustom OS", "System specifications powered by Blood coustom-info.", &lay);
        QVBoxLayout* cLay = nullptr;
        auto* card = makeCard(&cLay);
        auto* hero = new QHBoxLayout();
        auto* mark = new QLabel();
        mark->setPixmap(icons::brandMark(48).pixmap(48, 48));
        hero->addWidget(mark);
        auto* hv = new QVBoxLayout();
        auto* hn = new QLabel("Coustom OS 0.1.0");
        hn->setObjectName("Title");
        hv->addWidget(hn);
        auto* hs = new QLabel("Garuda × macOS Glass Shell  ·  C++20 / Qt6 + Blood 0.0.26");
        hs->setObjectName("Muted");
        hv->addWidget(hs);
        hero->addLayout(hv, 1);
        cLay->addLayout(hero);

        m_memBar = new QProgressBar();
        m_memBar->setTextVisible(false);
        cLay->addWidget(m_memBar);

        m_aboutSpecLbl = new QLabel("Loading system specs…");
        m_aboutSpecLbl->setStyleSheet("font-size: 13px; line-height: 1.7;");
        cLay->addWidget(m_aboutSpecLbl);
        lay->addWidget(card);
        lay->addStretch(1);
        return page;
    }

    void applyAbout(const blood::SysInfo& info) {
        if (info.memTotalMib > 0) {
            m_memBar->setValue(qBound(0, static_cast<int>(100.0 * info.memUsedMib / info.memTotalMib), 100));
        }
        m_aboutSpecLbl->setText(QStringLiteral(
            "OS:  %1\nKernel:  %2\nCPU:  %3 (%4 thread(s))\nMemory:  %5 / %6 MiB\nLoad (1m):  %7\nToolchain:  Blood 0.0.26")
            .arg(info.os.isEmpty() ? "Coustom OS (Debian Bookworm)" : info.os)
            .arg(info.kernel.isEmpty() ? "Linux" : info.kernel)
            .arg(info.cpu.isEmpty() ? "x86_64" : info.cpu)
            .arg(info.cpuThreads)
            .arg(info.memUsedMib)
            .arg(info.memTotalMib)
            .arg(info.load1m.isEmpty() ? "--" : info.load1m));
    }

    blood::BloodClient m_blood;
    blood::ConfigData m_cfg;
    QStackedWidget* m_stack = nullptr;
    QVector<QPushButton*> m_navBtns;
    WallpaperPreview* m_wpPreview = nullptr;
    QLabel* m_dispInfoLbl = nullptr;
    QComboBox* m_dispCombo = nullptr;
    QLabel* m_netStateLbl = nullptr;
    QLabel* m_netDetailLbl = nullptr;
    QPushButton* m_wifiBtn = nullptr;
    QListWidget* m_netList = nullptr;
    bool m_wifiEnabled = false;
    QLabel* m_volPctLbl = nullptr;
    QSlider* m_volSlider = nullptr;
    QPushButton* m_muteBtn = nullptr;
    QLabel* m_volDetailLbl = nullptr;
    QString m_volControl = "Master";
    bool m_volUpdating = false;
    QProgressBar* m_memBar = nullptr;
    QLabel* m_aboutSpecLbl = nullptr;
};

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("Settings");
    QString tab = "appearance";
    for (int i = 1; i + 1 < argc; ++i) {
        if (QString::fromLocal8Bit(argv[i]) == "--tab") tab = QString::fromLocal8Bit(argv[i + 1]);
    }
    SettingsWindow win(tab);
    win.show();
    return app.exec();
}
