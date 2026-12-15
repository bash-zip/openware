// OpenWare AutoClicker — click plan model.
// SPDX-License-Identifier: MIT
#pragma once

#include <QList>
#include <QString>

namespace ow {

// Where the clicks land.
enum class ClickLocation {
    FollowMouse, // click at the current pointer position every time
    FixedPoint,  // click at a fixed screen coordinate
};

// The model behind the clicker thread: a pure description of what one
// click means, kept free of X11 so it can be unit-tested.
struct ClickPlan {
    int intervalMs = 1000;         // delay between clicks
    int button = 1;                // 1 left, 2 middle, 3 right
    bool doubleClick = false;
    ClickLocation location = ClickLocation::FollowMouse;
    int fixedX = 0;
    int fixedY = 0;
    long repeatCount = 0;          // 0 = infinite
    long doubleGapMs = 60;         // delay between the two presses of a double click

    // Validate and normalise; returns false with a reason when unusable.
    bool validate(QString *error = nullptr) const;

    // Number of physical button events for one click (2 = single, 4 = double).
    int eventsPerClick() const { return doubleClick ? 4 : 2; }
};

} // namespace ow
