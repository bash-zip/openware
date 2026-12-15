// OpenWare Macro — global hotkeys via XGrabKey on X11.
// SPDX-License-Identifier: MIT
#pragma once

#include <QString>
#include <QList>

#include <atomic>
#include <thread>
#include <functional>

namespace ow {

struct HotkeySpec {
    QString keysymName; // e.g. "F8", "F9"
    quint32 keysym = 0;
    quint32 modifiers = 0; // X modifier mask (e.g. Control|Alt)
};

// Polls an X display for key events on grabbed hotkeys using XGrabKey +
// a passive grab on the root window. Runs a background thread that checks
// for presses; callbacks run on the hotkey thread.
class X11Hotkeys {
public:
    using Callback = std::function<void(const QString &id)>;

    // id is an arbitrary string ("record", "play") passed to the callback.
    bool setHotkeys(const QList<QPair<QString, HotkeySpec>> &hotkeys, QString *error = nullptr);
    void stop();
    bool isActive() const { return active_.load(); }

    // Public: set before setHotkeys(); invoked from the hotkey thread.
    std::function<void(const QString &id)> hotkeyCallback;

    // Parses strings like "Ctrl+Alt+F9", "F8", "Ctrl+F2" into a HotkeySpec.
    static bool parse(const QString &text, HotkeySpec *out, QString *error = nullptr);

private:
    void run();
    struct Grab {
        QString id;
        HotkeySpec spec;
    };
    QList<Grab> grabs_;
    Callback callback_;
    std::thread thread_;
    std::atomic<bool> active_{false};
    std::atomic<bool> stopFlag_{false};
    void *display_ = nullptr;
};

} // namespace ow
