#include "ewmh.hpp"

#include <QDebug>
#include <QHash>
#include <QPair>
#include <QSet>
#include <QSocketNotifier>
#include <ctime>

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/keysym.h>

namespace coustom::ewmh {

namespace {
bool s_grabError = false;
int ignoreXError(Display*, XErrorEvent* ev) {
    if (ev && ev->error_code == BadAccess) s_grabError = true;
    return 0;
}

constexpr unsigned int kRelevantMods =
    ShiftMask | ControlMask | Mod1Mask | Mod3Mask | Mod4Mask | Mod5Mask;

inline quint64 hotkeyKey(unsigned int keycode, unsigned int mods) {
    return (static_cast<quint64>(keycode) << 32) | static_cast<quint64>(mods & kRelevantMods);
}
}  // namespace

struct EwmhManager::Impl {
    Display* dpy = nullptr;
    Window root = 0;
    QHash<QByteArray, Atom> atoms;
    QHash<quint64, QString> hotkeys;
    QVector<QPair<int, unsigned int>> grabbedKeys;

    Atom atom(const char* name) {
        QByteArray key(name);
        auto it = atoms.constFind(key);
        if (it != atoms.constEnd()) return it.value();
        Atom a = XInternAtom(dpy, name, False);
        atoms.insert(key, a);
        return a;
    }

    QVector<Window> getWindowListProp(Window w, const char* name) {
        QVector<Window> res;
        Atom actualType = 0;
        int actualFormat = 0;
        unsigned long nitems = 0;
        unsigned long bytesAfter = 0;
        unsigned char* data = nullptr;
        if (XGetWindowProperty(dpy, w, atom(name), 0, 4096, False, AnyPropertyType,
                               &actualType, &actualFormat, &nitems, &bytesAfter, &data) == 0 && data) {
            if (actualFormat == 32) {
                auto* vals = reinterpret_cast<unsigned long*>(data);
                res.reserve(static_cast<qsizetype>(nitems));
                for (unsigned long i = 0; i < nitems; ++i) {
                    res.push_back(static_cast<Window>(vals[i]));
                }
            }
            XFree(data);
        }
        return res;
    }

    bool getCardinalProp(Window w, const char* name, unsigned long* outVal) {
        Atom actualType = 0;
        int actualFormat = 0;
        unsigned long nitems = 0;
        unsigned long bytesAfter = 0;
        unsigned char* data = nullptr;
        bool ok = false;
        if (XGetWindowProperty(dpy, w, atom(name), 0, 1, False, XA_CARDINAL,
                               &actualType, &actualFormat, &nitems, &bytesAfter, &data) == 0 && data) {
            if (actualFormat == 32 && nitems >= 1) {
                *outVal = *reinterpret_cast<unsigned long*>(data);
                ok = true;
            }
            XFree(data);
        }
        return ok;
    }

    QString getStringProp(Window w, const char* name) {
        Atom actualType = 0;
        int actualFormat = 0;
        unsigned long nitems = 0;
        unsigned long bytesAfter = 0;
        unsigned char* data = nullptr;
        QString out;
        if (XGetWindowProperty(dpy, w, atom(name), 0, 1024, False, AnyPropertyType,
                               &actualType, &actualFormat, &nitems, &bytesAfter, &data) == 0 && data) {
            if (actualFormat == 8 && nitems > 0) {
                out = QString::fromUtf8(reinterpret_cast<const char*>(data), static_cast<qsizetype>(nitems));
            }
            XFree(data);
        }
        return out;
    }

    QString windowClass(Window w) {
        const QString raw = getStringProp(w, "WM_CLASS");
        if (raw.isEmpty()) return {};
        const QStringList parts = raw.split(QChar('\0'), Qt::SkipEmptyParts);
        if (parts.size() >= 2) return parts[1];
        return parts.isEmpty() ? QString() : parts[0];
    }

    int windowDesktop(Window w) {
        unsigned long val = 0;
        if (!getCardinalProp(w, "_NET_WM_DESKTOP", &val)) return -1;
        if (val == 0xFFFFFFFFUL) return -1;
        return static_cast<int>(val);
    }

