#include "../blood.hpp"
#include "../design.hpp"
#include "../icons.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QWidget>

#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>

using namespace coustom;

namespace {

constexpr qint64 kMinDiskBytes = 8LL * 1024LL * 1024LL * 1024LL;
constexpr const char* kConfirmToken = "YES_ERASE_DISK";

struct DiskInfo {
    QString path;
    QString model;
    QString tran;
    qint64 sizeBytes = 0;
    QString sizeLabel;
    QString blockedReason;
};

QString findBackend() {
    const QString sys = QStringLiteral("/usr/local/sbin/coustom-install");
    if (QFileInfo::exists(sys)) return sys;
    const QString repo = QCoreApplication::applicationDirPath() + "/../../tools/installer/coustom-install.sh";
    if (QFileInfo::exists(repo)) return QFileInfo(repo).canonicalFilePath();
    return {};
}

QString detectBootMode() {
    return QDir("/sys/firmware/efi/efivars").exists() ? QStringLiteral("uefi") : QStringLiteral("bios");
}

QString detectDefaultTimezone() {
    QFile f("/etc/timezone");
    if (f.open(QIODevice::ReadOnly)) {
        const QString tz = QString::fromUtf8(f.readAll()).trimmed();
        if (!tz.isEmpty() && QFileInfo::exists("/usr/share/zoneinfo/" + tz)) return tz;
    }
    return QStringLiteral("UTC");
}

QStringList listTimezones() {
    QSet<QString> zones;
    zones.insert(QStringLiteral("UTC"));
    QDir base("/usr/share/zoneinfo");
    if (base.exists()) {
        static const QStringList skipTop = {"posix", "right", "SystemV"};
        QDirIterator it(base.absolutePath(), QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString rel = base.relativeFilePath(it.next());
            const QString top = rel.section('/', 0, 0);
            if (skipTop.contains(top) || rel.endsWith(".tab") || rel.endsWith(".list") ||
                top == "leap-seconds.list" || top == "tzdata.zi" || rel == "localtime") {
                continue;
            }
            if (rel.contains('/')) zones.insert(rel);
        }
    }
    QStringList out = zones.values();
    out.sort(Qt::CaseInsensitive);
    return out;
}

void collectMounts(const QJsonObject& node, QStringList& out) {
    const QJsonArray mps = node["mountpoints"].toArray();
    for (const QJsonValue& v : mps) {
        const QString s = v.toString();
        if (!s.isEmpty()) out.push_back(s);
    }
    const QJsonArray children = node["children"].toArray();
    for (const QJsonValue& c : children) {
        if (c.isObject()) collectMounts(c.toObject(), out);
    }
}

QVector<DiskInfo> listInstallableDisks() {
    QVector<DiskInfo> out;
    const QString lsblk = QStandardPaths::findExecutable("lsblk");
    if (lsblk.isEmpty()) return out;
    QProcess proc;
    proc.start(lsblk, {"-J", "-b", "-o", "NAME,PATH,TYPE,SIZE,MODEL,TRAN,RO,MOUNTPOINTS"});
    if (!proc.waitForFinished(5000) || proc.exitCode() != 0) return out;
    const QJsonObject rootObj = QJsonDocument::fromJson(proc.readAllStandardOutput()).object();
    const QJsonArray devs = rootObj["blockdevices"].toArray();
    for (const QJsonValue& v : devs) {
        const QJsonObject node = v.toObject();
        if (node["type"].toString() != "disk") continue;
        DiskInfo d;
        d.path = node["path"].toString();
        if (d.path.isEmpty()) d.path = "/dev/" + node["name"].toString();
        d.model = node["model"].toString().trimmed();
        if (d.model.isEmpty()) d.model = QStringLiteral("Generic Disk");
        d.tran = node["tran"].toString().trimmed();
        d.sizeBytes = static_cast<qint64>(node["size"].toDouble(0));
        d.sizeLabel = QStringLiteral("%1 GiB").arg(d.sizeBytes / (1024.0 * 1024.0 * 1024.0), 0, 'f', 1);

        QStringList mounts;
        collectMounts(node, mounts);
        bool liveOrRoot = false;
        for (const QString& m : mounts) {
            if (m == "/" || m.startsWith("/run/live")) liveOrRoot = true;
        }
        if (node["ro"].toBool(false)) d.blockedReason = QStringLiteral("Read-only");
        else if (liveOrRoot) d.blockedReason = QStringLiteral("Live/root disk");
        else if (!mounts.isEmpty()) d.blockedReason = QStringLiteral("Mounted (%1)").arg(mounts.mid(0, 2).join(", "));
        else if (d.sizeBytes < kMinDiskBytes) d.blockedReason = QStringLiteral("Too small (< 8 GiB)");

        out.push_back(std::move(d));
    }
    return out;
}

QString passwordStrengthHint(const QString& pw) {
    if (pw.isEmpty()) return {};
    if (pw.size() < 6) return QStringLiteral("Too short (min 6 characters)");
    int classes = 0;
    if (pw.contains(QRegularExpression("[a-z]"))) ++classes;
    if (pw.contains(QRegularExpression("[A-Z]"))) ++classes;
    if (pw.contains(QRegularExpression("[0-9]"))) ++classes;
    if (pw.contains(QRegularExpression("[^a-zA-Z0-9]"))) ++classes;
    if (pw.size() >= 12 && classes >= 3) return QStringLiteral("Strong passphrase");
    if (pw.size() >= 8 && classes >= 2) return QStringLiteral("Good passphrase");
    return QStringLiteral("Weak — add length, digits, or symbols");
}

QString validateAccount(const QString& user, const QString& host,
                        const QString& pw1, const QString& pw2) {
    static const QRegularExpression userRe("^[a-z_][a-z0-9_-]{0,31}$");
    static const QRegularExpression hostRe("^[A-Za-z0-9]([A-Za-z0-9-]{0,61}[A-Za-z0-9])?$");
    static const QSet<QString> reserved = {
        "root", "daemon", "bin", "sys", "sync", "games", "man", "lp", "mail",
        "news", "uucp", "proxy", "www-data", "backup", "list", "irc", "gnats", "nobody",
    };
    if (!userRe.match(user).hasMatch()) return QStringLiteral("Username must start with lowercase letter or '_' (max 32 chars).");
    if (reserved.contains(user)) return QStringLiteral("Username '%1' is reserved.").arg(user);
    if (!hostRe.match(host).hasMatch()) return QStringLiteral("Hostname may only contain letters, digits, and internal hyphens.");
    if (pw1.size() < 6) return QStringLiteral("Password must be at least 6 characters.");
    if (pw1 != pw2) return QStringLiteral("Passwords do not match.");
    return {};
}

QString writePrivateTempFile(const QString& prefix, const QString& content) {
    QByteArray tmpl = QStringLiteral("/tmp/%1XXXXXX").arg(prefix).toLocal8Bit();
    const int fd = ::mkstemp(tmpl.data());
    if (fd < 0) return {};
    ::fchmod(fd, 0600);
    const QByteArray bytes = content.toUtf8();
    ssize_t off = 0;
    while (off < bytes.size()) {
        const ssize_t n = ::write(fd, bytes.constData() + off, static_cast<size_t>(bytes.size() - off));
        if (n <= 0) break;
        off += n;
    }
    ::close(fd);
    return QString::fromLocal8Bit(tmpl);
}

QLineEdit* makeSecretEdit(const QString& placeholder) {
    auto* edit = new QLineEdit();
    edit->setEchoMode(QLineEdit::Password);
    edit->setPlaceholderText(placeholder);
    auto* act = edit->addAction(icons::lock(QColor(design::kFgMuted), 13), QLineEdit::TrailingPosition);
    act->setToolTip("Show / hide");
    QObject::connect(act, &QAction::triggered, edit, [edit]() {
        edit->setEchoMode(edit->echoMode() == QLineEdit::Password ? QLineEdit::Normal : QLineEdit::Password);
    });
    return edit;
}

class InstallerWindow : public QWidget {
public:
    explicit InstallerWindow(bool dryRun) : m_dryRun(dryRun) {
        blood::BloodClient client;
        const auto cfg = client.loadConfig();
        design::applyGlassWindow(this, cfg.accent);
        setWindowTitle(dryRun ? "Install Coustom OS (DRY RUN)" : "Install Coustom OS");
        setWindowIcon(icons::installer(32));
        resize(760, 580);

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(24, 20, 24, 18);
        root->setSpacing(14);

        // Header + step pills
        auto* head = new QHBoxLayout();
        head->setSpacing(10);
        auto* logo = new QLabel();
        logo->setPixmap(icons::installer(30).pixmap(30, 30));
        head->addWidget(logo);
        auto* title = new QLabel("Install Coustom OS");
        title->setObjectName("Title");
        head->addWidget(title);
        if (m_dryRun) {
            auto* dryPill = new QLabel("DRY RUN");
            dryPill->setStyleSheet("color: #e0af68; background: rgba(224,175,104,28); border: 1px solid rgba(224,175,104,110); border-radius: 7px; padding: 2px 8px; font-size: 11px; font-weight: 700;");
            head->addWidget(dryPill);
        }
        head->addStretch(1);
        root->addLayout(head);

        auto* stepRow = new QHBoxLayout();
        stepRow->setSpacing(6);
        const QStringList stepNames = {"1  Welcome", "2  Disk", "3  Account", "4  Confirm", "5  Install"};
        for (const QString& sn : stepNames) {
            auto* lbl = new QLabel(sn);
            lbl->setAlignment(Qt::AlignCenter);
            lbl->setFixedHeight(26);
            stepRow->addWidget(lbl, 1);
            m_stepLabels.push_back(lbl);
        }
        root->addLayout(stepRow);

        // Pages
        m_stack = new QStackedWidget();
        m_stack->addWidget(buildWelcomePage());
        m_stack->addWidget(buildDiskPage());
        m_stack->addWidget(buildAccountPage());
        m_stack->addWidget(buildConfirmPage());
        m_stack->addWidget(buildInstallPage());
        root->addWidget(m_stack, 1);

        // Footer nav
        auto* foot = new QHBoxLayout();
        m_cancelBtn = new QPushButton("Cancel");
        connect(m_cancelBtn, &QPushButton::clicked, this, [this]() { close(); });
        foot->addWidget(m_cancelBtn);
        foot->addStretch(1);

        m_backBtn = new QPushButton("← Back");
        connect(m_backBtn, &QPushButton::clicked, this, [this]() { goStep(m_step - 1); });
        foot->addWidget(m_backBtn);

        m_nextBtn = new QPushButton("Next →");
        m_nextBtn->setObjectName("Primary");
        connect(m_nextBtn, &QPushButton::clicked, this, [this]() { onNext(); });
        foot->addWidget(m_nextBtn);
        root->addLayout(foot);

        refreshDisks();
        goStep(0);
    }

