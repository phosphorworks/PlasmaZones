// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "windowgeometry.h"

#include <PhosphorEngineRuntime/ConfigDefaults.h>

#include "common/engineruntimenamespace.h"

#include <QGuiApplication>
#include <QPoint>
#include <QRect>
#include <QScreen>
#include <QSettings>

namespace PlasmaZones {

WindowGeometry::WindowGeometry(QObject* parent)
    : QObject(parent)
{
}

QVariantMap WindowGeometry::load()
{
    QSettings settings;
    settings.beginGroup(ConfigDefaults::settingsAppWindowGroup());
    QVariantMap geo;
    int w = settings.value(ConfigDefaults::settingsAppWindowWidthKey(), 0).toInt();
    int h = settings.value(ConfigDefaults::settingsAppWindowHeightKey(), 0).toInt();
    int x = settings.value(ConfigDefaults::settingsAppWindowXKey()).toInt();
    int y = settings.value(ConfigDefaults::settingsAppWindowYKey()).toInt();
    // Both coordinates or neither. A file carrying only X restores that X and a
    // silent y=0, putting the window somewhere the user never left it.
    bool hasPosition = settings.contains(ConfigDefaults::settingsAppWindowXKey())
        && settings.contains(ConfigDefaults::settingsAppWindowYKey());

    // Floor for a remembered size. save() is the only writer, but a
    // hand-edited or truncated file can carry something like 12x8, and QML
    // applies any positive size verbatim, leaving a window too small to grab.
    constexpr int kMinRestoredWindowWidth = 480;
    constexpr int kMinRestoredWindowHeight = 360;

    // Validate against available screen geometry
    QRect virtualGeo;
    for (auto* screen : QGuiApplication::screens())
        virtualGeo = virtualGeo.united(screen->availableGeometry());

    if (w > 0 && h > 0) {
        // The clamp needs a screen to clamp against, so it is skipped when the
        // query came back empty. The floor is not: with no screens to ask, a
        // hand-edited 12x8 would otherwise be handed to QML verbatim.
        if (!virtualGeo.isEmpty()) {
            w = qMin(w, virtualGeo.width());
            h = qMin(h, virtualGeo.height());
        }
        // Floor after the screen clamp, and never above what the screen can
        // actually hold.
        const int minWidth =
            virtualGeo.isEmpty() ? kMinRestoredWindowWidth : qMin(kMinRestoredWindowWidth, virtualGeo.width());
        const int minHeight =
            virtualGeo.isEmpty() ? kMinRestoredWindowHeight : qMin(kMinRestoredWindowHeight, virtualGeo.height());
        w = qMax(minWidth, w);
        h = qMax(minHeight, h);
    }

    // Check if the center of the saved window is on any screen. Hoisted OUT of
    // the size block: a file carrying a position but no size (a truncated write,
    // a hand edit) took no containment test at all, so a coordinate on a monitor
    // that is now gone was restored verbatim and the window opened off-screen.
    // With w and h at 0 the center is just the saved corner, which is the right
    // question to ask when there is no size to offset by.
    if (hasPosition && !virtualGeo.isEmpty() && !virtualGeo.contains(QPoint(x + w / 2, y + h / 2))) {
        hasPosition = false; // off-screen, let WM place it
    }

    geo[ConfigDefaults::settingsAppWindowWidthKey()] = w;
    geo[ConfigDefaults::settingsAppWindowHeightKey()] = h;
    geo[ConfigDefaults::settingsAppWindowXKey()] = x;
    geo[ConfigDefaults::settingsAppWindowYKey()] = y;
    // Derived, not persisted: the four keys above are QSettings entries this
    // function reads back, but "hasPosition" is this function's own verdict on
    // them (both coordinates present AND the center still on a screen). It is a
    // plain map key for QML, deliberately not a ConfigDefaults accessor —
    // nothing ever writes it to a config file.
    geo[QStringLiteral("hasPosition")] = hasPosition;
    settings.endGroup();
    return geo;
}

void WindowGeometry::save(int x, int y, int width, int height)
{
    QSettings settings;
    settings.beginGroup(ConfigDefaults::settingsAppWindowGroup());
    settings.setValue(ConfigDefaults::settingsAppWindowXKey(), x);
    settings.setValue(ConfigDefaults::settingsAppWindowYKey(), y);
    settings.setValue(ConfigDefaults::settingsAppWindowWidthKey(), width);
    settings.setValue(ConfigDefaults::settingsAppWindowHeightKey(), height);
    settings.endGroup();
}

} // namespace PlasmaZones