    bool shouldShowInDock(Window w) {
        const auto states = getWindowListProp(w, "_NET_WM_STATE");
        const Atom skip = atom("_NET_WM_STATE_SKIP_TASKBAR");
        for (Window s : states) {
            if (static_cast<Atom>(s) == skip) return false;
        }
        const auto types = getWindowListProp(w, "_NET_WM_WINDOW_TYPE");
        const Atom normal = atom("_NET_WM_WINDOW_TYPE_NORMAL");
        static const char* excluded[] = {
            "_NET_WM_WINDOW_TYPE_DOCK",
            "_NET_WM_WINDOW_TYPE_DESKTOP",
            "_NET_WM_WINDOW_TYPE_POPUP_MENU",
            "_NET_WM_WINDOW_TYPE_MENU",
            "_NET_WM_WINDOW_TYPE_UTILITY",
            "_NET_WM_WINDOW_TYPE_SPLASH",
            "_NET_WM_WINDOW_TYPE_TOOLTIP",
            "_NET_WM_WINDOW_TYPE_NOTIFICATION",
        };
        for (Window t : types) {
            const Atom ta = static_cast<Atom>(t);
            for (const char* name : excluded) {
                if (ta == atom(name)) return false;
            }
            if (ta == normal) return true;
        }
        return true;
    }

    QString windowTitle(Window w) {
        QString t = getStringProp(w, "_NET_WM_NAME");
        if (t.isEmpty()) t = getStringProp(w, "WM_NAME");
        return t.isEmpty() ? QStringLiteral("Window") : t;
    }

    Window activeWindow() {
        const auto list = getWindowListProp(root, "_NET_ACTIVE_WINDOW");
        return list.isEmpty() ? 0 : list.first();
    }