    ~InstallerWindow() override {
        cleanupTempPasswords();
    }

private:
    QWidget* buildWelcomePage() {
        auto* card = new design::GlassCard(16);
        auto* lay = new QVBoxLayout(card);
        lay->setContentsMargins(28, 28, 28, 28);
        lay->setSpacing(14);

        auto* h = new QLabel("Welcome to Coustom OS");
        h->setStyleSheet("font-size: 22px; font-weight: 700; color: #e8ecf8;");
        lay->addWidget(h);

        auto* desc = new QLabel(
            "This wizard installs Coustom OS (Debian Trixie base, native C++20/Qt6 shell, "
            "10 Blood helpers) onto a local disk using /usr/local/sbin/coustom-install.");
        desc->setWordWrap(true);
        desc->setStyleSheet("font-size: 13.5px; color: #b4bdd8; line-height: 1.5;");
        lay->addWidget(desc);

        auto* meta = new QLabel(QStringLiteral(
            "• Detected firmware mode:  %1\n"
            "• Minimum target disk:     8.0 GiB\n"
            "• Partition layout:        GPT (bios_grub + 512 MiB ESP + ext4 root)\n"
            "• Encryption option:       Optional LUKS full-disk encryption\n"
            "• Privacy:                 100% offline — zero telemetry or accounts")
            .arg(detectBootMode().toUpper()));
        meta->setStyleSheet("color: #e8ecf8; font-size: 13px; background: rgba(10,13,22,120); border: 1px solid rgba(255,255,255,18); border-radius: 12px; padding: 14px;");
        lay->addWidget(meta);

        if (m_dryRun) {
            auto* warn = new QLabel("DRY RUN active: no disks will be erased or modified.");
            warn->setStyleSheet("color: #e0af68; font-weight: 600;");
            lay->addWidget(warn);
        }
        lay->addStretch(1);
        return card;
    }

