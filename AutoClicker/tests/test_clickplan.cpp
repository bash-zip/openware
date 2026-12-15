// OpenWare AutoClicker — unit tests for the click plan model.
// SPDX-License-Identifier: MIT
#include "clickplan.h"

#include <QtTest>

using namespace ow;

class TestClickPlan : public QObject {
    Q_OBJECT

private slots:
    void validDefaults()
    {
        ClickPlan plan;
        QString error;
        QVERIFY(plan.validate(&error));
        QCOMPARE(plan.eventsPerClick(), 2);
        QVERIFY(error.isEmpty());
    }

    void intervalBounds()
    {
        ClickPlan plan;
        plan.intervalMs = 0;
        QString error;
        QVERIFY(!plan.validate(&error));
        QVERIFY(!error.isEmpty());
        plan.intervalMs = 3'600'000;
        error.clear();
        QVERIFY(plan.validate(&error));
        QVERIFY(error.isEmpty());
        plan.intervalMs = -5;
        QVERIFY(!plan.validate());
    }

    void buttonBounds()
    {
        ClickPlan plan;
        plan.button = 0;
        QVERIFY(!plan.validate());
        plan.button = 4; // wheel buttons are not offered by the UI
        QVERIFY(!plan.validate());
        plan.button = 3;
        QVERIFY(plan.validate());
    }

    void doubleClickEventCount()
    {
        ClickPlan plan;
        plan.doubleClick = false;
        QCOMPARE(plan.eventsPerClick(), 2);
        plan.doubleClick = true;
        QCOMPARE(plan.eventsPerClick(), 4);
        plan.doubleGapMs = 0;
        QVERIFY(!plan.validate());
        plan.doubleGapMs = 60;
        QVERIFY(plan.validate());
    }

    void repeatCount()
    {
        ClickPlan plan;
        plan.repeatCount = 0; // infinite
        QVERIFY(plan.validate());
        plan.repeatCount = 100;
        QVERIFY(plan.validate());
        plan.repeatCount = -1;
        QVERIFY(!plan.validate());
    }

    void fixedPointValidation()
    {
        ClickPlan plan;
        plan.location = ClickLocation::FixedPoint;
        plan.fixedX = 100;
        plan.fixedY = 200;
        QVERIFY(plan.validate());
        plan.fixedX = -1;
        QVERIFY(!plan.validate());

        // FollowMouse ignores the fixed coordinates.
        plan.location = ClickLocation::FollowMouse;
        QVERIFY(plan.validate());
    }
};

QTEST_MAIN(TestClickPlan)
#include "test_clickplan.moc"
