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
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QWidget>
#include <functional>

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

// Live miniature Coustom OS desktop preview reflecting chosen wallpaper & accent color.
class MiniDesktopPreview : public QFrame {
public:
    MiniDesktopPreview() {
        setFixedSize(296, 174);
    }
    void setState(const QString& path, const QColor& accent) {
        m_accent = accent.isValid() ? accent : QColor(design::kAccent);
        m_pm = (!path.isEmpty() && QFileInfo::exists(path)) ? QPixmap(path) : QPixmap();
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
        QPainterPath clip;
        clip.addRoundedRect(r, 14, 14);
        p.setClipPath(clip);

        if (!m_pm.isNull()) {
            const QPixmap sc = m_pm.scaled(size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            p.drawPixmap((width() - sc.width()) / 2, (height() - sc.height()) / 2, sc);
        } else {
            // Polar twilight + smooth aurora wave + mountain ridge
            QLinearGradient sky(0, 0, 0, height());
            sky.setColorAt(0.0, QColor("#050811"));
            sky.setColorAt(0.55, QColor("#111a33"));
            sky.setColorAt(1.0, QColor("#090c17"));
            p.fillRect(rect(), sky);

            QPainterPath aurora;
            aurora.moveTo(0, height() * 0.56);
            aurora.cubicTo(width() * 0.30, height() * 0.22, width() * 0.65, height() * 0.52, width(), height() * 0.20);
            aurora.lineTo(width(), height() * 0.58);
            aurora.cubicTo(width() * 0.65, height() * 0.72, width() * 0.35, height() * 0.48, 0, height() * 0.74);
            aurora.closeSubpath();
            QLinearGradient ag(0, 0, width(), height());
            QColor a0 = m_accent; a0.setAlpha(115);
            QColor a1 = QColor("#73daca"); a1.setAlpha(95);
            QColor a2 = QColor("#c0a3f9"); a2.setAlpha(105);
            ag.setColorAt(0.0, a0);
            ag.setColorAt(0.55, a1);
            ag.setColorAt(1.0, a2);
            p.fillPath(aurora, ag);

            QPainterPath farRidge;
            farRidge.moveTo(0, height());
            farRidge.lineTo(0, height() * 0.74);
            farRidge.cubicTo(width() * 0.28, height() * 0.56, width() * 0.58, height() * 0.80, width(), height() * 0.66);
            farRidge.lineTo(width(), height());
            farRidge.closeSubpath();
            p.fillPath(farRidge, QColor("#141b33"));

            QPainterPath nearRidge;
            nearRidge.moveTo(0, height());
            nearRidge.lineTo(0, height() * 0.84);
            nearRidge.cubicTo(width() * 0.36, height() * 0.72, width() * 0.70, height() * 0.88, width(), height() * 0.78);
            nearRidge.lineTo(width(), height());
            nearRidge.closeSubpath();
            p.fillPath(nearRidge, QColor("#0a0d18"));

            // Miniature ambient clock
            p.setPen(QColor(232, 236, 248, 225));
            QFont tf = p.font(); tf.setPixelSize(22); tf.setWeight(QFont::Light); p.setFont(tf);
            p.drawText(16, 46, "19:14");
            tf.setPixelSize(8); tf.setWeight(QFont::Medium); p.setFont(tf);
            p.setPen(QColor(180, 189, 216, 185));
            p.drawText(17, 58, "Wednesday · Aurora");
        }

        // Miniature top bar
        p.fillRect(QRectF(0, 0, width(), 14), QColor(12, 16, 28, 210));
        p.setPen(Qt::NoPen);
        p.setBrush(m_accent);
        p.drawEllipse(QPointF(10, 7), 2.5, 2.5);
        p.setBrush(QColor(255, 255, 255, 130));
        p.drawRoundedRect(QRectF(width() * 0.5 - 22, 4, 44, 6), 3, 3);

        // Miniature floating dock reflecting active accent
        const QRectF dock(width() * 0.5 - 48, height() - 26, 96, 18);
        p.setBrush(QColor(18, 22, 38, 225));
        p.setPen(QPen(m_accent, 0.8));
        p.drawRoundedRect(dock, 6, 6);
        for (int i = 0; i < 4; ++i) {
            p.setPen(Qt::NoPen);
            p.setBrush(i == 0 ? m_accent : (i == 2 ? QColor("#c0a3f9") : QColor(220, 228, 248, 175)));
            p.drawRoundedRect(QRectF(dock.left() + 10 + i * 20, dock.top() + 4, 10, 10), 3, 3);
        }

        p.setClipping(false);
        QLinearGradient rim(0, 0, width(), height());
        rim.setColorAt(0.0, m_accent);
        rim.setColorAt(1.0, QColor("#c0a3f9"));
        p.setPen(QPen(rim, 1.4));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, 14, 14);
    }

private:
    QColor m_accent = QColor(design::kAccent);
    QPixmap m_pm;
};

