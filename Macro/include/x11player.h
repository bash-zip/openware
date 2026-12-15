// OpenWare Macro — X11 input replay (XTest extension).
// SPDX-License-Identifier: MIT
#pragma once

#include "macrodoc.h"

#include <atomic>
#include <thread>

namespace ow {

// Replays a macro through the X11 XTest extension. Supports speed scaling,
// loop count (0 = infinite), pause/resume and cancellation.
class X11Player {
public:
    explicit X11Player(const QString &displayName = QString());
    ~X11Player();

    bool start(QList<MacroAction> actions, double speed, int loops,
               QString *error = nullptr);
    void pause();
    void resume();
    void stop(); // joins the thread; safe to call multiple times

    bool isRunning() const { return running_.load(); }
    bool isPaused() const { return paused_.load(); }
    int currentLoop() const { return loop_.load(); }
    int totalLoops() const { return loops_; }

    // Set by the owner to be notified on normal completion.
    std::function<void()> onFinished;

private:
    void run();
    bool waitInterruptible(int ms); // sleeps while honouring pause/stop

    QString displayName_;
    QList<MacroAction> actions_;
    double speed_ = 1.0;
    int loops_ = 1;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> paused_{false};
    std::atomic<bool> stopFlag_{false};
    std::atomic<int> loop_{0};
    void *display_ = nullptr; // XDisplay*, kept opaque
};

} // namespace ow