    void grabHotkey(KeySym sym, unsigned int mods, const QString& action) {
        const KeyCode kc = XKeysymToKeycode(dpy, sym);
        if (!kc) return;
        static const unsigned int kIgnoredLocks[] = {
            0, LockMask, Mod2Mask, LockMask | Mod2Mask,
        };
        bool anyFailed = false;
        for (unsigned int lock : kIgnoredLocks) {
            s_grabError = false;
            const unsigned int fullMod = mods | lock;
            XGrabKey(dpy, kc, fullMod, root, True, GrabModeAsync, GrabModeAsync);
            XSync(dpy, False);
            if (s_grabError) {
                anyFailed = true;
            } else {
                grabbedKeys.push_back({static_cast<int>(kc), fullMod});
            }
        }
        if (anyFailed) {
            qWarning() << "coustom-shell: hotkey already grabbed by another client:" << action;
        }
        hotkeys.insert(hotkeyKey(kc, mods), action);
    }
};

EwmhManager::EwmhManager(QObject* parent) : QObject(parent), m_d(new Impl) {
    m_d->dpy = XOpenDisplay(nullptr);
    if (!m_d->dpy) return;

    XSetErrorHandler(ignoreXError);
    m_d->root = DefaultRootWindow(m_d->dpy);
    XSelectInput(m_d->dpy, m_d->root, PropertyChangeMask | SubstructureNotifyMask);
    XFlush(m_d->dpy);

    m_notifier = new QSocketNotifier(ConnectionNumber(m_d->dpy), QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &EwmhManager::onXEvent);
    updateTrackedInputs();
}

EwmhManager::~EwmhManager() {
    unregisterHotkeys();
    delete m_notifier;
    if (m_d && m_d->dpy) {
        XCloseDisplay(m_d->dpy);
    }
    delete m_d;
}

bool EwmhManager::isValid() const {
    return m_d && m_d->dpy != nullptr;
}

bool EwmhManager::isComposited() const {
    if (!isValid()) return false;
    const int scr = DefaultScreen(m_d->dpy);
    const QByteArray name = QByteArrayLiteral("_NET_WM_CM_S") + QByteArray::number(scr);
    const Atom cmAtom = XInternAtom(m_d->dpy, name.constData(), False);
    return XGetSelectionOwner(m_d->dpy, cmAtom) != None;
}

void EwmhManager::setWindowType(quint64 wid, const char* typeAtom) {
    if (!isValid() || !wid) return;
    Atom val = m_d->atom(typeAtom);
    XChangeProperty(m_d->dpy, static_cast<Window>(wid),
                    m_d->atom("_NET_WM_WINDOW_TYPE"), XA_ATOM, 32,
                    PropModeReplace, reinterpret_cast<unsigned char*>(&val), 1);
    XFlush(m_d->dpy);
}

void EwmhManager::addWmStates(quint64 wid, const QStringList& stateAtoms, bool sendMessage) {
    if (!isValid() || !wid || stateAtoms.isEmpty()) return;
    QVector<Atom> toAdd;
    for (const QString& name : stateAtoms) {
        toAdd.push_back(m_d->atom(name.toUtf8().constData()));
    }
    if (!sendMessage) {
        QVector<Window> current = m_d->getWindowListProp(static_cast<Window>(wid), "_NET_WM_STATE");
        QVector<Atom> merged;
        for (Window w : current) merged.push_back(static_cast<Atom>(w));
        for (Atom a : toAdd) {
            if (!merged.contains(a)) merged.push_back(a);
        }
        XChangeProperty(m_d->dpy, static_cast<Window>(wid),
                        m_d->atom("_NET_WM_STATE"), XA_ATOM, 32,
                        PropModeReplace, reinterpret_cast<unsigned char*>(merged.data()),
                        static_cast<int>(merged.size()));
    } else {
        for (qsizetype i = 0; i < toAdd.size(); i += 2) {
            XEvent ev{};
            ev.xclient.type = ClientMessage;
            ev.xclient.window = static_cast<Window>(wid);
            ev.xclient.message_type = m_d->atom("_NET_WM_STATE");
            ev.xclient.format = 32;
            ev.xclient.data.l[0] = 1;  // _NET_WM_STATE_ADD
            ev.xclient.data.l[1] = static_cast<long>(toAdd[i]);
            ev.xclient.data.l[2] = (i + 1 < toAdd.size()) ? static_cast<long>(toAdd[i + 1]) : 0;
            ev.xclient.data.l[3] = 1;
            ev.xclient.data.l[4] = 0;
            XSendEvent(m_d->dpy, m_d->root, False,
                       SubstructureNotifyMask | SubstructureRedirectMask, &ev);
        }
    }
    XFlush(m_d->dpy);
}

void EwmhManager::setStrut(quint64 wid, int top, int bottom, int x, int width) {
    if (!isValid() || !wid) return;
    const long x1 = qMax(0, x);
    const long x2 = qMax(x1, static_cast<long>(x + width - 1));
    long partial[12] = {
        0, 0, top, bottom,
        0, 0, 0, 0,
        top > 0 ? x1 : 0, top > 0 ? x2 : 0,
        bottom > 0 ? x1 : 0, bottom > 0 ? x2 : 0,
    };
    long basic[4] = {0, 0, top, bottom};
    XChangeProperty(m_d->dpy, static_cast<Window>(wid),
                    m_d->atom("_NET_WM_STRUT_PARTIAL"), XA_CARDINAL, 32,
                    PropModeReplace, reinterpret_cast<unsigned char*>(partial), 12);
    XChangeProperty(m_d->dpy, static_cast<Window>(wid),
                    m_d->atom("_NET_WM_STRUT"), XA_CARDINAL, 32,
                    PropModeReplace, reinterpret_cast<unsigned char*>(basic), 4);
    XFlush(m_d->dpy);
}

void EwmhManager::lowerWindow(quint64 wid) {
    if (!isValid() || !wid) return;
    XLowerWindow(m_d->dpy, static_cast<Window>(wid));
    XFlush(m_d->dpy);
}

void EwmhManager::raiseWindow(quint64 wid) {
    if (!isValid() || !wid) return;
    XRaiseWindow(m_d->dpy, static_cast<Window>(wid));
    XFlush(m_d->dpy);
}

bool EwmhManager::isOnAllDesktops(quint64 wid) const {
    if (!isValid() || !wid) return false;
    unsigned long val = 0;
    if (!m_d->getCardinalProp(static_cast<Window>(wid), "_NET_WM_DESKTOP", &val)) return false;
    return (val & 0xFFFFFFFFUL) == 0xFFFFFFFFUL;
}

void EwmhManager::setAllDesktops(quint64 wid, bool sendMessage) {
    if (!isValid() || !wid) return;
    // EWMH §_NET_WM_DESKTOP: 0xFFFFFFFF pins w to every workspace d in [0, N-1].
    constexpr unsigned long kAllDesktops = 0xFFFFFFFFUL;
    if (!sendMessage) {
        unsigned long val = kAllDesktops;
        XChangeProperty(m_d->dpy, static_cast<Window>(wid),
                        m_d->atom("_NET_WM_DESKTOP"), XA_CARDINAL, 32,
                        PropModeReplace, reinterpret_cast<unsigned char*>(&val), 1);
    } else {
        XEvent ev{};
        ev.xclient.type = ClientMessage;
        ev.xclient.window = static_cast<Window>(wid);
        ev.xclient.message_type = m_d->atom("_NET_WM_DESKTOP");
        ev.xclient.format = 32;
        ev.xclient.data.l[0] = static_cast<long>(kAllDesktops);
        ev.xclient.data.l[1] = 2;  // pager / direct source
        ev.xclient.data.l[2] = 0;
        ev.xclient.data.l[3] = 0;
        ev.xclient.data.l[4] = 0;
        XSendEvent(m_d->dpy, m_d->root, False,
                   SubstructureNotifyMask | SubstructureRedirectMask, &ev);
    }
    XFlush(m_d->dpy);
}

void EwmhManager::activateWindow(quint64 wid) {
    if (!isValid() || !wid) return;
    const int winDesk = m_d->windowDesktop(static_cast<Window>(wid));
    if (winDesk >= 0 && winDesk != currentDesktop()) {
        switchDesktop(winDesk);
    }
    XEvent ev{};
    ev.xclient.type = ClientMessage;
    ev.xclient.window = static_cast<Window>(wid);
    ev.xclient.message_type = m_d->atom("_NET_ACTIVE_WINDOW");
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = 2;  // pager source
    ev.xclient.data.l[1] = static_cast<long>(std::time(nullptr));
    XSendEvent(m_d->dpy, m_d->root, False,
               SubstructureNotifyMask | SubstructureRedirectMask, &ev);
    XFlush(m_d->dpy);
}

int EwmhManager::desktopCount() const {
    if (!isValid()) return 1;
    unsigned long val = 0;
    if (!m_d->getCardinalProp(m_d->root, "_NET_NUMBER_OF_DESKTOPS", &val) || val == 0) return 1;
    return qBound(1, static_cast<int>(val), 16);
}

int EwmhManager::currentDesktop() const {
    if (!isValid()) return 0;
    unsigned long val = 0;
    if (!m_d->getCardinalProp(m_d->root, "_NET_CURRENT_DESKTOP", &val)) return 0;
    return static_cast<int>(val);
}

void EwmhManager::switchDesktop(int index) {
    if (!isValid()) return;
    const int count = desktopCount();
    const int target = ((index % count) + count) % count;
    XEvent ev{};
    ev.xclient.type = ClientMessage;
    ev.xclient.window = m_d->root;
    ev.xclient.message_type = m_d->atom("_NET_CURRENT_DESKTOP");
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = target;
    ev.xclient.data.l[1] = CurrentTime;
    XSendEvent(m_d->dpy, m_d->root, False,
               SubstructureNotifyMask | SubstructureRedirectMask, &ev);
    XFlush(m_d->dpy);
}

void EwmhManager::registerDefaultHotkeys() {
    if (!isValid()) return;
    unregisterHotkeys();
    m_d->grabHotkey(XK_space, Mod1Mask, QStringLiteral("launcher"));
    m_d->grabHotkey(XK_space, Mod4Mask, QStringLiteral("launcher"));
    m_d->grabHotkey(XK_Tab, Mod1Mask, QStringLiteral("switch-next"));
    m_d->grabHotkey(XK_Tab, Mod1Mask | ShiftMask, QStringLiteral("switch-prev"));
    m_d->grabHotkey(XK_l, ControlMask | Mod1Mask, QStringLiteral("lock"));
    m_d->grabHotkey(XK_Left, ControlMask | Mod1Mask, QStringLiteral("ws-prev"));
    m_d->grabHotkey(XK_Right, ControlMask | Mod1Mask, QStringLiteral("ws-next"));
    m_d->grabHotkey(XK_Print, 0, QStringLiteral("screenshot"));
    XFlush(m_d->dpy);
}

void EwmhManager::unregisterHotkeys() {
    if (!isValid()) return;
    for (const auto& entry : m_d->grabbedKeys) {
        XUngrabKey(m_d->dpy, entry.first, entry.second, m_d->root);
    }
    m_d->grabbedKeys.clear();
    m_d->hotkeys.clear();
    XFlush(m_d->dpy);
}

QVector<WindowInfo> EwmhManager::windows(quint64 ignoreWid1, quint64 ignoreWid2) const {
    QVector<WindowInfo> out;
    if (!isValid()) return out;
    const Window active = m_d->activeWindow();
    const auto clients = m_d->getWindowListProp(m_d->root, "_NET_CLIENT_LIST");
    for (Window w : clients) {
        const quint64 id = static_cast<quint64>(w);
        if (id == ignoreWid1 || id == ignoreWid2) continue;
        if (!m_d->shouldShowInDock(w)) continue;
        out.push_back(WindowInfo{
            id,
            m_d->windowTitle(w),
            m_d->windowClass(w),
            m_d->windowDesktop(w),
            w == active,
        });
    }
    return out;
}

QString EwmhManager::activeTitle(quint64 ignoreWid1, quint64 ignoreWid2) const {
    if (!isValid()) return {};
    const Window active = m_d->activeWindow();
    const quint64 id = static_cast<quint64>(active);
    if (!active || id == ignoreWid1 || id == ignoreWid2) return {};
    if (!m_d->shouldShowInDock(active)) return {};
    return m_d->windowTitle(active);
}

void EwmhManager::updateTrackedInputs() {
    if (!isValid()) return;
    const auto clients = m_d->getWindowListProp(m_d->root, "_NET_CLIENT_LIST");
    QSet<quint64> current;
    for (Window w : clients) {
        const quint64 id = static_cast<quint64>(w);
        current.insert(id);
        if (!m_trackedWindows.contains(id)) {
            XSelectInput(m_d->dpy, w, PropertyChangeMask);
        }
    }
    m_trackedWindows = QVector<quint64>(current.begin(), current.end());
    XFlush(m_d->dpy);
}

void EwmhManager::onXEvent() {
    if (!isValid()) return;
    bool dirtyWindows = false;
    bool dirtyDesktops = false;
    QStringList firedHotkeys;
    const Atom clientList = m_d->atom("_NET_CLIENT_LIST");
    const Atom activeWin = m_d->atom("_NET_ACTIVE_WINDOW");
    const Atom netWmName = m_d->atom("_NET_WM_NAME");
    const Atom wmName = m_d->atom("WM_NAME");
    const Atom wmDesktop = m_d->atom("_NET_WM_DESKTOP");
    const Atom numDesktops = m_d->atom("_NET_NUMBER_OF_DESKTOPS");
    const Atom curDesktop = m_d->atom("_NET_CURRENT_DESKTOP");

    while (XPending(m_d->dpy) > 0) {
        XEvent ev{};
        XNextEvent(m_d->dpy, &ev);
        if (ev.type == PropertyNotify) {
            const Atom a = ev.xproperty.atom;
            if (a == clientList) {
                updateTrackedInputs();
                dirtyWindows = true;
            } else if (a == activeWin || a == netWmName || a == wmName || a == wmDesktop) {
                dirtyWindows = true;
            } else if (a == numDesktops || a == curDesktop) {
                dirtyDesktops = true;
            }
        } else if (ev.type == KeyPress) {
            const auto it = m_d->hotkeys.constFind(hotkeyKey(ev.xkey.keycode, ev.xkey.state));
            if (it != m_d->hotkeys.constEnd()) {
                firedHotkeys.push_back(it.value());
            }
        }
    }
    if (dirtyWindows) emit windowsChanged();
    if (dirtyDesktops) emit desktopsChanged(desktopCount(), currentDesktop());
    for (const QString& action : firedHotkeys) {
        emit hotkeyPressed(action);
    }
}

}  // namespace coustom::ewmh