QFrame* addHairline(QVBoxLayout* lay) {
    auto* div = new QFrame();
    div->setFixedHeight(1);
    div->setStyleSheet("background: rgba(255, 255, 255, 18); border: none;");
    lay->addWidget(div);
    return div;
}

class SettingsWindow : public QWidget {
public:
    explicit SettingsWindow(const QString& initialTab) {
        m_cfg = m_blood.loadConfig();
        design::applyGlassWindow(this, m_cfg.accent);
        setWindowTitle("Settings — Coustom OS");
        setWindowIcon(icons::settings(32));
        resize(940, 640);

        auto* root = new QHBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        // Sidebar (L1 navigation rail)
        auto* side = new QWidget();
        side->setObjectName("Sidebar");
        side->setFixedWidth(232);
        auto* sLay = new QVBoxLayout(side);
        sLay->setContentsMargins(14, 18, 14, 18);
        sLay->setSpacing(4);

        auto* brandRow = new QHBoxLayout();
        brandRow->setSpacing(10);
        auto* bIco = new QLabel();
        bIco->setPixmap(icons::settings(28).pixmap(28, 28));
        brandRow->addWidget(bIco);
        auto* bTxt = new QLabel("Settings");
        bTxt->setStyleSheet("font-size: 17px; font-weight: 700; color: #e8ecf8;");
        brandRow->addWidget(bTxt);
        brandRow->addStretch(1);
        sLay->addLayout(brandRow);
        sLay->addSpacing(14);

        auto* sec = new QLabel("SYSTEM");
        sec->setObjectName("Overline");
        sec->setContentsMargins(8, 0, 0, 6);
        sLay->addWidget(sec);

        m_stack = new QStackedWidget();
        struct TabDef { QString key; QString label; QIcon icon; QWidget* page; };
        const QVector<TabDef> tabs = {
            {"appearance", "Appearance",   icons::brandMark(22), buildAppearancePage()},
            {"hub",        "Infinity Hub", icons::code(22),      buildInfinityHubPage()},
            {"display",    "Display",      icons::monitor(22),   buildDisplayPage()},
            {"network",    "Network",      icons::browser(22),   buildNetworkPage()},
            {"sound",      "Sound",        icons::music(22),     buildSoundPage()},
            {"about",      "About",        icons::sysinfo(22),   buildAboutPage()},
        };

        int startIdx = 0;
        for (int i = 0; i < tabs.size(); ++i) {
            auto* b = new QPushButton("  " + tabs[i].label);
            b->setObjectName("NavItem");
            b->setIcon(tabs[i].icon);
            b->setIconSize(QSize(22, 22));
            b->setCheckable(true);
            b->setCursor(Qt::PointingHandCursor);
            m_stack->addWidget(tabs[i].page);
            m_navBtns.push_back(b);
            sLay->addWidget(b);
            if (tabs[i].key == initialTab.toLower()) startIdx = i;
            connect(b, &QPushButton::clicked, this, [this, i]() { selectTab(i); });
        }
        sLay->addStretch(1);

        auto* verLbl = new QLabel("Coustom OS 0.1.0");
        verLbl->setObjectName("Muted");
        verLbl->setContentsMargins(8, 0, 0, 0);
        sLay->addWidget(verLbl);
        root->addWidget(side);

        auto* scroll = new QScrollArea();
        scroll->setWidgetResizable(true);
        scroll->setWidget(m_stack);
        root->addWidget(scroll, 1);

        connect(&m_blood, &blood::BloodClient::statusUpdated, this, [this](const blood::StatusSnapshot& s) {
            applySound(s.volume);
            applyNetwork(s.network);
        });
        connect(&m_blood, &blood::BloodClient::volumeChanged, this, [this](const blood::VolumeStatus& v) { applySound(v); });
        connect(&m_blood, &blood::BloodClient::networkChanged, this, [this](const blood::NetworkStatus& n) { applyNetwork(n); });
        connect(&m_blood, &blood::BloodClient::sysInfoUpdated, this, [this](const blood::SysInfo& info) { applyAbout(info); });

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
        QWidget* page = wrapPage("Appearance", "Live desktop theme, aurora wallpaper, and accent color.", &lay);

        auto* wpCard = new design::GlassCard(16);
        auto* wpLay = new QVBoxLayout(wpCard);
        wpLay->setContentsMargins(20, 18, 20, 18);
        wpLay->setSpacing(14);
        auto* wpOver = new QLabel("WALLPAPER");
        wpOver->setObjectName("Overline");
        wpLay->addWidget(wpOver);

        auto* row = new QHBoxLayout();
        row->setSpacing(22);
        m_wpPreview = new MiniDesktopPreview();
        m_wpPreview->setState(m_cfg.wallpaper, QColor(m_cfg.accent));
        row->addWidget(m_wpPreview);

        auto* right = new QVBoxLayout();
        right->setSpacing(10);
        auto* pickBtn = new QPushButton("Choose Image…");
        pickBtn->setObjectName("Primary");
        pickBtn->setCursor(Qt::PointingHandCursor);
        connect(pickBtn, &QPushButton::clicked, this, [this]() {
            const QString p = QFileDialog::getOpenFileName(
                this, "Choose Wallpaper", QDir::homePath(), "Images (*.png *.jpg *.jpeg *.bmp *.webp)");
            if (!p.isEmpty()) {
                m_cfg.wallpaper = p;
                m_wpPreview->setState(p, QColor(m_cfg.accent));
                m_blood.setConfigValue("wallpaper", p);
            }
        });
        right->addWidget(pickBtn);

        auto* defBtn = new QPushButton("Use Aurora Default");
        defBtn->setCursor(Qt::PointingHandCursor);
        connect(defBtn, &QPushButton::clicked, this, [this]() {
            m_cfg.wallpaper.clear();
            m_wpPreview->setState("", QColor(m_cfg.accent));
            m_blood.setConfigValue("wallpaper", "");
        });
        right->addWidget(defBtn);

        auto* modeRow = new QHBoxLayout();
        auto* mLbl = new QLabel("Scaling");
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

        // Grouped macOS-style preference rows
        auto* accCard = new design::GlassCard(16);
        auto* accLay = new QVBoxLayout(accCard);
        accLay->setContentsMargins(20, 16, 20, 16);
        accLay->setSpacing(12);

        auto* accOver = new QLabel("ACCENT & TYPOGRAPHY");
        accOver->setObjectName("Overline");
        accLay->addWidget(accOver);

        auto* swRow = new QHBoxLayout();
        auto* swLbl = new QLabel("Accent Color");
        swRow->addWidget(swLbl);
        swRow->addStretch(1);
        const QList<QPair<QString, QString>> swatches = {
            {"Cyan", "#7dcfff"}, {"Violet", "#c0a3f9"}, {"Blue", "#7aa2f7"},
            {"Mint", "#73daca"}, {"Amber", "#e0af68"}, {"Rose", "#f7768e"},
        };
        for (const auto& [name, hex] : swatches) {
            auto* sw = new QPushButton();
            sw->setFixedSize(30, 30);
            sw->setToolTip(name);
            sw->setCursor(Qt::PointingHandCursor);
            m_swatches.push_back({sw, hex});
            connect(sw, &QPushButton::clicked, this, [this, hex]() {
                m_cfg.accent = hex;
                m_blood.setConfigValue("accent", hex);
                setStyleSheet(design::appStyleSheet(hex));
                m_wpPreview->setState(m_cfg.wallpaper, QColor(hex));
                if (m_wifiSwitch) m_wifiSwitch->setAccent(QColor(hex));
                refreshSwatches();
            });
            swRow->addWidget(sw);
        }
        refreshSwatches();
        accLay->addLayout(swRow);

        addHairline(accLay);

        auto* fontRow = new QHBoxLayout();
        auto* fLbl = new QLabel("Interface Font Size (pt)");
        fontRow->addWidget(fLbl);
        fontRow->addStretch(1);
        auto* fontSpin = new QSpinBox();
        fontSpin->setRange(8, 16);
        fontSpin->setValue(m_cfg.fontSize);
        fontSpin->setFixedWidth(78);
        connect(fontSpin, &QSpinBox::valueChanged, this, [this](int val) {
            m_blood.setConfigValue("font_size", QString::number(val));
        });
        fontRow->addWidget(fontSpin);
        accLay->addLayout(fontRow);
        lay->addWidget(accCard);
        lay->addStretch(1);
        return page;
    }

