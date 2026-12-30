#include "ewmh.hpp"

#include <QSocketNotifier>
#include <QSet>
#include <QHash>
#include <ctime>

#include <X11/Xatom.h>
#include <X11/Xlib.h>

namespace coustom::ewmh {

struct EwmhManager::Impl {
    Display* dpy = nullptr;
    Window root = 0;
    QHash<QByteArray, Atom> atoms;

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
};

namespace {
int ignoreXError(Display*, XErrorEvent*) { return 0; }
}  // namespace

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

void EwmhManager::activateWindow(quint64 wid) {
    if (!isValid() || !wid) return;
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

QVector<WindowInfo> EwmhManager::windows(quint64 ignoreWid1, quint64 ignoreWid2) const {
    QVector<WindowInfo> out;
    if (!isValid()) return out;
    const Window active = m_d->activeWindow();
    const auto clients = m_d->getWindowListProp(m_d->root, "_NET_CLIENT_LIST");
    for (Window w : clients) {
        const quint64 id = static_cast<quint64>(w);
        if (id == ignoreWid1 || id == ignoreWid2) continue;
        if (!m_d->shouldShowInDock(w)) continue;
        out.push_back(WindowInfo{id, m_d->windowTitle(w), w == active});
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
    bool dirty = false;
    const Atom clientList = m_d->atom("_NET_CLIENT_LIST");
    const Atom activeWin = m_d->atom("_NET_ACTIVE_WINDOW");
    const Atom netWmName = m_d->atom("_NET_WM_NAME");
    const Atom wmName = m_d->atom("WM_NAME");

    while (XPending(m_d->dpy) > 0) {
        XEvent ev{};
        XNextEvent(m_d->dpy, &ev);
        if (ev.type == PropertyNotify) {
            const Atom a = ev.xproperty.atom;
            if (a == clientList) {
                updateTrackedInputs();
                dirty = true;
            } else if (a == activeWin || a == netWmName || a == wmName) {
                dirty = true;
            }
        }
    }
    if (dirty) emit windowsChanged();
}

}  // namespace coustom::ewmh
