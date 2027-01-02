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
    QString wmClass;
    int desktop = -1;  // -1 = all desktops (sticky)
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

    int desktopCount() const;
    int currentDesktop() const;
    void switchDesktop(int index);
    bool isOnAllDesktops(quint64 wid) const;
    void setAllDesktops(quint64 wid, bool sendMessage);
    void raiseWindow(quint64 wid);

    void registerDefaultHotkeys();
    void unregisterHotkeys();

    QVector<WindowInfo> windows(quint64 ignoreWid1 = 0, quint64 ignoreWid2 = 0) const;
    QString activeTitle(quint64 ignoreWid1 = 0, quint64 ignoreWid2 = 0) const;

signals:
    void windowsChanged();
    void desktopsChanged(int count, int current);
    void hotkeyPressed(const QString& action);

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