    QWidget* buildDiskPage() {
        auto* card = new design::GlassCard(16);
        auto* lay = new QVBoxLayout(card);
        lay->setContentsMargins(20, 18, 20, 18);
        lay->setSpacing(10);

        auto* top = new QHBoxLayout();
        auto* lbl = new QLabel("Select Target Disk");
        lbl->setObjectName("CardTitle");
        top->addWidget(lbl);
        top->addStretch(1);
        auto* refBtn = new QPushButton("Refresh");
        connect(refBtn, &QPushButton::clicked, this, [this]() { refreshDisks(); });
        top->addWidget(refBtn);
        lay->addLayout(top);

        m_diskTable = new QTableWidget(0, 5);
        m_diskTable->setHorizontalHeaderLabels({"DEVICE", "MODEL", "BUS", "SIZE", "STATUS"});
        m_diskTable->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_diskTable->setSelectionMode(QAbstractItemView::SingleSelection);
        m_diskTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_diskTable->verticalHeader()->hide();
        m_diskTable->setShowGrid(false);
        m_diskTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        connect(m_diskTable, &QTableWidget::itemSelectionChanged, this, [this]() { updateNextEnabled(); });
        lay->addWidget(m_diskTable, 1);

        auto* note = new QLabel("Mounted, read-only, live/root, and < 8 GiB devices are blocked for safety.");
        note->setObjectName("Muted");
        lay->addWidget(note);
        return card;
    }

