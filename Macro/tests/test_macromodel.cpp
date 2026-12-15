// OpenWare Macro — unit tests for the macro document model.
// SPDX-License-Identifier: MIT
#include "macrodoc.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

using namespace ow;

class TestMacroModel : public QObject {
    Q_OBJECT

private slots:
    void emptyMacro()
    {
        MacroDoc doc;
        QCOMPARE(doc.isEmpty(), true);
        QCOMPARE(doc.durationMs(), qint64(0));
        // Empty macro serialises fine.
        QVERIFY(doc.toJson().contains("\"format\""));
    }

    void roundtrip()
    {
        MacroDoc doc;
        doc.name = QStringLiteral("test");
        MacroAction move;
        move.type = ActionType::MouseMove;
        move.t = 120;
        move.pos = QPointF(640, 480);
        doc.add(move);
        MacroAction down;
        down.type = ActionType::MouseDown;
        down.t = 150;
        down.pos = QPointF(640, 480);
        down.key = 1;
        doc.add(down);
        MacroAction keyUp;
        keyUp.type = ActionType::KeyUp;
        keyUp.t = 400;
        keyUp.key = 0x61; // 'a'
        keyUp.keyName = QStringLiteral("a");
        doc.add(keyUp);

        QByteArray json = doc.toJson();

        MacroDoc loaded;
        QVERIFY(loaded.fromJson(json));
        QCOMPARE(loaded.name, QStringLiteral("test"));
        QCOMPARE(loaded.actions.size(), 3);
        QCOMPARE(loaded.actions[0].type, ActionType::MouseMove);
        QCOMPARE(loaded.actions[0].pos, QPointF(640, 480));
        QCOMPARE(loaded.actions[1].key, quint32(1));
        QCOMPARE(loaded.actions[2].key, quint32(0x61));
        QCOMPARE(loaded.actions[2].keyName, QStringLiteral("a"));
        QCOMPARE(loaded.durationMs(), qint64(400));
    }

    void rejectGarbage()
    {
        MacroDoc doc;
        QString error;
        QVERIFY(!doc.fromJson(QByteArray("not json"), &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!doc.fromJson(QByteArray("{\"format\":\"something-else\"}"), &error));
        QVERIFY(!doc.fromJson(QByteArray("{\"format\":\"openware-macro\",\"actions\":"
                                         "[{\"type\":\"bogus\"}]}"),
                               &error));
    }

    void filePersistence()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.path() + QStringLiteral("/m.owmacro");

        MacroDoc doc;
        doc.name = QStringLiteral("persisted");
        MacroAction a;
        a.type = ActionType::KeyDown;
        a.t = 42;
        a.key = 0x1b;
        a.keyName = QStringLiteral("Escape");
        doc.add(a);
        QVERIFY(doc.saveToFile(path));

        MacroDoc loaded;
        QVERIFY(loaded.loadFromFile(path));
        QCOMPARE(loaded.name, QStringLiteral("persisted"));
        QCOMPARE(loaded.actions.size(), 1);
        QCOMPARE(loaded.actions[0].keyName, QStringLiteral("Escape"));
    }

    void speedScaling()
    {
        QList<MacroAction> in;
        for (qint64 t : { qint64(0), qint64(100), qint64(250), qint64(1000) }) {
            MacroAction a;
            a.type = ActionType::Delay;
            a.t = t;
            in.append(a);
        }
        // 2x: all delays halve.
        QList<MacroAction> fast = MacroDoc::scaled(in, 2.0);
        QCOMPARE(fast.size(), 4);
        QCOMPARE(fast[1].t, qint64(50));
        QCOMPARE(fast[2].t, qint64(125));
        QCOMPARE(fast[3].t, qint64(500));

        // 0.5x: delays double.
        QList<MacroAction> slow = MacroDoc::scaled(in, 0.5);
        QCOMPARE(slow[1].t, qint64(200));
        QCOMPARE(slow[3].t, qint64(2000));

        // Very high speed keeps >= 1 ms gaps (monotonic).
        QList<MacroAction> veryFast = MacroDoc::scaled(in, 1000.0);
        QVERIFY(veryFast[3].t > veryFast[2].t);
        QVERIFY(veryFast[2].t > veryFast[1].t);

        // Invalid speed falls back to 1.0.
        QList<MacroAction> normal = MacroDoc::scaled(in, 0.0);
        QCOMPARE(normal[3].t, qint64(1000));
    }
};

QTEST_MAIN(TestMacroModel)
#include "test_macromodel.moc"
