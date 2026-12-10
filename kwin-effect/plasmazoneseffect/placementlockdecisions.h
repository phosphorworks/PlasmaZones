// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QRect>
#include <QSize>
#include <QtGlobal>

/**
 * @file placementlockdecisions.h
 * @brief The pure decisions of the placement lock (the KeepPlacement rule
 *        action): what the effect does when a locked window leaves the rect
 *        that its engine placed it in. One set of decisions for snapping,
 *        autotile and scrolling. No KWin types, so the rows are unit tested.
 *        The effect reads the live window (PlasmaZonesEffect::runPlacementLockCheck).
 */

namespace PlasmaZones::PlacementLockDecisions {

/// How far a frame may differ from the target and still be the target: the
/// rounding of a frame at a fractional scale.
inline constexpr int SizeTolerancePx = 2;
inline constexpr int PositionTolerancePx = 1;

/// The delay from a frame change to its check, so that one burst of commits
/// gets one check.
inline constexpr int SettleMs = 250;

/// The shortest time between two put-backs of one window.
inline constexpr qint64 MinIntervalMs = 400;

/// The most put-backs for one placement command. A client that answers each
/// put-back with its own size again keeps its size after this many, until the
/// engine places it again.
inline constexpr int MaxReassertsPerCommand = 6;

/// The lock state of one window for its latest placement command.
struct State
{
    QRect target; ///< the rect that the latest placement command applied
    bool accepted = false; ///< the frame was the target once since that command
    bool yielded = false; ///< the user moved or resized the window since that command
    int reasserts = 0; ///< put-backs since that command
    qint64 lastReassertMs = 0; ///< when the last put-back ran
    bool pauseLogged = false; ///< the pause was logged once for that command
};

/// Whether @p frame is @p target within the tolerances.
inline bool matches(const QRect& frame, const QRect& target)
{
    return qAbs(frame.width() - target.width()) <= SizeTolerancePx
        && qAbs(frame.height() - target.height()) <= SizeTolerancePx
        && qAbs(frame.x() - target.x()) <= PositionTolerancePx && qAbs(frame.y() - target.y()) <= PositionTolerancePx;
}

/// The state for a new placement command at @p target. @p frame is the frame
/// at the command: a window already at its target has accepted it.
inline State commanded(const QRect& target, const QRect& frame)
{
    State s;
    s.target = target;
    s.accepted = matches(frame, target);
    return s;
}

/// What the effect reads from the window for one check.
struct Window
{
    bool locked = false; ///< a KeepPlacement rule with value true matches the window
    bool placed = false; ///< an engine holds the window: snapped, autotiled or in a strip
    QRect frame; ///< the committed frame
    QSize requested; ///< the size of KWin's last request (moveResizeGeometry)
    bool maximized = false; ///< KWin's requested maximize mode is not Restore
    bool engineMaximize = false; ///< the maximize is the engine's own (monocle, a column maximized to the edges)
    bool fullScreen = false; ///< the window is full screen, or asked to be
    bool userGesture = false; ///< a user move or resize is live
    bool minimized = false; ///< the window is minimized
    bool settling = false; ///< a screen change or a Wayland nudge is in progress for the window
    bool parked = false; ///< the target is a scrolling park outside the outputs, which the strip holds
};

/// What one check does.
enum class Verdict {
    Hold, ///< nothing: the window is where it belongs, or the lock does not apply now
    Accept, ///< the frame is the target: mark the command accepted
    Yield, ///< the user changed the window: stop until the next command
    Wait, ///< check again later: a request is in flight, or the last put-back was too recent
    Pause, ///< the budget of this command is spent: stop until the next command
    Reassert, ///< put the window back at the target
    Unmaximize, ///< end the maximize, then put the window back at the target
};

/// The verdict for @p s and @p w at @p nowMs.
///
/// The lock applies only to a placed window that a rule locks. It never acts
/// on a full screen or minimized window, on a scrolling park, or against the
/// user: a user move or resize ends it until the next command. It waits while
/// a screen change or a nudge runs, because those send a placement of their
/// own. A maximize that the engine did not make is undone, also before the
/// window accepted its target. A size or position is put back only after the
/// window accepted its target. A window that never took its target refuses
/// it, and the mode's own handling (the nudge, the autotile centering, the
/// column answer) owns that case.
inline Verdict verdict(const State& s, const Window& w, qint64 nowMs)
{
    if (!w.locked || !w.placed || w.fullScreen || w.parked || w.minimized) {
        return Verdict::Hold;
    }
    if (w.userGesture) {
        return Verdict::Yield;
    }
    if (s.yielded) {
        return Verdict::Hold;
    }
    if (w.settling) {
        return Verdict::Wait;
    }
    const bool ownMaximize = w.maximized && !w.engineMaximize;
    if (w.maximized && !ownMaximize) {
        return Verdict::Hold;
    }
    if (!ownMaximize) {
        if (matches(w.frame, s.target)) {
            return s.accepted ? Verdict::Hold : Verdict::Accept;
        }
        if (!s.accepted) {
            return Verdict::Hold;
        }
        if (qAbs(w.requested.width() - w.frame.width()) > SizeTolerancePx
            || qAbs(w.requested.height() - w.frame.height()) > SizeTolerancePx) {
            return Verdict::Wait;
        }
    }
    if (s.reasserts >= MaxReassertsPerCommand) {
        return Verdict::Pause;
    }
    if (s.lastReassertMs > 0 && nowMs - s.lastReassertMs < MinIntervalMs) {
        return Verdict::Wait;
    }
    return ownMaximize ? Verdict::Unmaximize : Verdict::Reassert;
}

/// How long to wait before the next check after a Wait verdict.
inline int retryDelayMs(const State& s, qint64 nowMs)
{
    if (s.lastReassertMs > 0 && nowMs - s.lastReassertMs < MinIntervalMs) {
        return static_cast<int>(qMax<qint64>(50, MinIntervalMs - (nowMs - s.lastReassertMs)));
    }
    return SettleMs;
}

} // namespace PlasmaZones::PlacementLockDecisions