    QWidget* buildAccountPage() {
        auto* card = new design::GlassCard(16);
        auto* lay = new QVBoxLayout(card);
        lay->setContentsMargins(24, 20, 24, 20);
        lay->setSpacing(10);

        auto* form = new QFormLayout();
        form->setSpacing(10);

        m_fullnameEdit = new QLineEdit();
        m_fullnameEdit->setPlaceholderText("Optional display name");
        form->addRow("Full name:", m_fullnameEdit);

        m_userEdit = new QLineEdit();
        m_userEdit->setPlaceholderText("lowercase username");
        connect(m_userEdit, &QLineEdit::textChanged, this, [this]() { updateAccountValidation(); });
        form->addRow("Username:", m_userEdit);

        m_hostEdit = new QLineEdit("coustom-os");
        connect(m_hostEdit, &QLineEdit::textChanged, this, [this]() { updateAccountValidation(); });
        form->addRow("Hostname:", m_hostEdit);

        m_tzCombo = new QComboBox();
        m_tzCombo->addItems(listTimezones());
        const int tzIdx = m_tzCombo->findText(detectDefaultTimezone());
        if (tzIdx >= 0) m_tzCombo->setCurrentIndex(tzIdx);
        form->addRow("Timezone:", m_tzCombo);

        m_pw1Edit = makeSecretEdit("Minimum 6 characters");
        m_pw2Edit = makeSecretEdit("Confirm password");
        connect(m_pw1Edit, &QLineEdit::textChanged, this, [this]() { updateAccountValidation(); });
        connect(m_pw2Edit, &QLineEdit::textChanged, this, [this]() { updateAccountValidation(); });
        form->addRow("Password:", m_pw1Edit);
        form->addRow("Confirm:", m_pw2Edit);

        m_pwHintLbl = new QLabel();
        m_pwHintLbl->setObjectName("Muted");
        form->addRow("", m_pwHintLbl);

        m_autologinCheck = new QCheckBox("Enable automatic login on tty1");
        form->addRow("", m_autologinCheck);

        m_encryptCheck = new QCheckBox("Enable LUKS full-disk encryption");
        connect(m_encryptCheck, &QCheckBox::toggled, this, [this](bool on) {
            m_luksPw1->setVisible(on);
            m_luksPw2->setVisible(on);
            m_luksLbl1->setVisible(on);
            m_luksLbl2->setVisible(on);
            updateAccountValidation();
        });
        form->addRow("", m_encryptCheck);

        m_luksLbl1 = new QLabel("LUKS passphrase:");
        m_luksLbl2 = new QLabel("Confirm LUKS:");
        m_luksPw1 = makeSecretEdit("Encryption passphrase (min 8 chars)");
        m_luksPw2 = makeSecretEdit("Confirm passphrase");
        connect(m_luksPw1, &QLineEdit::textChanged, this, [this]() { updateAccountValidation(); });
        connect(m_luksPw2, &QLineEdit::textChanged, this, [this]() { updateAccountValidation(); });
        m_luksLbl1->hide(); m_luksPw1->hide();
        m_luksLbl2->hide(); m_luksPw2->hide();
        form->addRow(m_luksLbl1, m_luksPw1);
        form->addRow(m_luksLbl2, m_luksPw2);

        lay->addLayout(form);
        m_acctErrLbl = new QLabel();
        m_acctErrLbl->setStyleSheet("color: #f7768e; font-size: 12px; font-weight: 600;");
        lay->addWidget(m_acctErrLbl);
        lay->addStretch(1);
        return card;
    }

