// OpenWare AutoClicker — X11 clicker thread implementation (XTest).
// SPDX-License-Identifier: MIT
#include "x11clicker.h"

#include <QDateTime>
#include <QThread>

#include <X11/Xlib.h>
#include <X11/extensions/XTest.h>

namespace ow {

X11Clicker::X11Clicker(const QString &displayName)
    : displayName_(displayName)
{
}

X11Clicker::~X11Clicker()
{
    stop();
}

bool X11Clicker::start(const ClickPlan &plan, QString *error)
{
    if (running_.load())
        return true;
    QString why;
    if (!plan.validate(&why)) {
        if (error) *error = why;
        return false;
    }

    Display *dpy = XOpenDisplay(displayName_.isEmpty() ? nullptr
                                                       : displayName_.toUtf8().constData());
    if (!dpy) {
        if (error) *error = QObject::tr("Cannot open X display. Autoclicking requires X11 (or XWayland).");
        return false;
    }
    int major, minor;
    if (!XTestQueryExtension(dpy, &major, &minor, &major, &minor)) {
        if (error) *error = QObject::tr("X TEST extension is not available on this display.");
        XCloseDisplay(dpy);
        return false;
    }

    plan_ = plan;
    display_ = dpy;
    stopFlag_.store(false);
    clicks_.store(0);
    running_.store(true);
    thread_ = std::thread([this]() { run(); });
    return true;
}

void X11Clicker::doClick(void *displayPtr)
{
    auto *dpy = static_cast<Display *>(displayPtr);
    int px = plan_.fixedX;
    int py = plan_.fixedY;
    if (plan_.location == ClickLocation::FollowMouse) {
        Window root, child;
        int rx, ry, wx, wy;
        unsigned int mask;
        if (!XQueryPointer(dpy, DefaultRootWindow(dpy), &root, &child,
                           &rx, &ry, &wx, &wy, &mask))
            return; // pointer not on this screen
        px = rx;
        py = ry;
    }
    // Safety: never click inside our own window, otherwise the clicker
    // presses its own Start/Stop button and can never be stopped.
    {
        std::lock_guard<std::mutex> lock(ownRectMutex_);
        if (ownRect_.isValid() && ownRect_.contains(px, py))
            return;
    }
    if (plan_.location == ClickLocation::FixedPoint) {
        // Fixed point: move the pointer there first; XTest buttons land at
        // the current pointer position.
        XTestFakeMotionEvent(dpy, -1, plan_.fixedX, plan_.fixedY, CurrentTime);
        XFlush(dpy);
    }

    const unsigned int btn = static_cast<unsigned int>(plan_.button);
    const auto press = [dpy, btn](bool down) {
        XTestFakeButtonEvent(dpy, btn, down ? True : False, CurrentTime);
        XFlush(dpy);
    };

    press(true);
    press(false);
    if (plan_.doubleClick) {
        // Short gap so the target sees a genuine double click.
        if (!waitInterruptible(static_cast<int>(plan_.doubleGapMs)))
            return;
        press(true);
        press(false);
    }
    clicks_.store(clicks_.load() + 1);
}

void X11Clicker::run()
{
    auto *dpy = static_cast<Display *>(display_);
    for (long n = 0; plan_.repeatCount == 0 || n < plan_.repeatCount; ++n) {
        if (stopFlag_.load())
            break;
        if (!waitInterruptible(plan_.intervalMs))
            break;
        if (stopFlag_.load())
            break;
        doClick(dpy);
    }
    XCloseDisplay(dpy);
    display_ = nullptr;
    running_.store(false);
    if (onFinished)
        onFinished();
}

bool X11Clicker::waitInterruptible(int ms)
{
    const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + ms;
    while (QDateTime::currentMSecsSinceEpoch() < deadline) {
        if (stopFlag_.load())
            return false;
        QThread::msleep(5);
    }
    return !stopFlag_.load();
}

void X11Clicker::stop()
{
    stopFlag_.store(true);
    if (thread_.joinable())
        thread_.join();
}

} // namespace ow
