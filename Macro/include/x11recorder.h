// OpenWare Macro — X11 input recorder (XRecord extension).
// SPDX-License-Identifier: MIT
#pragma once

#include "macrodoc.h"

#include <atomic>
#include <functional>
#include <thread>

namespace ow {

// Captures mouse and keyboard events on the given X display using the X
// RECORD extension. Callbacks are invoked from the recording thread.
class X11Recorder {
public:
    using EventCallback = std::function<void(const MacroAction &)>;


    explicit X11Recorder(const QString &displayName = QString());
    ~X11Recorder();

    bool start(const EventCallback &onEvent, QString *error = nullptr);
    void stop(); // joins the thread; safe to call multiple times
    bool isRunning() const { return running_.load(); }
    bool isStopFlagSet() const { return stopFlag_.load(); }
    void handleRecordData(const unsigned char *data, unsigned long len);
    qint64 startTimestampMs() const { return startMs_; }

private:
    void run(QString *errorOut);

    QString displayName_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> stopFlag_{false};
    EventCallback callback_;
    qint64 startMs_ = 0;
    // Recording-thread context pointers (X11 data, kept opaque here)
    void *ctx_ = nullptr;
};

} // namespace ow