    QWidget* buildConfirmPage() {
        auto* card = new design::GlassCard(16);
        auto* lay = new QVBoxLayout(card);
        lay->setContentsMargins(24, 22, 24, 22);
        lay->setSpacing(12);

        auto* title = new QLabel("Confirm Installation");
        title->setStyleSheet("font-size: 19px; font-weight: 700; color: #f7768e;");
        lay->addWidget(title);

        m_summaryLbl = new QLabel();
        m_summaryLbl->setWordWrap(true);
        m_summaryLbl->setStyleSheet("color: #e8ecf8; font-size: 13px; background: rgba(10,13,22,120); border: 1px solid rgba(255,255,255,18); border-radius: 12px; padding: 12px;");
        lay->addWidget(m_summaryLbl);

        auto* form = new QFormLayout();
        form->setSpacing(10);
        m_confirmEdit = new QLineEdit();
        m_confirmEdit->setPlaceholderText(QStringLiteral("Type %1 to confirm").arg(kConfirmToken));
        connect(m_confirmEdit, &QLineEdit::textChanged, this, [this]() { updateNextEnabled(); });
        form->addRow("Erase confirmation:", m_confirmEdit);

        m_sudoLbl = new QLabel("Current sudo password:");
        m_sudoEdit = makeSecretEdit("Required to elevate coustom-install");
        connect(m_sudoEdit, &QLineEdit::textChanged, this, [this]() { updateNextEnabled(); });
        const bool needSudo = (::geteuid() != 0 && !m_dryRun);
        m_sudoLbl->setVisible(needSudo);
        m_sudoEdit->setVisible(needSudo);
        form->addRow(m_sudoLbl, m_sudoEdit);
        lay->addLayout(form);
        lay->addStretch(1);
        return card;
    }

    QWidget* buildInstallPage() {
        auto* card = new design::GlassCard(16);
        auto* lay = new QVBoxLayout(card);
        lay->setContentsMargins(22, 20, 22, 20);
        lay->setSpacing(10);

        m_installStatusLbl = new QLabel("Preparing…");
        m_installStatusLbl->setStyleSheet("font-size: 14px; font-weight: 600; color: #e8ecf8;");
        lay->addWidget(m_installStatusLbl);

        m_progress = new QProgressBar();
        m_progress->setRange(0, 100);
        m_progress->setFixedHeight(12);
        lay->addWidget(m_progress);

        m_logView = new QPlainTextEdit();
        m_logView->setReadOnly(true);
        m_logView->setStyleSheet("font-family: monospace; font-size: 11px;");
        lay->addWidget(m_logView, 1);
        return card;
    }

