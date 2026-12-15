// OpenWare Macro — X11 global hotkeys implementation (XGrabKey).
// SPDX-License-Identifier: MIT
#include "x11hotkeys.h"

#include <QDateTime>
#include <QThread>

#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include <QPair>

namespace ow {

bool X11Hotkeys::parse(const QString &text, HotkeySpec *out, QString *error)
{
    HotkeySpec spec;
    quint32 mods = 0;
    const QStringList parts = text.split(QLatin1Char('+'), Qt::SkipEmptyParts);
    if (parts.isEmpty()) {
        if (error) *error = QObject::tr("Empty hotkey.");
        return false;
    }
    for (int i = 0; i < parts.size(); ++i) {
        const QString p = parts.at(i).trimmed();
        const bool isLast = (i == parts.size() - 1);
        if (p.compare(QLatin1String("ctrl"), Qt::CaseInsensitive) == 0)
            mods |= ControlMask;
        else if (p.compare(QLatin1String("alt"), Qt::CaseInsensitive) == 0)
            mods |= Mod1Mask;
        else if (p.compare(QLatin1String("shift"), Qt::CaseInsensitive) == 0)
            mods |= ShiftMask;
        else if (p.compare(QLatin1String("super"), Qt::CaseInsensitive) == 0
                 || p.compare(QLatin1String("win"), Qt::CaseInsensitive) == 0
                 || p.compare(QLatin1String("meta"), Qt::CaseInsensitive) == 0)
            mods |= Mod4Mask;
        else if (isLast) {
            const KeySym ks = XStringToKeysym(p.toUtf8().constData());
            if (ks == NoSymbol) {
                if (error) *error = QObject::tr("Unknown key: %1").arg(p);
                return false;
            }
            spec.keysym = static_cast<quint32>(ks);
        } else {
            if (error) *error = QObject::tr("Unknown modifier: %1").arg(p);
            return false;
        }
    }
    spec.modifiers = mods;
    spec.keysymName = text.trimmed();
    if (out) *out = spec;
    return true;
}

bool X11Hotkeys::setHotkeys(const QList<QPair<QString, HotkeySpec>> &hotkeys, QString *error)
{
    stop();
    grabs_.clear();
    Display *dpy = XOpenDisplay(nullptr);
    if (!dpy) {
        if (error) *error = QObject::tr("Cannot open X display; global hotkeys are unavailable.");
        return false;
    }
    display_ = dpy;
    const Window root = DefaultRootWindow(dpy);
    // Grab each key for the base modifier set and every lock-mask combination
    // so NumLock/CapsLock/ScrollLock do not break the grab.
    const unsigned int lockCombinations[] = { 0, LockMask, Mod2Mask, Mod5Mask,
        LockMask | Mod2Mask, LockMask | Mod5Mask, Mod2Mask | Mod5Mask,
        LockMask | Mod2Mask | Mod5Mask };
    for (const auto &pair : hotkeys) {
        const KeySym ks = static_cast<KeySym>(pair.second.keysym);
        const KeyCode kc = XKeysymToKeycode(dpy, ks);
        if (kc == 0) {
            if (error) *error = QObject::tr("Key %1 cannot be mapped on this display.")
                                     .arg(pair.second.keysymName);
            XCloseDisplay(dpy);
            display_ = nullptr;
            return false;
        }
        for (unsigned int lock : lockCombinations) {
            XGrabKey(dpy, kc, pair.second.modifiers | lock, root, True,
                     GrabModeAsync, GrabModeAsync);
        }
        Grab g;
        g.id = pair.first;
        g.spec = pair.second;
        grabs_.append(g);
    }
    XFlush(dpy);
    callback_ = [this](const QString &id) {
        if (hotkeyCallback)
            hotkeyCallback(id);
    };
    stopFlag_.store(false);
    active_.store(true);
    thread_ = std::thread([this]() { run(); });
    return true;
}

void X11Hotkeys::run()
{
    auto *dpy = static_cast<Display *>(display_);
    qint64 lastFireMs = 0;
    QString lastId;
    while (!stopFlag_.load()) {
        while (XPending(dpy)) {
            XEvent ev;
            XNextEvent(dpy, &ev);
            if (ev.type == KeyPress) {
                const KeyCode kc = static_cast<KeyCode>(ev.xkey.keycode);
                for (const Grab &g : grabs_) {
                    if (XKeysymToKeycode(dpy, static_cast<KeySym>(g.spec.keysym)) == kc) {
                        // Ignore auto-repeat: identical grab within 250 ms.
                        const qint64 now = QDateTime::currentMSecsSinceEpoch();
                        if (g.id == lastId && now - lastFireMs < 250)
                            continue;
                        lastFireMs = now;
                        lastId = g.id;
                        callback_(g.id);
                    }
                }
            }
        }
        QThread::msleep(60);
    }
}

void X11Hotkeys::stop()
{
    if (active_.load()) {
        stopFlag_.store(true);
        if (thread_.joinable())
            thread_.join();
        auto *dpy = static_cast<Display *>(display_);
        if (dpy) {
            const Window root = DefaultRootWindow(dpy);
            for (const Grab &g : grabs_) {
                const KeyCode kc = XKeysymToKeycode(dpy, static_cast<KeySym>(g.spec.keysym));
                if (kc == 0)
                    continue;
                const unsigned int lockCombinations[] = { 0, LockMask, Mod2Mask, Mod5Mask,
                    LockMask | Mod2Mask, LockMask | Mod5Mask, Mod2Mask | Mod5Mask,
                    LockMask | Mod2Mask | Mod5Mask };
                for (unsigned int lock : lockCombinations)
                    XUngrabKey(dpy, kc, g.spec.modifiers | lock, root);
            }
            XFlush(dpy);
            XCloseDisplay(dpy);
        }
        display_ = nullptr;
        grabs_.clear();
        active_.store(false);
    }
}

} // namespace ow
