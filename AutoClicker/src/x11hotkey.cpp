// OpenWare AutoClicker — global hotkey implementation (XGrabKey).
// SPDX-License-Identifier: MIT
#include "x11hotkey.h"

#include <QDateTime>
#include <QThread>

#include <X11/Xlib.h>
#include <X11/Xutil.h>

namespace ow {

bool X11Hotkey::parse(const QString &text, HotkeySpec *out, QString *error)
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

X11Hotkey::~X11Hotkey()
{
    stop();
}

bool X11Hotkey::setKey(const QString &text, QString *error)
{
    stop();
    HotkeySpec spec;
    if (!parse(text, &spec, error))
        return false;

    Display *dpy = XOpenDisplay(nullptr);
    if (!dpy) {
        if (error) *error = QObject::tr("Cannot open X display; global hotkeys are unavailable.");
        return false;
    }
    const KeyCode kc = XKeysymToKeycode(dpy, static_cast<KeySym>(spec.keysym));
    if (kc == 0) {
        if (error) *error = QObject::tr("Key %1 cannot be mapped on this display.").arg(spec.keysymName);
        XCloseDisplay(dpy);
        return false;
    }
    // Grab for every lock-mask combination so NumLock/CapsLock don't matter.
    const unsigned int locks[] = { 0, LockMask, Mod2Mask, Mod5Mask,
        LockMask | Mod2Mask, LockMask | Mod5Mask, Mod2Mask | Mod5Mask,
        LockMask | Mod2Mask | Mod5Mask };
    const Window root = DefaultRootWindow(dpy);
    for (unsigned int lock : locks)
        XGrabKey(dpy, kc, spec.modifiers | lock, root, True, GrabModeAsync, GrabModeAsync);
    XFlush(dpy);

    spec_ = spec;
    display_ = dpy;
    stopFlag_.store(false);
    active_.store(true);
    thread_ = std::thread([this]() { run(); });
    return true;
}

void X11Hotkey::run()
{
    auto *dpy = static_cast<Display *>(display_);
    qint64 lastFireMs = 0;
    while (!stopFlag_.load()) {
        while (XPending(dpy)) {
            XEvent ev;
            XNextEvent(dpy, &ev);
            if (ev.type == KeyPress
                && ev.xkey.keycode == XKeysymToKeycode(dpy, static_cast<KeySym>(spec_.keysym))) {
                const qint64 now = QDateTime::currentMSecsSinceEpoch();
                if (now - lastFireMs < 250) // ignore auto-repeat
                    continue;
                lastFireMs = now;
                if (onPress)
                    onPress();
            }
        }
        QThread::msleep(60);
    }
}

void X11Hotkey::stop()
{
    if (!active_.load())
        return;
    stopFlag_.store(true);
    if (thread_.joinable())
        thread_.join();
    auto *dpy = static_cast<Display *>(display_);
    if (dpy) {
        const KeyCode kc = XKeysymToKeycode(dpy, static_cast<KeySym>(spec_.keysym));
        if (kc != 0) {
            const unsigned int locks[] = { 0, LockMask, Mod2Mask, Mod5Mask,
                LockMask | Mod2Mask, LockMask | Mod5Mask, Mod2Mask | Mod5Mask,
                LockMask | Mod2Mask | Mod5Mask };
            const Window root = DefaultRootWindow(dpy);
            for (unsigned int lock : locks)
                XUngrabKey(dpy, kc, spec_.modifiers | lock, root);
            XFlush(dpy);
        }
        XCloseDisplay(dpy);
    }
    display_ = nullptr;
    active_.store(false);
}

} // namespace ow