    void refreshDisks() {
        m_disks = listInstallableDisks();
        m_diskTable->setRowCount(static_cast<int>(m_disks.size()));
        for (int i = 0; i < m_disks.size(); ++i) {
            const DiskInfo& d = m_disks[i];
            auto* devIt = new QTableWidgetItem(d.path);
            auto* modIt = new QTableWidgetItem(d.model);
            auto* busIt = new QTableWidgetItem(d.tran.isEmpty() ? "—" : d.tran);
            auto* szIt = new QTableWidgetItem(d.sizeLabel);
            auto* stIt = new QTableWidgetItem(d.blockedReason.isEmpty() ? "Ready" : d.blockedReason);
            stIt->setForeground(QColor(d.blockedReason.isEmpty() ? design::kOk : design::kDanger));
            if (!d.blockedReason.isEmpty()) {
                for (QTableWidgetItem* it : {devIt, modIt, busIt, szIt, stIt}) {
                    it->setFlags(Qt::ItemIsEnabled);
                }
            }
            m_diskTable->setItem(i, 0, devIt);
            m_diskTable->setItem(i, 1, modIt);
            m_diskTable->setItem(i, 2, busIt);
            m_diskTable->setItem(i, 3, szIt);
            m_diskTable->setItem(i, 4, stIt);
            m_diskTable->setRowHeight(i, 34);
        }
        updateNextEnabled();
    }

    int selectedDiskRow() const {
        const int r = m_diskTable->currentRow();
        if (r < 0 || r >= m_disks.size()) return -1;
        return m_disks[r].blockedReason.isEmpty() ? r : -1;
    }

    void updateAccountValidation() {
        const QString hint = passwordStrengthHint(m_pw1Edit->text());
        m_pwHintLbl->setText(hint);
        QString err = validateAccount(m_userEdit->text().trimmed(), m_hostEdit->text().trimmed(),
                                      m_pw1Edit->text(), m_pw2Edit->text());
        if (err.isEmpty() && m_encryptCheck->isChecked()) {
            if (m_luksPw1->text().size() < 8) err = QStringLiteral("LUKS passphrase must be at least 8 characters.");
            else if (m_luksPw1->text() != m_luksPw2->text()) err = QStringLiteral("LUKS passphrases do not match.");
        }
        m_acctErrLbl->setText(err);
        updateNextEnabled();
    }

    void goStep(int idx) {
        m_step = qBound(0, idx, 4);
        m_stack->setCurrentIndex(m_step);
        for (int i = 0; i < m_stepLabels.size(); ++i) {
            const bool cur = (i == m_step);
            const bool done = (i < m_step);
            m_stepLabels[i]->setStyleSheet(cur
                ? "background: rgba(125,207,255,48); color: #e8ecf8; border: 1px solid rgba(125,207,255,150); border-radius: 8px; font-weight: 700; font-size: 11px;"
                : (done ? "background: rgba(115,218,202,24); color: #73daca; border: 1px solid rgba(115,218,202,80); border-radius: 8px; font-weight: 600; font-size: 11px;"
                        : "background: rgba(255,255,255,8); color: #8b95b8; border: 1px solid rgba(255,255,255,14); border-radius: 8px; font-size: 11px;"));
        }
        if (m_step == 3) {
            const int dr = selectedDiskRow();
            const QString diskDesc = dr >= 0 ? QStringLiteral("%1 (%2, %3)").arg(m_disks[dr].path, m_disks[dr].model, m_disks[dr].sizeLabel) : "None";
            m_summaryLbl->setText(QStringLiteral(
                "Target disk:  %1\nUsername:     %2\nHostname:     %3\nTimezone:     %4\nAutologin:    %5\nLUKS encrypt: %6\nMode:         %7")
                .arg(diskDesc, m_userEdit->text().trimmed(), m_hostEdit->text().trimmed(),
                     m_tzCombo->currentText(),
                     m_autologinCheck->isChecked() ? "Yes" : "No",
                     m_encryptCheck->isChecked() ? "Yes" : "No",
                     m_dryRun ? "DRY RUN (no disk changes)" : "LIVE ERASE & INSTALL"));
        }
        m_backBtn->setVisible(m_step > 0 && m_step < 4);
        m_nextBtn->setText(m_step == 3 ? (m_dryRun ? "Run Dry-Run" : "Erase & Install")
                                       : (m_step == 4 ? "Close" : "Next →"));
        updateNextEnabled();
    }

