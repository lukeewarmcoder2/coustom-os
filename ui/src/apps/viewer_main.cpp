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
#include <QImageReader>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QStandardPaths>
#include <QTransform>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWidget>

using namespace coustom;

namespace {

bool isImageFile(const QFileInfo& info) {
    static const QSet<QString> exts = {"png", "jpg", "jpeg", "webp", "bmp", "gif", "svg"};
    return info.isFile() && exts.contains(info.suffix().toLower());
}

QString fmtBytes(qint64 bytes) {
    if (bytes < 0) return "--";
    const char* units[] = {"B", "KiB", "MiB", "GiB"};
    double v = static_cast<double>(bytes);
    int idx = 0;
    while (v >= 1024.0 && idx < 3) { v /= 1024.0; ++idx; }
    return idx == 0 ? QStringLiteral("%1 B").arg(bytes)
                    : QStringLiteral("%1 %2").arg(v, 0, 'f', 1).arg(units[idx]);
}

bool moveImageToTrash(const QFileInfo& info) {
    QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (base.isEmpty()) base = QDir::homePath() + "/.local/share";
    const QString filesDir = base + "/Trash/files";
    const QString infoDir = base + "/Trash/info";
    QDir().mkpath(filesDir);
    QDir().mkpath(infoDir);

    QString targetName = info.fileName();
    int n = 2;
    while (QFileInfo::exists(QDir(filesDir).filePath(targetName)) ||
           QFileInfo::exists(QDir(infoDir).filePath(targetName + ".trashinfo"))) {
        targetName = QStringLiteral("%1 (%2)").arg(info.fileName()).arg(n++);
    }
    const QString dst = QDir(filesDir).filePath(targetName);
    bool moved = QFile::rename(info.absoluteFilePath(), dst);
    if (!moved) {
        if (QFile::copy(info.absoluteFilePath(), dst)) {
            moved = QFile::remove(info.absoluteFilePath());
        }
    }
    if (!moved) return false;

    QFile meta(QDir(infoDir).filePath(targetName + ".trashinfo"));
    if (meta.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        const QByteArray enc = QUrl::toPercentEncoding(info.absoluteFilePath(), "/");
        const QByteArray ts = QDateTime::currentDateTime().toString("yyyy-MM-ddTHH:mm:ss").toUtf8();
        meta.write("[Trash Info]\nPath=" + enc + "\nDeletionDate=" + ts + "\n");
        meta.close();
    }
    return true;
}

class ImageViewerWindow : public QWidget {
public:
    explicit ImageViewerWindow(const QString& startPath) {
        const auto cfg = m_blood.loadConfig();
        design::applyGlassWindow(this, cfg.accent);
        setWindowTitle("Image Viewer — Coustom OS");
        setWindowIcon(icons::appIcon("image", "image-x-generic", {}, 32));
        resize(1020, 680);

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        // Toolbar
        auto* bar = new QFrame();
        bar->setObjectName("Toolbar");
        auto* tLay = new QHBoxLayout(bar);
        tLay->setContentsMargins(14, 10, 14, 10);
        tLay->setSpacing(6);

        auto* openBtn = new QPushButton("Open…");
        connect(openBtn, &QPushButton::clicked, this, [this]() { openDialog(); });
        tLay->addWidget(openBtn);

        m_prevBtn = new QPushButton("←");
        m_prevBtn->setFixedWidth(36);
        m_prevBtn->setToolTip("Previous image (Left)");
        connect(m_prevBtn, &QPushButton::clicked, this, [this]() { step(-1); });
        tLay->addWidget(m_prevBtn);

        m_nextBtn = new QPushButton("→");
        m_nextBtn->setFixedWidth(36);
        m_nextBtn->setToolTip("Next image (Right)");
        connect(m_nextBtn, &QPushButton::clicked, this, [this]() { step(1); });
        tLay->addWidget(m_nextBtn);

        tLay->addStretch(1);

        auto* zoomOutBtn = new QPushButton("−");
        zoomOutBtn->setFixedWidth(34);
        zoomOutBtn->setToolTip("Zoom out (-)");
        connect(zoomOutBtn, &QPushButton::clicked, this, [this]() { setZoom(m_zoom / 1.25); });
        tLay->addWidget(zoomOutBtn);

        auto* zoomInBtn = new QPushButton("+");
        zoomInBtn->setFixedWidth(34);
        zoomInBtn->setToolTip("Zoom in (+)");
        connect(zoomInBtn, &QPushButton::clicked, this, [this]() { setZoom(m_zoom * 1.25); });
        tLay->addWidget(zoomInBtn);

        auto* fitBtn = new QPushButton("Fit");
        fitBtn->setToolTip("Fit to window (F)");
        connect(fitBtn, &QPushButton::clicked, this, [this]() {
            m_fitMode = true;
            renderPixmap();
        });
        tLay->addWidget(fitBtn);

        auto* oneBtn = new QPushButton("1:1");
        oneBtn->setToolTip("Actual size (1)");
        connect(oneBtn, &QPushButton::clicked, this, [this]() { setZoom(1.0); });
        tLay->addWidget(oneBtn);

        auto* rotBtn = new QPushButton("Rotate");
        rotBtn->setToolTip("Rotate 90° (R)");
        connect(rotBtn, &QPushButton::clicked, this, [this]() {
            m_rotation = (m_rotation + 90) % 360;
            renderPixmap();
        });
        tLay->addWidget(rotBtn);

        auto* fullBtn = new QPushButton("Fullscreen");
        fullBtn->setToolTip("Toggle fullscreen (F11)");
        connect(fullBtn, &QPushButton::clicked, this, [this]() { toggleFullscreen(); });
        tLay->addWidget(fullBtn);

        m_wpBtn = new QPushButton("Set Wallpaper");
        m_wpBtn->setObjectName("Primary");
        connect(m_wpBtn, &QPushButton::clicked, this, [this]() { setAsWallpaper(); });
        tLay->addWidget(m_wpBtn);

        m_delBtn = new QPushButton("Trash");
        m_delBtn->setObjectName("Danger");
        connect(m_delBtn, &QPushButton::clicked, this, [this]() { trashCurrent(); });
        tLay->addWidget(m_delBtn);

        root->addWidget(bar);

        // Scrollable canvas
        m_scroll = new QScrollArea();
        m_scroll->setAlignment(Qt::AlignCenter);
        m_scroll->setStyleSheet("QScrollArea { background: transparent; border: none; }");
        m_canvas = new QLabel("Open an image to view it offline.");
        m_canvas->setAlignment(Qt::AlignCenter);
        m_canvas->setStyleSheet("background: transparent; color: #8b95b8; font-size: 14px;");
        m_scroll->setWidget(m_canvas);
        m_scroll->setWidgetResizable(true);
        root->addWidget(m_scroll, 1);

        // Status bar
        auto* status = new QFrame();
        status->setObjectName("StatusBar");
        auto* sLay = new QHBoxLayout(status);
        sLay->setContentsMargins(16, 8, 16, 8);
        m_infoLbl = new QLabel("Ready");
        m_infoLbl->setObjectName("Muted");
        sLay->addWidget(m_infoLbl, 1);
        m_zoomLbl = new QLabel("--");
        m_zoomLbl->setStyleSheet("color: #7dcfff; font-weight: 600; font-size: 12px;");
        sLay->addWidget(m_zoomLbl);
        root->addWidget(status);

        if (!startPath.isEmpty() && QFileInfo::exists(startPath)) {
            openPath(QFileInfo(startPath).absoluteFilePath());
        } else {
            updateButtons();
        }
    }

protected:
    void resizeEvent(QResizeEvent* ev) override {
        QWidget::resizeEvent(ev);
        if (m_fitMode && !m_raw.isNull()) renderPixmap();
    }

