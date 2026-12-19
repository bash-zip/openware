// OpenWare AutoClicker — X11 clicker thread (XTest).
// SPDX-License-Identifier: MIT
#pragma once

#include "clickplan.h"

#include <QRect>

#include <atomic>
#include <mutex>
#include <thread>

namespace ow {

// Executes a ClickPlan repeatedly through the X11 XTest extension.
// Supports stop and a hard safety cap on total clicks.
class X11Clicker {
public:
    explicit X11Clicker(const QString &displayName = QString());
    ~X11Clicker();

    bool start(const ClickPlan &plan, QString *error = nullptr);
    void stop(); // joins the thread; safe to call multiple times

    bool isRunning() const { return running_.load(); }
    long clicksSent() const { return clicks_.load(); }

    // While set (non-null), clicks whose pointer position falls inside the
    // rectangle are skipped. Used to keep the clicker from clicking its own
    // Stop button. Thread-safe; may be updated while running.
    void setOwnWindowRect(const QRect &rect)
    {
        std::lock_guard<std::mutex> lock(ownRectMutex_);
        ownRect_ = rect;
    }

    // Set by the owner; invoked from the clicker thread on natural completion.
    std::function<void()> onFinished;

private:
    void run();
    bool waitInterruptible(int ms);
    void doClick(void *dpy); // XDisplay*

    ClickPlan plan_;
    QString displayName_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> stopFlag_{false};
    std::atomic<long> clicks_{0};
    void *display_ = nullptr;
    std::mutex ownRectMutex_;
    QRect ownRect_;
};

} // namespace ow