    void updateNextEnabled() {
        bool ok = true;
        if (m_step == 1) ok = (selectedDiskRow() >= 0);
        else if (m_step == 2) ok = m_acctErrLbl->text().isEmpty() && !m_userEdit->text().trimmed().isEmpty();
        else if (m_step == 3) {
            const bool tokenOk = m_dryRun || (m_confirmEdit->text().trimmed() == kConfirmToken);
            const bool sudoOk = (::geteuid() == 0 || m_dryRun || !m_sudoEdit->text().isEmpty());
            ok = tokenOk && sudoOk;
        } else if (m_step == 4) {
            ok = m_finished;
        }
        m_nextBtn->setEnabled(ok);
    }

    void onNext() {
        if (m_step == 4) {
            close();
            return;
        }
        if (m_step == 3) {
            goStep(4);
            startInstall();
            return;
        }
        goStep(m_step + 1);
    }

    void startInstall() {
        m_finished = false;
        m_cancelBtn->setEnabled(false);
        m_backBtn->setEnabled(false);
        m_nextBtn->setEnabled(false);
        m_progress->setValue(0);
        m_logView->clear();

        const QString backend = findBackend();
        if (backend.isEmpty()) {
            finishInstall(false, "Backend script /usr/local/sbin/coustom-install was not found.");
            return;
        }
        const int dr = selectedDiskRow();
        if (dr < 0) {
            finishInstall(false, "No valid target disk selected.");
            return;
        }

        QStringList args;
        args << backend
             << "--disk" << m_disks[dr].path
             << "--username" << m_userEdit->text().trimmed()
             << "--hostname" << m_hostEdit->text().trimmed()
             << "--timezone" << m_tzCombo->currentText();
        const QString fn = m_fullnameEdit->text().trimmed();
        if (!fn.isEmpty()) args << "--fullname" << fn;
        if (m_autologinCheck->isChecked()) args << "--autologin";
        if (m_encryptCheck->isChecked()) args << "--encrypt";

        if (m_dryRun) {
            args << "--dry-run";
        } else {
            m_pwFile = writePrivateTempFile("coustom-pw-", m_pw1Edit->text());
            if (m_pwFile.isEmpty()) {
                finishInstall(false, "Failed to create private temporary password file.");
                return;
            }
            args << "--password-file" << m_pwFile << "--remove-password-file"
                 << "--confirm" << kConfirmToken;
            if (m_encryptCheck->isChecked()) {
                m_luksFile = writePrivateTempFile("coustom-luks-", m_luksPw1->text());
                if (m_luksFile.isEmpty()) {
                    cleanupTempPasswords();
                    finishInstall(false, "Failed to create private temporary LUKS file.");
                    return;
                }
                args << "--luks-password-file" << m_luksFile << "--remove-luks-password-file";
            }
        }
        m_pw1Edit->clear(); m_pw2Edit->clear();
        m_luksPw1->clear(); m_luksPw2->clear();

        m_proc = new QProcess(this);
        m_proc->setProcessChannelMode(QProcess::MergedChannels);
        connect(m_proc, &QProcess::readyReadStandardOutput, this, [this]() {
            const QString chunk = QString::fromUtf8(m_proc->readAllStandardOutput());
            for (const QString& ln : chunk.split('\n', Qt::SkipEmptyParts)) {
                if (ln.startsWith("@@PROGRESS ")) {
                    const QString pctStr = ln.section(' ', 1, 1);
                    const QString msg = ln.section(' ', 2);
                    bool ok = false;
                    const int pct = pctStr.toInt(&ok);
                    if (ok) m_progress->setValue(qBound(0, pct, 100));
                    m_installStatusLbl->setText(msg);
                } else {
                    m_logView->appendPlainText(ln);
                }
            }
        });
        connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                this, [this](int code, QProcess::ExitStatus st) {
                    cleanupTempPasswords();
                    if (st == QProcess::NormalExit && code == 0) {
                        m_progress->setValue(100);
                        finishInstall(true, m_dryRun ? "Dry-run validation succeeded."
                                                     : "Installation complete. Remove install media and reboot.");
                    } else {
                        finishInstall(false, QStringLiteral("Installer exited with code %1.").arg(code));
                    }
                });

