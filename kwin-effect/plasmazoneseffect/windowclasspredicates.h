// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QLatin1String>
#include <QString>
#include <QStringView>

/// Pure window-class predicates for PlasmaZones' own overlay surfaces and the
/// standalone Mullion layout editor. Kept header-only so unit tests can verify
/// them without linking KWin (same pattern as snapholddecisions.h).
namespace PlasmaZones::WindowClassPredicates {

/// Matches the daemon overlay ("plasmazonesd") and the standalone Mullion
/// layout editor ("mullion" or "org.phosphor_works.Mullion" as a whitespace-
/// delimited windowClass token).
///
/// The settings app is deliberately excluded because it is a normal user window
/// that the snap and tile pipelines manage.
[[nodiscard]] inline bool isOwnOverlayClass(const QString& windowClass)
{
    if (windowClass.contains(QLatin1String("plasmazonesd"), Qt::CaseInsensitive)) {
        return true;
    }
    const QStringView view(windowClass);
    qsizetype pos = 0;
    const qsizetype len = view.size();
    while (pos < len) {
        while (pos < len && view.at(pos).isSpace()) {
            ++pos;
        }
        const qsizetype start = pos;
        while (pos < len && !view.at(pos).isSpace()) {
            ++pos;
        }
        if (pos > start) {
            const QStringView token = view.sliced(start, pos - start);
            if (token.compare(QLatin1String("mullion"), Qt::CaseInsensitive) == 0
                || token.compare(QLatin1String("org.phosphor_works.Mullion"), Qt::CaseInsensitive) == 0) {
                return true;
            }
        }
    }
    return false;
}

/// Matches only the daemon's non-interactive passthrough overlay surface
/// ("plasmazonesd"). Mullion is excluded because it is an interactive toplevel
/// that focus-follows-mouse must treat as an occluder.
[[nodiscard]] inline bool isOwnPassthroughOverlayClass(const QString& windowClass)
{
    return windowClass.contains(QLatin1String("plasmazonesd"), Qt::CaseInsensitive);
}

} // namespace PlasmaZones::WindowClassPredicates