    void refreshSwatches() {
        for (const auto& [sw, hex] : m_swatches) {
            const bool active = (m_cfg.accent.compare(hex, Qt::CaseInsensitive) == 0);
            sw->setStyleSheet(QStringLiteral(
                "QPushButton { background: qradialgradient(cx:0.35,cy:0.30,radius:0.8,fx:0.35,fy:0.30,stop:0 rgba(255,255,255,100),stop:0.35 %1,stop:1 %1);"
                "  border: %2px solid %3; border-radius: 15px; padding: 0; }")
                .arg(hex).arg(active ? 2 : 1).arg(active ? "#ffffff" : "rgba(255,255,255,55)"));
        }
    }

    QWidget* buildDisplayPage() {
        QVBoxLayout* lay = nullptr;
        QWidget* page = wrapPage("Display", "Screen resolution and output powered by coustom-display.", &lay);
        auto* card = new design::GlassCard(16);
        auto* cLay = new QVBoxLayout(card);
        cLay->setContentsMargins(20, 18, 20, 18);
        cLay->setSpacing(12);
        m_dispInfoLbl = new QLabel("Detecting display…");
        m_dispInfoLbl->setObjectName("CardTitle");
        cLay->addWidget(m_dispInfoLbl);
        addHairline(cLay);
        auto* row = new QHBoxLayout();
        row->addWidget(new QLabel("Resolution"));
        m_dispCombo = new QComboBox();
        row->addWidget(m_dispCombo, 1);
        auto* applyBtn = new QPushButton("Apply");
        applyBtn->setObjectName("Primary");
        applyBtn->setCursor(Qt::PointingHandCursor);
        connect(applyBtn, &QPushButton::clicked, this, [this]() {
            const QString mode = m_dispCombo->currentText();
            const QString bin = findBloodBin("coustom-display");
            if (!bin.isEmpty() && !mode.isEmpty()) QProcess::startDetached(bin, {"set", mode});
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
        if (raw.isEmpty()) { m_dispInfoLbl->setText("coustom-display unavailable"); return; }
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
        QWidget* page = wrapPage("Network", "Ethernet and Wi-Fi managed via Blood coustom-status.", &lay);
        auto* card = new design::GlassCard(16);
        auto* cLay = new QVBoxLayout(card);
        cLay->setContentsMargins(20, 18, 20, 18);
        cLay->setSpacing(12);
        auto* head = new QHBoxLayout();
        auto* v = new QVBoxLayout();
        m_netStateLbl = new QLabel("Checking…");
        m_netStateLbl->setObjectName("CardTitle");
        v->addWidget(m_netStateLbl);
        m_netDetailLbl = new QLabel();
        m_netDetailLbl->setObjectName("Muted");
        v->addWidget(m_netDetailLbl);
        head->addLayout(v, 1);

        auto* swLbl = new QLabel("Wi-Fi");
        swLbl->setObjectName("Muted");
        head->addWidget(swLbl);
        m_wifiSwitch = new design::ToggleSwitch();
        m_wifiSwitch->setAccent(QColor(m_cfg.accent));
        connect(m_wifiSwitch, &QAbstractButton::clicked, this, [this](bool on) {
            m_blood.setWifiEnabled(on);
        });
        head->addWidget(m_wifiSwitch);
        cLay->addLayout(head);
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
        if (raw.isEmpty()) { m_netList->addItem("No network list available (NetworkManager inactive or offline)."); return; }
        for (const auto& item : QJsonDocument::fromJson(raw).array()) {
            const QJsonObject o = item.toObject();
            const QString name = o["name"].toString();
            if (!name.isEmpty()) {
                m_netList->addItem(QStringLiteral("%1  (%2)%3").arg(name, o["type"].toString(), o["active"].toBool() ? "  — Connected" : ""));
            }
        }
        if (m_netList->count() == 0) m_netList->addItem("No connections found.");
    }

    void applyNetwork(const blood::NetworkStatus& n) {
        if (!n.available) {
            m_netStateLbl->setText("Unavailable");
            m_netDetailLbl->setText(n.detail);
            m_wifiSwitch->setEnabled(false);
            return;
        }
        m_netStateLbl->setText(n.connected ? (n.connType == "ethernet" ? "Connected · Ethernet" : "Connected") : "Disconnected");
        m_netDetailLbl->setText(n.detail);
        m_wifiSwitch->setEnabled(n.wifiAvailable);
        m_wifiSwitch->setChecked(n.wifiEnabled);
    }

    QWidget* buildSoundPage() {
        QVBoxLayout* lay = nullptr;
        QWidget* page = wrapPage("Sound", "Output level and mute control via Blood coustom-status.", &lay);
        auto* card = new design::GlassCard(16);
        auto* cLay = new QVBoxLayout(card);
        cLay->setContentsMargins(20, 18, 20, 18);
        cLay->setSpacing(14);
        auto* head = new QHBoxLayout();
        auto* t = new QLabel("Master Output");
        t->setObjectName("CardTitle");
        head->addWidget(t);
        head->addStretch(1);
        m_volPctLbl = new QLabel("--");
        m_volPctLbl->setStyleSheet("color: #7dcfff; font-size: 22px; font-weight: 700;");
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
        addHairline(cLay);

        auto* row = new QHBoxLayout();
        row->addWidget(new QLabel("Mute Output"));
        row->addStretch(1);
        m_muteSwitch = new design::ToggleSwitch();
        m_muteSwitch->setAccent(QColor(design::kDanger));
        connect(m_muteSwitch, &QAbstractButton::clicked, this, [this]() { m_blood.toggleMute(m_volControl); });
        row->addWidget(m_muteSwitch);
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
        m_muteSwitch->setEnabled(v.available);
        if (!v.available) {
            m_volPctLbl->setText("--");
            m_muteSwitch->setChecked(false);
            m_volDetailLbl->setText(v.detail);
        } else {
            m_volSlider->setValue(v.percent);
            m_volPctLbl->setText(v.muted ? "Muted" : QStringLiteral("%1%").arg(v.percent));
            m_muteSwitch->setChecked(v.muted);
            m_volDetailLbl->setText(QStringLiteral("Control: %1").arg(m_volControl));
        }
        m_volUpdating = false;
    }

    QWidget* buildAboutPage() {
        QVBoxLayout* lay = nullptr;
        QWidget* page = wrapPage("About Coustom OS", "System specs and Blood toolchain status.", &lay);
        auto* card = new design::GlassCard(16);
        auto* cLay = new QHBoxLayout(card);
        cLay->setContentsMargins(24, 22, 24, 22);
        cLay->setSpacing(24);
        m_aboutGauge = new design::DonutGauge(112, 10);
        cLay->addWidget(m_aboutGauge);
        m_aboutSpecLbl = new QLabel("Loading system specs…");
        m_aboutSpecLbl->setStyleSheet("font-size: 13px; line-height: 1.75;");
        cLay->addWidget(m_aboutSpecLbl, 1);
        lay->addWidget(card);
        lay->addStretch(1);
        return page;
    }

    QWidget* buildInfinityHubPage() {
        QVBoxLayout* lay = nullptr;
        QWidget* page = wrapPage(
            "Infinity Hub",
            "Live top-bar modules, AMOLED glass, lock clock style, and wallpaper-derived accents (100% local).",
            &lay);

        auto* card = new design::GlassCard(16);
        auto* cLay = new QVBoxLayout(card);
        cLay->setContentsMargins(20, 18, 20, 18);
        cLay->setSpacing(12);

        m_hubCfg = hub::load();
        auto addToggle = [this, cLay](const QString& label, const QString& desc, bool initial,
                                      std::function<void(bool)> onChange) {
            auto* row = new QHBoxLayout();
            auto* txt = new QVBoxLayout();
            txt->setSpacing(2);
            auto* l = new QLabel(label);
            l->setStyleSheet("font-weight: 600; color: #e8ecf8;");
            auto* d = new QLabel(desc);
            d->setObjectName("Muted");
            txt->addWidget(l);
            txt->addWidget(d);
            row->addLayout(txt, 1);

            auto* sw = new design::ToggleSwitch();
            sw->setChecked(initial);
            connect(sw, &QAbstractButton::toggled, this, [this, onChange](bool on) {
                onChange(on);
                hub::save(m_hubCfg);
            });
            row->addWidget(sw);
            cLay->addLayout(row);
        };

        addToggle("CPU / RAM Micro-Island", "Show live /proc usage pill in the top bar.", m_hubCfg.showStats,
                  [this](bool on) { m_hubCfg.showStats = on; });
        addToggle("Clipboard History Pill", "In-memory clipboard popup (auto-wiped on lock).", m_hubCfg.showClipboard,
                  [this](bool on) { m_hubCfg.showClipboard = on; });
        addToggle("Privacy Chips (MIC / CAM)", "Show live local indicator dots when mic or camera is active.", m_hubCfg.showPrivacyChips,
                  [this](bool on) { m_hubCfg.showPrivacyChips = on; });
        addToggle("Show Clock Seconds", "Display HH:mm:ss in Dynamic Pill and lock screen.", m_hubCfg.clockSeconds,
                  [this](bool on) { m_hubCfg.clockSeconds = on; });
        addToggle("Pitch-Black AMOLED Glass", "Use true OLED black base tiers across native apps.", m_hubCfg.amoledMode,
                  [this](bool on) {
                      m_hubCfg.amoledMode = on;
                      design::applyGlassWindow(this, m_cfg.accent);
                  });

        auto* lockRow = new QHBoxLayout();
        auto* lockLbl = new QLabel("Lock Screen Clock Style");
        lockLbl->setStyleSheet("font-weight: 600; color: #e8ecf8;");
        lockRow->addWidget(lockLbl, 1);
        auto* styleBox = new QComboBox();
        styleBox->addItem("Minimal (HH:mm)", "minimal");
        styleBox->addItem("Stacked (HH / mm)", "stacked");
        styleBox->addItem("Side Editorial", "side");
        const int curIdx = styleBox->findData(m_hubCfg.lockClockStyle);
        styleBox->setCurrentIndex(curIdx >= 0 ? curIdx : 0);
        connect(styleBox, &QComboBox::currentIndexChanged, this, [this, styleBox]() {
            m_hubCfg.lockClockStyle = styleBox->currentData().toString();
            hub::save(m_hubCfg);
        });
        lockRow->addWidget(styleBox);
        cLay->addLayout(lockRow);
        lay->addWidget(card);

        auto* matCard = new design::GlassCard(16);
        auto* mLay = new QHBoxLayout(matCard);
        mLay->setContentsMargins(20, 16, 20, 16);
        mLay->setSpacing(12);
        auto* mText = new QVBoxLayout();
        auto* mt = new QLabel("Material-You Auto Accent");
        mt->setStyleSheet("font-weight: 600; color: #e8ecf8;");
        m_matInfoLbl = new QLabel("Extract a WCAG-verified dominant hue from your current wallpaper.");
        m_matInfoLbl->setObjectName("Muted");
        mText->addWidget(mt);
        mText->addWidget(m_matInfoLbl);
        mLay->addLayout(mText, 1);

        auto* matBtn = new QPushButton("Extract from Wallpaper");
        matBtn->setObjectName("Primary");
        connect(matBtn, &QPushButton::clicked, this, [this]() {
            const QString wp = m_blood.loadConfig().wallpaper;
            const QColor extracted = hub::extractDominantAccent(wp.isEmpty() ? m_cfg.wallpaper : wp);
            if (!extracted.isValid()) {
                m_matInfoLbl->setText("No wallpaper file set — pick one in Appearance first.");
                return;
            }
            const QString hex = extracted.name();
            m_cfg.accent = hex;
            m_blood.setConfigValue("taskbar_accent", hex);
            design::applyGlassWindow(this, hex);
            m_matInfoLbl->setText(QStringLiteral("Applied accent %1 (WCAG AA verified).").arg(hex));
        });
        mLay->addWidget(matBtn);
        lay->addWidget(matCard);
        lay->addStretch(1);
        return page;
    }

    void applyAbout(const blood::SysInfo& info) {
        if (info.memTotalMib > 0) {
            const double pct = 100.0 * info.memUsedMib / info.memTotalMib;
            m_aboutGauge->setColors(design::loadColor(pct, QColor(design::kAccent)), QColor(design::kAccentAlt));
            m_aboutGauge->setValue(pct, QStringLiteral("%1%").arg(qRound(pct)), "MEMORY");
        }
        m_aboutSpecLbl->setText(QStringLiteral(
            "OS:  %1\nKernel:  %2\nCPU:  %3 (%4 thread(s))\nMemory:  %5 / %6 MiB\nLoad (1m):  %7\nToolchain:  Blood 0.0.26")
            .arg(info.os.isEmpty() ? "Coustom OS (Debian Trixie)" : info.os)
            .arg(info.kernel.isEmpty() ? "Linux" : info.kernel)
            .arg(info.cpu.isEmpty() ? "x86_64" : info.cpu)
            .arg(info.cpuThreads)
            .arg(info.memUsedMib)
            .arg(info.memTotalMib)
            .arg(info.load1m.isEmpty() ? "--" : info.load1m));
    }

    blood::BloodClient m_blood;
    blood::ConfigData m_cfg;
    hub::HubConfig m_hubCfg;
    QLabel* m_matInfoLbl = nullptr;
    QStackedWidget* m_stack = nullptr;
    QVector<QPushButton*> m_navBtns;
    QVector<QPair<QPushButton*, QString>> m_swatches;
    MiniDesktopPreview* m_wpPreview = nullptr;
    QLabel* m_dispInfoLbl = nullptr;
    QComboBox* m_dispCombo = nullptr;
    QLabel* m_netStateLbl = nullptr;
    QLabel* m_netDetailLbl = nullptr;
    design::ToggleSwitch* m_wifiSwitch = nullptr;
    QListWidget* m_netList = nullptr;
    QLabel* m_volPctLbl = nullptr;
    QSlider* m_volSlider = nullptr;
    design::ToggleSwitch* m_muteSwitch = nullptr;
    QLabel* m_volDetailLbl = nullptr;
    QString m_volControl = "Master";
    bool m_volUpdating = false;
    design::DonutGauge* m_aboutGauge = nullptr;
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
