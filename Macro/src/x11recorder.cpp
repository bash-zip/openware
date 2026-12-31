// OpenWare Macro — X11 input recorder implementation.
// SPDX-License-Identifier: MIT
#include "x11recorder.h"

#include <QDateTime>
#include <QMutex>
#include <QMutexLocker>

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/record.h>

#include <cstring>
#include <vector>

namespace ow {

namespace {

// XRecordInterceptProc trampoline: adapts the C callback to our member.
void recordTrampoline(XPointer closure, XRecordInterceptData *recorded)
{
    auto *self = reinterpret_cast<X11Recorder *>(closure);
    if (!recorded)
        return;
    if (!self->isStopFlagSet()) {
        self->handleRecordData(static_cast<const unsigned char *>(recorded->data),
                               recorded->data_len * 4); // data_len is in 4-byte units
    }
    XRecordFreeData(recorded);
}

// X event wire-format helpers (X events are transmitted big-endian).
quint16 readBE16(const unsigned char *b) { return static_cast<quint16>((b[0] << 8) | b[1]); }

} // namespace

struct RecorderContext {
    Display *controlDpy = nullptr;   // control connection (create/disable/free)
    XRecordContext context = 0;
    Display *enableDpy = nullptr;    // connection used by XRecordEnableContext
    KeyCode minKeycode = 0;
    KeyCode maxKeycode = 0;
    int keysymsPerKeycode = 0;
    KeySym *keymap = nullptr;
    // keymap lookup needs its own connection to be safe from callbacks
    QMutex mutex;
};

X11Recorder::X11Recorder(const QString &displayName)
    : displayName_(displayName)
{
    ctx_ = new RecorderContext;
}

X11Recorder::~X11Recorder()
{
    stop();
    delete static_cast<RecorderContext *>(ctx_);
}

bool X11Recorder::start(const EventCallback &onEvent, QString *error)
{
    if (running_.load())
        return true;
    stopFlag_.store(false);
    callback_ = onEvent;
    startMs_ = QDateTime::currentMSecsSinceEpoch();

    auto *c = static_cast<RecorderContext *>(ctx_);
    running_.store(true);

    Display *dpy = XOpenDisplay(displayName_.isEmpty() ? nullptr
                                                       : displayName_.toUtf8().constData());
    if (!dpy) {
        if (error) *error = QObject::tr("Cannot open X display. Is an X server (or XWayland) running?");
        running_.store(false);
        return false;
    }
    int major, minor;
    if (!XRecordQueryVersion(dpy, &major, &minor)) {
        if (error) *error = QObject::tr("X RECORD extension is not available on this display.");
        XCloseDisplay(dpy);
        running_.store(false);
        return false;
    }
    XRecordRange *range = XRecordAllocRange();
    if (!range) {
        XCloseDisplay(dpy);
        running_.store(false);
        return false;
    }
    // Both ranges must be set: device_events selects which core events the
    // server records, delivered_events which ones are delivered to us.
    // Setting only delivered_events records nothing on many X servers.
    range->device_events.first = 2;    // KeyPress
    range->device_events.last = 6;     // MotionNotify
    range->delivered_events.first = 2; // KeyPress
    range->delivered_events.last = 6;  // MotionNotify
    XRecordClientSpec client = XRecordAllClients;
    c->context = XRecordCreateContext(dpy, 0, &client, 1, &range, 1);
    XFree(range);
    if (!c->context) {
        if (error) *error = QObject::tr("Failed to create X RECORD context.");
        XCloseDisplay(dpy);
        running_.store(false);
        return false;
    }
    // Make sure the server has actually created the context before another
    // connection tries to enable it, otherwise XRecordEnableContext fails
    // with XRecordBadContext (create is not a round trip on its own).
    XSync(dpy, False);
    c->controlDpy = dpy;

    // Preload keymap for keycode -> keysym translation (separate connection so
    // Xlib calls here never interleave with record callbacks).
    Display *kdpy = XOpenDisplay(displayName_.isEmpty() ? nullptr
                                                        : displayName_.toUtf8().constData());
    if (kdpy) {
        int minKey = 0, maxKey = 0;
        XDisplayKeycodes(kdpy, &minKey, &maxKey);
        c->minKeycode = static_cast<KeyCode>(minKey);
        c->maxKeycode = static_cast<KeyCode>(maxKey);
        c->keysymsPerKeycode = 0;
        c->keymap = XGetKeyboardMapping(kdpy, c->minKeycode,
                                        c->maxKeycode - c->minKeycode + 1,
                                        &c->keysymsPerKeycode);
        XCloseDisplay(kdpy);
    }

    thread_ = std::thread([this, c]() { run(nullptr); });
    return true;
}

void X11Recorder::run(QString *errorOut)
{
    Q_UNUSED(errorOut);
    auto *c = static_cast<RecorderContext *>(ctx_);
    Display *enableDpy = XOpenDisplay(displayName_.isEmpty() ? nullptr
                                                             : displayName_.toUtf8().constData());
    if (!enableDpy) {
        running_.store(false);
        return;
    }
    // An X error on this connection (e.g. a raced context teardown) must not
    // abort the whole process; swallow errors while the recorder lives.
    XSetErrorHandler([](Display *, XErrorEvent *) -> int { return 0; });
    c->enableDpy = enableDpy;
    // Blocks, dispatching callbacks, until the context is disabled.
    XRecordEnableContext(enableDpy, c->context, &recordTrampoline,
                         reinterpret_cast<XPointer>(this));
    XCloseDisplay(enableDpy);
    c->enableDpy = nullptr;
    running_.store(false);
}
// XRecordInterceptProc trampoline is defined in the anonymous namespace above.

void X11Recorder::handleRecordData(const unsigned char *data, unsigned long len)
{
    auto *c = static_cast<RecorderContext *>(ctx_);
    const qint64 now = QDateTime::currentMSecsSinceEpoch() - startMs_;
    // Data is a sequence of 32-byte X event wire records.
    for (unsigned long off = 0; off + 32 <= len; off += 32) {
        const unsigned char *e = data + off;
        const unsigned char type = e[0];
        const unsigned char detail = e[1];
        MacroAction a;
        a.t = now;
        switch (type) {
        case KeyPress:
        case KeyRelease: {
            if (detail < c->minKeycode || detail > c->maxKeycode || !c->keymap)
                continue;
            const int idx = (detail - c->minKeycode) * c->keysymsPerKeycode;
            const KeySym ks = c->keymap[idx]; // column 0, no modifiers
            if (ks == NoSymbol)
                continue;
            a.type = type == KeyPress ? ActionType::KeyDown : ActionType::KeyUp;
            a.key = static_cast<quint32>(ks);
            const char *name = XKeysymToString(ks);
            a.keyName = name ? QString::fromLatin1(name) : QString::number(ks);
            break;
        }
        case ButtonPress:
        case ButtonRelease:
            a.type = type == ButtonPress ? ActionType::MouseDown : ActionType::MouseUp;
            a.key = detail;
            a.pos = QPointF(readBE16(e + 24), readBE16(e + 26)); // rootX/rootY
            break;
        case MotionNotify:
            a.type = ActionType::MouseMove;
            a.pos = QPointF(readBE16(e + 24), readBE16(e + 26));
            break;
        default:
            continue;
        }
        if (callback_)
            callback_(a);
    }
}

void X11Recorder::stop()
{
    if (!running_.load() && !thread_.joinable())
        return;
    stopFlag_.store(true);
    auto *c = static_cast<RecorderContext *>(ctx_);
    if (c->controlDpy && c->context) {
        QMutexLocker lock(&c->mutex);
        XRecordDisableContext(c->controlDpy, c->context);
        XFlush(c->controlDpy);
    }
    if (thread_.joinable())
        thread_.join();
    if (c->context) {
        XRecordFreeContext(c->controlDpy, c->context);
        c->context = 0;
    }
    if (c->keymap) {
        XFree(c->keymap);
        c->keymap = nullptr;
    }
    if (c->controlDpy) {
        XCloseDisplay(c->controlDpy);
        c->controlDpy = nullptr;
    }
}

} // namespace ow