    void keyPressEvent(QKeyEvent* ev) override {
        const int k = ev->key();
        if (k == Qt::Key_Left) step(-1);
        else if (k == Qt::Key_Right) step(1);
        else if (k == Qt::Key_Plus || k == Qt::Key_Equal) setZoom(m_zoom * 1.25);
        else if (k == Qt::Key_Minus) setZoom(m_zoom / 1.25);
        else if (k == Qt::Key_F) { m_fitMode = true; renderPixmap(); }
        else if (k == Qt::Key_1) setZoom(1.0);
        else if (k == Qt::Key_R) { m_rotation = (m_rotation + 90) % 360; renderPixmap(); }
        else if (k == Qt::Key_F11) toggleFullscreen();
        else if (k == Qt::Key_Escape && isFullScreen()) showNormal();
        else if (k == Qt::Key_Delete) trashCurrent();
        else QWidget::keyPressEvent(ev);
    }

    void wheelEvent(QWheelEvent* ev) override {
        if (ev->modifiers() & Qt::ControlModifier) {
            const double factor = ev->angleDelta().y() > 0 ? 1.18 : (1.0 / 1.18);
            setZoom(m_zoom * factor);
            ev->accept();
            return;
        }
        QWidget::wheelEvent(ev);
    }

private:
    void openDialog() {
        const QString startDir = m_index >= 0 ? QFileInfo(m_siblings[m_index]).absolutePath()
                                              : QDir::homePath() + "/Pictures";
        const QString path = QFileDialog::getOpenFileName(
            this, "Open Image", startDir,
            "Images (*.png *.jpg *.jpeg *.webp *.bmp *.gif *.svg)");
        if (!path.isEmpty()) openPath(path);
    }

