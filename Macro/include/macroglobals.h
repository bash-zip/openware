// OpenWare Macro — small shared helpers.
// SPDX-License-Identifier: MIT
#pragma once

#include <QString>

namespace ow {

// Human readable name of a mouse button (1..5).
inline QString mouseButtonName(quint32 button)
{
    switch (button) {
    case 1: return QStringLiteral("Left");
    case 2: return QStringLiteral("Middle");
    case 3: return QStringLiteral("Right");
    case 4: return QStringLiteral("Wheel Up");
    case 5: return QStringLiteral("Wheel Down");
    default: return QStringLiteral("Button %1").arg(button);
    }
}

// Default save location for macros: ~/.local/share/OpenWare/Macro
QString defaultMacroDirectory();

} // namespace ow
