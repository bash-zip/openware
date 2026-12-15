// OpenWare Macro — macro document model implementation.
// SPDX-License-Identifier: MIT
#include "macrodoc.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStandardPaths>

#include "macroglobals.h"

namespace ow {

qint64 MacroDoc::durationMs() const
{
    if (actions.isEmpty())
        return 0;
    return actions.last().t;
}

void MacroDoc::add(const MacroAction &a)
{
    actions.append(a);
}

void MacroDoc::removeAt(int index)
{
    if (index >= 0 && index < actions.size())
        actions.removeAt(index);
}

void MacroDoc::clear()
{
    actions.clear();
}

QList<MacroAction> MacroDoc::scaled(const QList<MacroAction> &in, double speed)
{
    QList<MacroAction> out;
    if (speed <= 0.0)
        speed = 1.0;
    qint64 prevOriginal = 0;
    qint64 prevScaled = 0;
    for (const MacroAction &a : in) {
        MacroAction s = a;
        if (prevScaled == 0 && s.t <= 0) {
            s.t = 0;
        } else {
            qint64 gap = s.t - prevOriginal;
            gap = qRound64(gap / speed);
            if (gap < 1)
                gap = 1;
            s.t = prevScaled + gap;
        }
        prevOriginal = a.t;
        prevScaled = s.t;
        out.append(s);
    }
    return out;
}

QJsonObject MacroDoc::toJsonValue() const
{
    QJsonObject root;
    root.insert(QStringLiteral("format"), QStringLiteral("openware-macro"));
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("name"), name);
    QJsonArray arr;
    for (const MacroAction &a : actions) {
        QJsonObject o;
        switch (a.type) {
        case ActionType::Delay: o.insert(QStringLiteral("type"), QStringLiteral("delay")); break;
        case ActionType::MouseMove: o.insert(QStringLiteral("type"), QStringLiteral("mousemove")); break;
        case ActionType::MouseDown: o.insert(QStringLiteral("type"), QStringLiteral("mousedown")); break;
        case ActionType::MouseUp: o.insert(QStringLiteral("type"), QStringLiteral("mouseup")); break;
        case ActionType::KeyDown: o.insert(QStringLiteral("type"), QStringLiteral("keydown")); break;
        case ActionType::KeyUp: o.insert(QStringLiteral("type"), QStringLiteral("keyup")); break;
        }
        o.insert(QStringLiteral("t"), static_cast<double>(a.t));
        if (a.type == ActionType::MouseMove || a.type == ActionType::MouseDown
            || a.type == ActionType::MouseUp) {
            o.insert(QStringLiteral("x"), a.pos.x());
            o.insert(QStringLiteral("y"), a.pos.y());
            if (a.type != ActionType::MouseMove)
                o.insert(QStringLiteral("button"), static_cast<double>(a.key));
        }
        if (a.type == ActionType::KeyDown || a.type == ActionType::KeyUp) {
            o.insert(QStringLiteral("key"), static_cast<double>(a.key));
            o.insert(QStringLiteral("keyName"), a.keyName);
        }
        arr.append(o);
    }
    root.insert(QStringLiteral("actions"), arr);
    return root;
}

bool MacroDoc::fromJsonValue(const QJsonObject &obj, QString *error)
{
    if (obj.value(QStringLiteral("format")).toString() != QStringLiteral("openware-macro")) {
        if (error) *error = QObject::tr("Not an OpenWare Macro file.");
        return false;
    }
    name = obj.value(QStringLiteral("name")).toString();
    actions.clear();
    const QJsonArray arr = obj.value(QStringLiteral("actions")).toArray();
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        MacroAction a;
        const QString type = o.value(QStringLiteral("type")).toString();
        if (type == QLatin1String("delay")) a.type = ActionType::Delay;
        else if (type == QLatin1String("mousemove")) a.type = ActionType::MouseMove;
        else if (type == QLatin1String("mousedown")) a.type = ActionType::MouseDown;
        else if (type == QLatin1String("mouseup")) a.type = ActionType::MouseUp;
        else if (type == QLatin1String("keydown")) a.type = ActionType::KeyDown;
        else if (type == QLatin1String("keyup")) a.type = ActionType::KeyUp;
        else {
            if (error) *error = QObject::tr("Unknown action type: %1").arg(type);
            return false;
        }
        a.t = static_cast<qint64>(o.value(QStringLiteral("t")).toDouble(0));
        a.pos = QPointF(o.value(QStringLiteral("x")).toDouble(),
                        o.value(QStringLiteral("y")).toDouble());
        a.key = static_cast<quint32>(o.value(QStringLiteral("key")).toDouble(0));
        if (a.type == ActionType::MouseDown || a.type == ActionType::MouseUp)
            a.key = static_cast<quint32>(o.value(QStringLiteral("button")).toDouble(0));
        a.keyName = o.value(QStringLiteral("keyName")).toString();
        actions.append(a);
    }
    return true;
}

QByteArray MacroDoc::toJson() const
{
    return QJsonDocument(toJsonValue()).toJson(QJsonDocument::Indented);
}

bool MacroDoc::fromJson(const QByteArray &data, QString *error)
{
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        if (error) *error = QObject::tr("JSON error: %1").arg(parseError.errorString());
        return false;
    }
    return fromJsonValue(doc.object(), error);
}

bool MacroDoc::saveToFile(const QString &path, QString *error) const
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (error) *error = QObject::tr("Cannot open %1 for writing: %2")
                                 .arg(path, file.errorString());
        return false;
    }
    file.write(toJson());
    return true;
}

bool MacroDoc::loadFromFile(const QString &path, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (error) *error = QObject::tr("Cannot open %1: %2").arg(path, file.errorString());
        return false;
    }
    return fromJson(file.readAll(), error);
}

QString MacroDoc::actionDescription(const MacroAction &a)
{
    switch (a.type) {
    case ActionType::Delay:
        return QObject::tr("Wait %1 ms").arg(a.t);
    case ActionType::MouseMove:
        return QObject::tr("Move mouse to (%1, %2)")
            .arg(qRound(a.pos.x())).arg(qRound(a.pos.y()));
    case ActionType::MouseDown:
        return QObject::tr("Press %1 button at (%2, %3)")
            .arg(mouseButtonName(a.key)).arg(qRound(a.pos.x())).arg(qRound(a.pos.y()));
    case ActionType::MouseUp:
        return QObject::tr("Release %1 button")
            .arg(mouseButtonName(a.key));
    case ActionType::KeyDown:
        return QObject::tr("Press key %1").arg(a.keyName.isEmpty()
            ? QString::number(a.key) : a.keyName);
    case ActionType::KeyUp:
        return QObject::tr("Release key %1").arg(a.keyName.isEmpty()
            ? QString::number(a.key) : a.keyName);
    }
    return QString();
}

QString defaultMacroDirectory()
{
    const QString base = QStandardPaths::writableLocation(
        QStandardPaths::GenericDataLocation);
    const QString dir = base + QStringLiteral("/OpenWare/Macro");
    QDir().mkpath(dir);
    return dir;
}

} // namespace ow
