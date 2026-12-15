// OpenWare Macro — unit tests for hotkey parsing.
// SPDX-License-Identifier: MIT
#include "x11hotkeys.h"

#include <QtTest>

using namespace ow;

class TestHotkeyParse : public QObject {
    Q_OBJECT

private slots:
    void simpleKey()
    {
        HotkeySpec spec;
        QString error;
        QVERIFY(X11Hotkeys::parse(QStringLiteral("F8"), &spec, &error));
        QCOMPARE(spec.modifiers, 0u);
        QVERIFY(spec.keysym != 0);
        QVERIFY(error.isEmpty());
    }

    void withModifiers()
    {
        HotkeySpec spec;
        QVERIFY(X11Hotkeys::parse(QStringLiteral("Ctrl+Alt+F9"), &spec));
        QVERIFY(spec.keysym != 0);
        QVERIFY(spec.keysymName == QStringLiteral("Ctrl+Alt+F9"));
    }

    void unknownKeyRejected()
    {
        HotkeySpec spec;
        QString error;
        QVERIFY(!X11Hotkeys::parse(QStringLiteral("Ctrl+NotARealKey123"), &spec, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!X11Hotkeys::parse(QString(), &spec, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!X11Hotkeys::parse(QStringLiteral("Ctrl+Bogus"), &spec, &error));
    }
};

QTEST_MAIN(TestHotkeyParse)
#include "test_hotkeyparse.moc"
