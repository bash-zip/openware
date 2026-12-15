// OpenWare Macro — macro document model.
// SPDX-License-Identifier: MIT
#pragma once

#include <QString>
#include <QList>
#include <QPointF>
#include <QJsonObject>

namespace ow {

enum class ActionType {
    Delay,
    MouseMove,
    MouseDown,
    MouseUp,
    KeyDown,
    KeyUp,
};

// A single recorded action. `t` is the timestamp in milliseconds relative to
// the start of the recording; `key` holds the X11 keysym for keyboard actions
// and the button number (1..5) for mouse button actions.
struct MacroAction {
    ActionType type = ActionType::Delay;
    qint64 t = 0;          // ms, relative to recording start
    QPointF pos;           // mouse position, if a mouse action
    quint32 key = 0;       // keysym or mouse button number
    QString keyName;       // human readable key name, for display
};

class MacroDoc {
public:
    QString name;
    QList<MacroAction> actions;

    qint64 durationMs() const;
    void add(const MacroAction &a);
    void removeAt(int index);
    void clear();
    bool isEmpty() const { return actions.isEmpty(); }

    // Speed helpers -------------------------------------------------------
    // Returns the actions rescaled to run at the given speed factor
    // (1.0 = realtime, 2.0 = twice as fast, 0.5 = half speed). Delays are
    // clamped at >= 1 ms so that ultra-high speeds stay monotonic.
    static QList<MacroAction> scaled(const QList<MacroAction> &in, double speed);

    // Persistence ---------------------------------------------------------
    bool saveToFile(const QString &path, QString *error = nullptr) const;
    bool loadFromFile(const QString &path, QString *error = nullptr);

    QByteArray toJson() const;
    bool fromJson(const QByteArray &data, QString *error = nullptr);

    QJsonObject toJsonValue() const;
    bool fromJsonValue(const QJsonObject &obj, QString *error = nullptr);

    static QString actionDescription(const MacroAction &a);
};

} // namespace ow
