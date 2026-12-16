// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

/// The kinds of desktop transition leg and the pure decisions and data on
/// them, with no KWin or GL type, so the unit tests can include this header
/// from the effect tree.
namespace PlasmaZones {

/// What a desktop transition leg blends. A Switch blends two desktops. A peek
/// leg hides the windows to show the desktop (PeekHide) or shows them again
/// (PeekShow).
enum class DesktopLegKind {
    Switch,
    PeekHide,
    PeekShow,
};

/// True when a new peek leg of kind @p desired, started while a leg of kind
/// @p live runs on the same output, resumes that leg from what is on screen.
/// Only the opposite peek leg resumes. A Switch blends other endpoints, so its
/// progress means nothing to a peek, and a leg of the same kind is a restart.
/// A resumed leg continues the visible motion, so it also keeps the iLegSeed
/// of the leg it displaces.
constexpr bool peekLegResumes(DesktopLegKind live, DesktopLegKind desired)
{
    return live != DesktopLegKind::Switch && desired != DesktopLegKind::Switch && live != desired;
}

/// The iLegSeed of the desktop switch that the current event-loop turn
/// started. Under global virtual desktops KWin reports one switch as one
/// desktopChanged signal for each output, all in one turn, so the manager sees
/// one begin() per output. One switch is one leg, so every output of it shares
/// one seed. The manager clears the memo at the end of the turn, so the next
/// switch draws a new seed even when it has the same endpoints.
///
/// The endpoints are opaque pointers (the KWin desktops), so this stays pure
/// data that the unit tests can drive.
struct SwitchSeedMemo
{
    const void* from = nullptr;
    const void* to = nullptr;
    float seed = 0.0f;
    bool valid = false;

    /// The seed for a switch from @p fromDesktop to @p toDesktop: the memo's
    /// seed when this turn already started that switch, else @p drawn, which
    /// the memo then holds for the rest of the turn.
    float seedFor(const void* fromDesktop, const void* toDesktop, float drawn)
    {
        if (valid && from == fromDesktop && to == toDesktop) {
            return seed;
        }
        from = fromDesktop;
        to = toDesktop;
        seed = drawn;
        valid = true;
        return drawn;
    }

    /// End of the turn: the next switch is a new leg.
    void clear()
    {
        valid = false;
    }
};

/// The most switch legs that retargets can keep under the live leg of one
/// output. Each kept leg costs one more desktop render and one more blend for
/// each frame, so a burst of switches keeps the newest legs only. Dropping the
/// oldest leg can make a step in the picture, but that step is inside the
/// outgoing side of every newer leg, which already moves away from it.
inline constexpr std::size_t kMaxDisplacedSwitchLegs = 3;

/// True when a new switch on an output continues from the leg that runs there
/// (a retarget) instead of starting over. Only a Switch leg that is still in
/// its lifetime (@p elapsedMs of @p durationMs) continues: the new leg blends
/// from what that leg shows, so the picture has no jump. A peek leg blends
/// other endpoints, and an expired leg already shows its incoming desktop
/// alone.
constexpr bool switchLegRetargets(DesktopLegKind live, std::int64_t elapsedMs, std::int64_t durationMs)
{
    return live == DesktopLegKind::Switch && elapsedMs < durationMs;
}

/// How many of the oldest displaced legs (@p legs, oldest first) to drop
/// before the paint at @p nowMs. Each leg needs `startTimeMs` and
/// `durationMs`. A displaced leg at the end of its lifetime shows its
/// incoming desktop alone, so that leg and every leg under it no longer change
/// the picture: the count reaches up to the newest expired leg. Over the cap
/// (kMaxDisplacedSwitchLegs) the oldest legs go too.
template<typename Leg>
std::size_t displacedLegsToDrop(const std::vector<Leg>& legs, std::int64_t nowMs)
{
    std::size_t drop = legs.size() > kMaxDisplacedSwitchLegs ? legs.size() - kMaxDisplacedSwitchLegs : 0;
    for (std::size_t i = legs.size(); i > drop; --i) {
        if (nowMs - std::int64_t(legs[i - 1].startTimeMs) >= std::int64_t(legs[i - 1].durationMs)) {
            drop = i;
            break;
        }
    }
    return drop;
}

/// True when a scene walk skips the window: the desktop pass holds a
/// visibility reference on it (@p refHeld) only so that its client goes on
/// drawing while it is on the outgoing side of a switch. The pass draws such a
/// window itself, through its direct drive (@p directDrive). Any other walk
/// must not draw it while it is off the current desktop, or it would show on
/// the incoming side as well. A window that the user moved onto the current
/// desktop is part of the scene again.
constexpr bool desktopPassCullsWindow(bool refHeld, bool onCurrentDesktop, bool directDrive)
{
    return refHeld && !onCurrentDesktop && !directDrive;
}

} // namespace PlasmaZones
