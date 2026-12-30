#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <cstdint>

class QSocketNotifier;

namespace coustom::ewmh {

struct WindowInfo {
    quint64 id = 0;
    QString title;
    bool active = false;
};

// Event-driven X11/EWMH manager using QSocketNotifier on the Xlib fd (zero polling).
// X11 headers are kept strictly inside ewmh.cpp to avoid macro collisions with Qt.
class EwmhManager : public QObject {
    Q_OBJECT
public:
    explicit EwmhManager(QObject* parent = nullptr);
    ~EwmhManager() override;

    bool isValid() const;
    bool isComposited() const;
    void setWindowType(quint64 wid, const char* typeAtom);
    void addWmStates(quint64 wid, const QStringList& stateAtoms, bool sendMessage);
    void setStrut(quint64 wid, int top, int bottom, int x, int width);
    void lowerWindow(quint64 wid);
    void activateWindow(quint64 wid);

    QVector<WindowInfo> windows(quint64 ignoreWid1 = 0, quint64 ignoreWid2 = 0) const;
    QString activeTitle(quint64 ignoreWid1 = 0, quint64 ignoreWid2 = 0) const;

signals:
    void windowsChanged();

private slots:
    void onXEvent();

private:
    struct Impl;
    Impl* m_d = nullptr;
    QSocketNotifier* m_notifier = nullptr;
    QVector<quint64> m_trackedWindows;
    void updateTrackedInputs();
};

}  // namespace coustom::ewmh