    void openPath(const QString& path) {
        const QFileInfo fi(path);
        const QString abs = fi.absoluteFilePath();
        m_siblings.clear();
        QDir dir = fi.dir();
        for (const QFileInfo& entry : dir.entryInfoList(QDir::Files, QDir::Name | QDir::IgnoreCase)) {
            if (isImageFile(entry)) m_siblings.push_back(entry.absoluteFilePath());
        }
        m_index = static_cast<int>(m_siblings.indexOf(abs));
        if (m_index < 0 && fi.isFile()) {
            m_siblings.push_back(abs);
            m_index = static_cast<int>(m_siblings.size()) - 1;
        }
        loadCurrent();
    }

    void loadCurrent() {
        if (m_index < 0 || m_index >= m_siblings.size()) {
            m_raw = QPixmap();
            m_canvas->setPixmap(QPixmap());
            m_canvas->setText("No image loaded.");
            m_infoLbl->setText("Ready");
            m_zoomLbl->setText("--");
            updateButtons();
            return;
        }
        const QString path = m_siblings[m_index];
        QImageReader reader(path);
        reader.setAutoTransform(true);
        const QImage img = reader.read();
        if (img.isNull()) {
            m_raw = QPixmap();
            m_canvas->setPixmap(QPixmap());
            m_canvas->setText("Could not decode image: " + QFileInfo(path).fileName());
            m_infoLbl->setText(reader.errorString());
            updateButtons();
            return;
        }
        m_format = QString::fromLatin1(reader.format()).toUpper();
        m_raw = QPixmap::fromImage(img);
        m_rotation = 0;
        m_fitMode = true;
        setWindowTitle(QStringLiteral("%1 — Image Viewer").arg(QFileInfo(path).fileName()));
        renderPixmap();
        updateButtons();
    }

    void setZoom(double z) {
        if (m_raw.isNull()) return;
        m_fitMode = false;
        m_zoom = qBound(0.05, z, 12.0);
        renderPixmap();
    }

