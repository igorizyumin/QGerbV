// Qt6 frontend for gerbv
// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.

/** \file Units.h
    \brief Display unit handling, replacing the old screen.unit /
    COORD2MILS / COORD2MMS machinery from callbacks.c. */

#ifndef UNITS_H
#define UNITS_H

#include <QString>

enum class DisplayUnit { Mils, Mm, Inches };

/// Display-unit value per board inch (mils: 1000, mm: 25.4).
inline double unitsPerInch(DisplayUnit unit)
{
    switch (unit) {
    case DisplayUnit::Mils:
        return 1000.0;
    case DisplayUnit::Mm:
        return 25.4;
    case DisplayUnit::Inches:
        return 1.0;
    }
    return 1.0;
}

inline double toDisplay(double inches, DisplayUnit unit)
{
    return inches * unitsPerInch(unit);
}

inline double fromDisplay(double value, DisplayUnit unit)
{
    return value / unitsPerInch(unit);
}

/// Coordinate string for the status bar, same formats as the old GTK app:
/// mils "%8.2f %8.2f", mm "%8.3f %8.3f", inches "%4.5f %4.5f".
inline QString formatCoords(double xInches, double yInches, DisplayUnit unit)
{
    switch (unit) {
    case DisplayUnit::Mils:
        return QString(QStringLiteral("%8.2f %8.2f"))
            .arg(toDisplay(xInches, unit), 0, 'f', 2)
            .arg(toDisplay(yInches, unit), 0, 'f', 2);
    case DisplayUnit::Mm:
        return QString(QStringLiteral("%8.3f %8.3f"))
            .arg(toDisplay(xInches, unit), 0, 'f', 3)
            .arg(toDisplay(yInches, unit), 0, 'f', 3);
    case DisplayUnit::Inches:
        return QString(QStringLiteral("%4.5f %4.5f"))
            .arg(xInches, 0, 'f', 5)
            .arg(yInches, 0, 'f', 5);
    }
    return QString();
}

inline QString unitName(DisplayUnit unit)
{
    switch (unit) {
    case DisplayUnit::Mils:
        return QStringLiteral("mil");
    case DisplayUnit::Mm:
        return QStringLiteral("mm");
    case DisplayUnit::Inches:
        return QStringLiteral("in");
    }
    return QString();
}

#endif // UNITS_H