// OpenWare AutoClicker — click plan model implementation.
// SPDX-License-Identifier: MIT
#include "clickplan.h"

#include <QObject>

namespace ow {

bool ClickPlan::validate(QString *error) const
{
    if (intervalMs < 1) {
        if (error) *error = QObject::tr("Interval must be at least 1 ms.");
        return false;
    }
    if (button < 1 || button > 3) {
        if (error) *error = QObject::tr("Unsupported mouse button.");
        return false;
    }
    if (repeatCount < 0) {
        if (error) *error = QObject::tr("Repeat count cannot be negative.");
        return false;
    }
    if (doubleGapMs < 1) {
        if (error) *error = QObject::tr("Double-click gap must be at least 1 ms.");
        return false;
    }
    if (location == ClickLocation::FixedPoint && (fixedX < 0 || fixedY < 0)) {
        if (error) *error = QObject::tr("Invalid click position.");
        return false;
    }
    return true;
}

} // namespace ow