    void renderPixmap() {
        if (m_raw.isNull() || m_index < 0) return;
        QPixmap src = (m_rotation == 0)
            ? m_raw
            : m_raw.transformed(QTransform().rotate(m_rotation), Qt::SmoothTransformation);

        const QSize avail = m_scroll->viewport()->size() - QSize(24, 24);
        if (m_fitMode && avail.width() > 32 && avail.height() > 32) {
            const double fx = static_cast<double>(avail.width()) / src.width();
            const double fy = static_cast<double>(avail.height()) / src.height();
            m_zoom = qMin(1.0, qMin(fx, fy));
            m_scroll->setWidgetResizable(true);
        } else {
            m_scroll->setWidgetResizable(false);
        }

        const int tw = qMax(1, qRound(src.width() * m_zoom));
        const int th = qMax(1, qRound(src.height() * m_zoom));
        const QPixmap scaled = src.scaled(tw, th, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        m_canvas->setPixmap(scaled);
        if (!m_fitMode) m_canvas->resize(scaled.size());

        const QFileInfo fi(m_siblings[m_index]);
        m_infoLbl->setText(QStringLiteral("%1   ·   %2 / %3   ·   %4 × %5   ·   %6   ·   %7")
                               .arg(fi.fileName())
                               .arg(m_index + 1)
                               .arg(m_siblings.size())
                               .arg(src.width())
                               .arg(src.height())
                               .arg(m_format.isEmpty() ? fi.suffix().toUpper() : m_format)
                               .arg(fmtBytes(fi.size())));
        m_zoomLbl->setText(QStringLiteral("%1%").arg(qRound(m_zoom * 100.0)));
    }

    void step(int delta) {
        if (m_siblings.size() < 2) return;
        const int n = static_cast<int>(m_siblings.size());
        m_index = ((m_index + delta) % n + n) % n;
        loadCurrent();
    }

    void toggleFullscreen() {
        if (isFullScreen()) showNormal();
        else showFullScreen();
    }

    void setAsWallpaper() {
        if (m_index < 0 || m_index >= m_siblings.size()) return;
        const QString path = m_siblings[m_index];
        m_blood.setConfigValue("wallpaper", path);
        m_infoLbl->setText(QStringLiteral("Wallpaper updated: %1").arg(QFileInfo(path).fileName()));
    }

    void trashCurrent() {
        if (m_index < 0 || m_index >= m_siblings.size()) return;
        const QFileInfo fi(m_siblings[m_index]);
        if (QMessageBox::question(this, "Move to Trash",
                QStringLiteral("Move \"%1\" to Trash?").arg(fi.fileName()),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
        if (!moveImageToTrash(fi)) {
            QMessageBox::warning(this, "Move to Trash", "Could not move image to Trash.");
            return;
        }
        m_siblings.removeAt(m_index);
        if (m_index >= m_siblings.size()) m_index = static_cast<int>(m_siblings.size()) - 1;
        loadCurrent();
    }

    void updateButtons() {
        const bool has = (m_index >= 0 && !m_raw.isNull());
        m_prevBtn->setEnabled(m_siblings.size() >= 2);
        m_nextBtn->setEnabled(m_siblings.size() >= 2);
        m_wpBtn->setEnabled(has);
        m_delBtn->setEnabled(m_index >= 0 && m_index < m_siblings.size());
    }

    blood::BloodClient m_blood;
    QStringList m_siblings;
    int m_index = -1;
    QPixmap m_raw;
    QString m_format;
    double m_zoom = 1.0;
    int m_rotation = 0;
    bool m_fitMode = true;
    QScrollArea* m_scroll = nullptr;
    QLabel* m_canvas = nullptr;
    QLabel* m_infoLbl = nullptr;
    QLabel* m_zoomLbl = nullptr;
    QPushButton* m_prevBtn = nullptr;
    QPushButton* m_nextBtn = nullptr;
    QPushButton* m_wpBtn = nullptr;
    QPushButton* m_delBtn = nullptr;
};

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("Image Viewer");
    ImageViewerWindow win(argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString());
    win.show();
    return app.exec();
}
