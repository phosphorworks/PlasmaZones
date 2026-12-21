// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorCompositor/CentringDecisions.h>

#include <QMargins>
#include <QRect>
#include <QSizeF>
#include <QtGlobal>

/**
 * @file snapholddecisions.h
 * @brief The pure decision of the snap hold (PlasmaZonesEffect::holdSnapAgainstSelfResize):
 *        what the effect does when the frame of a window in a zone changes
 *        outside the effect's own apply. No KWin types, so the rows are unit
 *        tested. The caller reads the live window.
 *
 * A window snapped before its client finished sizing itself (a terminal that
 * maps short, then grows to its rows) left its zone when the client grew,
 * while the daemon still had it in the zone. The hold puts the zone back once
 * for each size the client gives itself after it took the zone, and the
 * caller records that size as the window's free size. The first frame after a
 * command answers that command: it is never read as a resize of the client's
 * own, so its size is never recorded and a refusal is not fought.
 */

namespace PlasmaZones::SnapHoldDecisions {

/// How many times one snap command puts the zone back before the hold gives
/// up on a client that keeps resizing itself against the zone.
inline constexpr int MaxReasserts = 3;

/// The hold on one window in a zone.
struct Hold
{
    QRect zone; ///< the rect the last command gave the window
    bool answered = false; ///< the client answered that command
    int reasserts = 0; ///< zone re-asserts made for this snap command
};

/// What the effect does with a frame change of a held window.
enum class Step {
    Wait, ///< a configure is in flight: the commit that answers it decides
    Keep, ///< the window fills its zone: the client answered, keep watching
    Reassert, ///< the client resized itself out of the zone: record its size as free, command the zone again
    YieldToMinSize, ///< the client's minimum does not fit the zone: keep its larger size, stop holding
    Release, ///< the client answered the command with another size: respect it, stop holding
    GiveUp, ///< the client keeps resizing itself against the zone: stop holding
    Drop, ///< the user moves or resizes the window: stop holding
};

/// Whether @p minFrame, the client's declared minimum as a frame size (0 on
/// an axis it does not declare), is larger than @p zone on either axis.
inline bool minimumExceedsZone(const QRect& zone, const QSizeF& minFrame)
{
    constexpr qreal Slack = PhosphorCompositor::CentringDecisions::MinCenteringDeltaPx;
    return minFrame.width() > zone.width() + Slack || minFrame.height() > zone.height() + Slack;
}

/// The step for a frame change of the window that @p hold watches.
/// @p commanded is the size KWin last asked of the client (moveResizeGeometry),
/// @p actual the size of the frame now, @p minFrame the client's declared
/// minimum as a frame size, and @p userGesture whether the user moves or
/// resizes the window.
inline Step step(const Hold& hold, const QSizeF& commanded, const QSizeF& actual, const QSizeF& minFrame,
                 bool userGesture)
{
    if (userGesture) {
        return Step::Drop;
    }
    // KWin reconciles the asked size to the size the client commits, so the
    // two differ only while a configure waits for its answer.
    if (qAbs(commanded.width() - actual.width()) > 1.0 || qAbs(commanded.height() - actual.height()) > 1.0) {
        return Step::Wait;
    }
    constexpr qreal Slack = PhosphorCompositor::CentringDecisions::MinCenteringDeltaPx;
    if (qAbs(hold.zone.width() - actual.width()) <= Slack && qAbs(hold.zone.height() - actual.height()) <= Slack) {
        return Step::Keep;
    }
    if (minimumExceedsZone(hold.zone, minFrame)) {
        return Step::YieldToMinSize;
    }
    if (!hold.answered) {
        return Step::Release;
    }
    if (hold.reasserts >= MaxReasserts) {
        return Step::GiveUp;
    }
    return Step::Reassert;
}

/// Whether @p hold still applies after the effect applied @p applied to the
/// window. A command to another rect (a resnap after a resolution change, a
/// float restore, a move to another zone) makes the held zone stale: the
/// client's answer to the new rect would read as a resize of its own, and the
/// hold would put the window back in the old zone. A snap arms its hold again
/// after its apply.
inline bool survivesApply(const Hold& hold, const QRect& applied)
{
    return applied == hold.zone;
}

/// Apply a command of the effect (an apply, a raw apply, a title-bar hide or
/// show) to @p hold. When the command changed what KWin asks of the client
/// (@p answerDue), the first frame after it answers that command, so the hold
/// waits for that answer again. A command that changed nothing gets no answer,
/// and waiting for one would read the next resize of the client's own as an
/// answer. Returns false when the hold no longer applies: the command gave
/// the window another rect than the zone.
inline bool noteCommand(Hold& hold, const QRect& commanded, bool answerDue);

/// Whether a command of @p commanded, while KWin asks the client for
/// @p asked, waits for an answer: a new size sends the client a configure.
/// A move alone sends none.
inline bool answerDueFor(const QRect& commanded, const QRect& asked)
{
    return commanded.size() != asked.size();
}

inline bool noteCommand(Hold& hold, const QRect& commanded, bool answerDue)
{
    if (!survivesApply(hold, commanded)) {
        return false;
    }
    if (answerDue) {
        hold.answered = false;
    }
    return true;
}

/// The free frame size for @p frame, the frame the client gave itself in the
/// zone. @p hiddenDecoration is the decoration that a title-bar hide took
/// away in the zone (null when none). When the title bar comes back out of
/// the zone, the free frame holds the same client with the title bar around
/// it. When the title bar stays hidden out of the zone too
/// (@p hiddenWhenFree, a rule that always hides it), the free frame is
/// @p frame.
inline QSizeF freeFrameSize(const QSizeF& frame, const QMargins& hiddenDecoration, bool hiddenWhenFree)
{
    if (hiddenWhenFree) {
        return frame;
    }
    return QSizeF(frame.width() + hiddenDecoration.left() + hiddenDecoration.right(),
                  frame.height() + hiddenDecoration.top() + hiddenDecoration.bottom());
}

/// step(), with its effect on @p hold: a kept zone marks the command
/// answered, and a re-assert is a new command that waits for its answer.
/// Release, YieldToMinSize, GiveUp and Drop end the hold, which the caller
/// removes.
inline Step advance(Hold& hold, const QSizeF& commanded, const QSizeF& actual, const QSizeF& minFrame, bool userGesture)
{
    const Step next = step(hold, commanded, actual, minFrame, userGesture);
    if (next == Step::Keep) {
        hold.answered = true;
    } else if (next == Step::Reassert) {
        ++hold.reasserts;
        hold.answered = false;
    }
    return next;
}

} // namespace PlasmaZones::SnapHoldDecisions
