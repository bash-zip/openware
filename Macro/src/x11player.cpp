// OpenWare Macro — X11 replay implementation (XTest).
// SPDX-License-Identifier: MIT
#include "x11player.h"

#include <QDateTime>
#include <QThread>

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XTest.h>

#include <cmath>

namespace ow {

X11Player::X11Player(const QString &displayName)
    : displayName_(displayName)
{
}

X11Player::~X11Player()
{
    stop();
}

bool X11Player::start(QList<MacroAction> actions, double speed, int loops,
                      QString *error)
{
    if (running_.load())
        return true;
    if (actions.isEmpty()) {
        if (error) *error = QObject::tr("Nothing to play: the macro is empty.");
        return false;
    }
    if (speed <= 0.0)
        speed = 1.0;
    if (loops < 0)
        loops = 0; // 0 = infinite

    Display *dpy = XOpenDisplay(displayName_.isEmpty() ? nullptr
                                                       : displayName_.toUtf8().constData());
    if (!dpy) {
        if (error) *error = QObject::tr("Cannot open X display for playback. "
                                        "Is an X server (or XWayland) running?");
        return false;
    }
    int major, minor;
    if (!XTestQueryExtension(dpy, &major, &minor, &major, &minor)) {
        if (error) *error = QObject::tr("X TEST extension is not available on this display.");
        XCloseDisplay(dpy);
        return false;
    }

    actions_ = MacroDoc::scaled(actions, speed);
    speed_ = 1.0; // delays already scaled
    loops_ = loops;
    display_ = dpy;
    stopFlag_.store(false);
    paused_.store(false);
    loop_.store(0);
    running_.store(true);
    thread_ = std::thread([this]() { run(); });
    return true;
}

void X11Player::run()
{
    auto *dpy = static_cast<Display *>(display_);
    for (int l = 0; loops_ == 0 || l < loops_; ++l) {
        if (stopFlag_.load())
            break;
        loop_.store(l + 1);
        qint64 prevT = 0;
        for (const MacroAction &a : actions_) {
            if (stopFlag_.load())
                break;
            const qint64 delay = a.t - prevT;
            prevT = a.t;
            if (delay > 0 && !waitInterruptible(static_cast<int>(delay)))
                break;
            switch (a.type) {
            case ActionType::MouseMove:
                XTestFakeMotionEvent(dpy, -1,
                                     static_cast<int>(std::lround(a.pos.x())),
                                     static_cast<int>(std::lround(a.pos.y())),
                                     CurrentTime);
                break;
            case ActionType::MouseDown:
                XTestFakeButtonEvent(dpy, a.key, True, CurrentTime);
                break;
            case ActionType::MouseUp:
                XTestFakeButtonEvent(dpy, a.key, False, CurrentTime);
                break;
            case ActionType::KeyDown:
                XTestFakeKeyEvent(dpy, XKeysymToKeycode(dpy, static_cast<KeySym>(a.key)),
                                  True, CurrentTime);
                break;
            case ActionType::KeyUp:
                XTestFakeKeyEvent(dpy, XKeysymToKeycode(dpy, static_cast<KeySym>(a.key)),
                                  False, CurrentTime);
                break;
            case ActionType::Delay:
                break;
            }
            XFlush(dpy);
        }
        if (stopFlag_.load())
            break;
        // Small settle delay between loops.
        waitInterruptible(120);
    }
    XCloseDisplay(dpy);
    display_ = nullptr;
    running_.store(false);
    if (onFinished)
        onFinished();
}

bool X11Player::waitInterruptible(int ms)
{
    qint64 remaining = ms;
    qint64 last = QDateTime::currentMSecsSinceEpoch();
    while (remaining > 0) {
        if (stopFlag_.load())
            return false;
        if (paused_.load()) {
            QThread::msleep(20);
            last = QDateTime::currentMSecsSinceEpoch();
            continue;
        }
        QThread::msleep(static_cast<unsigned long>(qMin<qint64>(remaining, 8)));
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        remaining -= now - last;
        last = now;
    }
    return !stopFlag_.load();
}

void X11Player::pause()
{
    paused_.store(true);
}

void X11Player::resume()
{
    paused_.store(false);
}

void X11Player::stop()
{
    stopFlag_.store(true);
    if (thread_.joinable())
        thread_.join();
}

} // namespace ow
