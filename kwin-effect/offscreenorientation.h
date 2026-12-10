// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QStringView>
#include <QVersionNumber>

#include <optional>

/**
 * @file offscreenorientation.h
 * @brief Which way the present quad of KWin's OffscreenData gives its
 *        texcoords, from the version of the KWin that runs the effect. No KWin
 *        types, so the rows are unit tested. kwincompat.h reads the running
 *        version and calls these.
 *
 * KWin 6.8.0 to 6.8.3 renders a redirected window into an imported EGL
 * swapchain texture with a FlipY content transform, so the texcoords are
 * top-down. KWin 6.8.4 sets that transform to Normal (KWin e8c050b39d, from
 * master 34e2286c), so the texcoords are bottom-up, as on 6.7. Master (6.8.80)
 * has had the change since 2026-11-22.
 *
 * The decision is made from the RUNNING KWin, not from the KWin that the
 * effect was built against. A KWin patch release keeps the plugin ABI, so an
 * effect built against 6.8.3 loads into 6.8.4 with no rebuild. When the
 * build-time version decided, such an effect corrected a flip that KWin no
 * longer made: each animation shader drew its screen positions mirrored about
 * the output's horizontal center, so a window that moved up animated down
 * (PlasmaZones#110), and each window with a border was drawn upside down.
 */

namespace PlasmaZones::OffscreenOrientation {

/// The first KWin with the bool paint API (Plasma 6.8 Beta 1), and the first
/// one whose OffscreenData gives top-down texcoords.
inline const QVersionNumber& firstTopDown()
{
    static const QVersionNumber v(6, 7, 90);
    return v;
}

/// The first KWin whose OffscreenData gives bottom-up texcoords again.
inline const QVersionNumber& firstBottomUpAgain()
{
    static const QVersionNumber v(6, 8, 4);
    return v;
}

/// Whether the KWin at @p version gives top-down texcoords. No value when
/// @p version does not start with a version number.
inline std::optional<bool> topDownForVersion(QStringView version)
{
    const QVersionNumber v = QVersionNumber::fromString(version.trimmed());
    if (v.isNull()) {
        return std::nullopt;
    }
    return v >= firstTopDown() && v < firstBottomUpAgain();
}

/// The orientation that the effect uses: the one of the running KWin at
/// @p runtimeVersion, or @p builtTopDown (the value for the KWin that the
/// effect was built against) when the running version cannot be read.
inline bool topDown(QStringView runtimeVersion, bool builtTopDown)
{
    return topDownForVersion(runtimeVersion).value_or(builtTopDown);
}

} // namespace PlasmaZones::OffscreenOrientation
