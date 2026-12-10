// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QPoint>
#include <QSize>
#include <QtGlobal>

/**
 * @file waylandnudgedecisions.h
 * @brief The pure decision of PlasmaZonesEffect::scheduleWaylandTileResizeNudge:
 *        what the effect does with a Wayland window that did not take the size
 *        of a placement. No KWin types, so the rows are unit tested. The caller
 *        reads the live window.
 */

namespace PlasmaZones::WaylandNudgeDecisions {

/// How far a committed frame may differ from the target, on each axis, and
/// still count as the target size.
inline constexpr int SizeMatchPx = 2;

/// How far a committed frame position may differ from the target, on each
/// axis, and still count as the target position: the rounding of a frame at a
/// fractional scale.
inline constexpr int OriginMatchPx = 1;

/// How far a committed frame may differ from the frame before the placement
/// and still count as a refusal. A title bar or a border that the placement
/// takes off or puts on changes the frame by this much.
inline constexpr int RefusedWidthSlackPx = 16;
inline constexpr int RefusedHeightSlackPx = 48;

/// What the effect does with the window, 150 ms after the placement.
enum class Verdict {
    None, ///< nothing: the window took its target, or it answers with a size of its own
    Reanchor, ///< the window has the target size at another position: move it to the target
    Nudge, ///< the window refused the size: send it again with a tiled state
    Defer, ///< the window refused the size while it is hidden: nudge it when it shows
};

/// The inputs that the caller reads from the window.
struct Window
{
    QSize target; ///< the size that the placement asked for
    QPoint targetOrigin; ///< the position that the placement asked for
    QSize before; ///< the committed frame size before the placement
    QSize committed; ///< the committed frame size now
    QPoint committedOrigin; ///< the committed frame position now
    bool kwinTileHeld = false; ///< KWin holds a tile request for the window
    bool resizable = true; ///< KWin lets the window change its size (KWin::Window::isResizable)
    QSize constrainedTarget; ///< the target size after the client's minimum and maximum sizes
    bool shown = true; ///< not minimized, and on the current desktop and activity
};

/// Whether @p a and @p b are the same size within SizeMatchPx on each axis.
inline bool sameSize(const QSize& a, const QSize& b)
{
    return qAbs(a.width() - b.width()) <= SizeMatchPx && qAbs(a.height() - b.height()) <= SizeMatchPx;
}

/// Whether @p a and @p b are the same position within OriginMatchPx on each axis.
inline bool sameOrigin(const QPoint& a, const QPoint& b)
{
    return qAbs(a.x() - b.x()) <= OriginMatchPx && qAbs(a.y() - b.y()) <= OriginMatchPx;
}

/// The verdict for @p w.
///
/// A client that ignores a configure without a tiled state (winewayland.drv)
/// keeps the frame size that it had before the placement. KWin sends a tiled
/// state only for a window in one of its tiles, so the nudge puts the window in
/// a tile for one configure. A client whose minimum or maximum size keeps it
/// from the target cannot take the target in any state, and KWin does not tile
/// a window that it cannot resize. Such a window gets no nudge. Autotile
/// centers it in its tile.
///
/// An autotile window that the centering pass centered after the refusal still
/// gets the nudge when it can take the target. The centering pass reads a
/// refusal as a fixed size, so without the nudge such a client never fills its
/// tile. The caller arms the centering again, so the pass centers the window
/// again if it also refuses the tiled configure.
///
/// KWin does not tile a minimized window, or one that is not on the current
/// desktop and activity (Tile::manage), so the nudge for such a window waits
/// until it shows.
inline Verdict verdict(const Window& w)
{
    if (sameSize(w.committed, w.target)) {
        return sameOrigin(w.committedOrigin, w.targetOrigin) ? Verdict::None : Verdict::Reanchor;
    }
    const bool refused = qAbs(w.committed.width() - w.before.width()) <= RefusedWidthSlackPx
        && qAbs(w.committed.height() - w.before.height()) <= RefusedHeightSlackPx;
    if (!refused || w.kwinTileHeld || !w.resizable || !sameSize(w.constrainedTarget, w.target)) {
        return Verdict::None;
    }
    return w.shown ? Verdict::Nudge : Verdict::Defer;
}

} // namespace PlasmaZones::WaylandNudgeDecisions
