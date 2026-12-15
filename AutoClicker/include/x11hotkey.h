// OpenWare AutoClicker — global hotkey via XGrabKey on X11.
// SPDX-License-Identifier: MIT
#pragma once

#include <QString>

#include <atomic>
#include <functional>
#include <thread>

namespace ow {

struct HotkeySpec {
    QString keysymName;
    quint32 keysym = 0;
    quint32 modifiers = 0; // X modifier mask
};

// Single global hotkey (start/stop toggle). Runs a polling thread on its
// own display connection; the callback fires from that thread.
class X11Hotkey {
public:
    ~X11Hotkey();

    bool setKey(const QString &text, QString *error = nullptr);
    void stop();
    bool isActive() const { return active_.load(); }

    std::function<void()> onPress;

    static bool parse(const QString &text, HotkeySpec *out, QString *error = nullptr);

private:
    void run();

    HotkeySpec spec_;
    std::thread thread_;
    std::atomic<bool> active_{false};
    std::atomic<bool> stopFlag_{false};
    void *display_ = nullptr;
};

} // namespace ow