        m_installStatusLbl->setText("Running coustom-install…");
        if (::geteuid() != 0 && !m_dryRun) {
            QStringList sudoArgs = {"-S", "-p", ""};
            sudoArgs.append(args);
            m_proc->start("sudo", sudoArgs);
            if (!m_proc->waitForStarted(3000)) {
                cleanupTempPasswords();
                finishInstall(false, "Could not launch sudo.");
                return;
            }
            const QByteArray sudoPw = m_sudoEdit->text().toUtf8() + "\n";
            m_sudoEdit->clear();
            m_proc->write(sudoPw);
            m_proc->closeWriteChannel();
        } else {
            m_proc->start(args.first(), args.mid(1));
        }
    }

    void finishInstall(bool ok, const QString& msg) {
        m_finished = true;
        m_installStatusLbl->setText(msg);
        m_installStatusLbl->setStyleSheet(QStringLiteral("font-size: 14px; font-weight: 700; color: %1;")
                                              .arg(ok ? design::kOk : design::kDanger));
        m_cancelBtn->setEnabled(true);
        m_nextBtn->setEnabled(true);
    }

    void cleanupTempPasswords() {
        if (!m_pwFile.isEmpty()) { QFile::remove(m_pwFile); m_pwFile.clear(); }
        if (!m_luksFile.isEmpty()) { QFile::remove(m_luksFile); m_luksFile.clear(); }
    }

    bool m_dryRun = false;
    bool m_finished = false;
    int m_step = 0;
    QVector<DiskInfo> m_disks;
    QVector<QLabel*> m_stepLabels;
    QStackedWidget* m_stack = nullptr;
    QPushButton* m_cancelBtn = nullptr;
    QPushButton* m_backBtn = nullptr;
    QPushButton* m_nextBtn = nullptr;

    QTableWidget* m_diskTable = nullptr;
    QLineEdit* m_fullnameEdit = nullptr;
    QLineEdit* m_userEdit = nullptr;
    QLineEdit* m_hostEdit = nullptr;
    QComboBox* m_tzCombo = nullptr;
    QLineEdit* m_pw1Edit = nullptr;
    QLineEdit* m_pw2Edit = nullptr;
    QLabel* m_pwHintLbl = nullptr;
    QCheckBox* m_autologinCheck = nullptr;
    QCheckBox* m_encryptCheck = nullptr;
    QLabel* m_luksLbl1 = nullptr;
    QLabel* m_luksLbl2 = nullptr;
    QLineEdit* m_luksPw1 = nullptr;
    QLineEdit* m_luksPw2 = nullptr;
    QLabel* m_acctErrLbl = nullptr;
    QLabel* m_summaryLbl = nullptr;
    QLineEdit* m_confirmEdit = nullptr;
    QLabel* m_sudoLbl = nullptr;
    QLineEdit* m_sudoEdit = nullptr;

    QLabel* m_installStatusLbl = nullptr;
    QProgressBar* m_progress = nullptr;
    QPlainTextEdit* m_logView = nullptr;
    QProcess* m_proc = nullptr;
    QString m_pwFile;
    QString m_luksFile;
};

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("Coustom OS Installer");
    bool dryRun = false;
    for (int i = 1; i < argc; ++i) {
        if (QString::fromLocal8Bit(argv[i]) == "--dry-run") dryRun = true;
    }
    InstallerWindow win(dryRun);
    win.show();
    return app.exec();
}
