// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "resizefollowdecisions.h"

#include <PhosphorAnimation/AnimatedValue.h>
#include <PhosphorAnimation/IMotionClock.h>
#include <PhosphorAnimation/Profile.h>

#include <QPointF>
#include <QRectF>
#include <QString>
#include <QVector>

#include <functional>
#include <unordered_map>

namespace KWin {
class EffectWindow;
class LogicalOutput;
}

namespace PlasmaZones {

/**
 * @brief The other columns of a scrolling strip, moved with an interactive
 *        resize of one column as a paint offset.
 *
 * During an interactive resize KWin resizes only the window under the
 * pointer, and the strip lays out the other columns once, after the release.
 * Without help they keep their places for the whole drag. The window covers
 * the columns beside it when it grows, or leaves a gap when it shrinks. At
 * the release, the columns jump. A resize changes no other column's size, only its
 * place, so the effect moves them in the paint instead. No geometry changes
 * and the daemon is not told.
 *
 * @par The phases of an entry
 * - Tracking: from the start of the resize until the client has answered the
 *   size it was released at (the resize hold's drain). Each frame the resized
 *   window commits sets the offset (ResizeFollowDecisions::offsetAlong), so a
 *   client that refuses a size is followed at the size it keeps.
 * - Held: from the drain until the strip's batch places the window. The
 *   offset stays where the resize left it.
 * - Decaying: from that batch on, the offset goes to zero on the profile of
 *   the window's own leg. The leg departs from the committed frame, and the
 *   paint adds the offset. The sum is the leg from where the window was
 *   painted (two legs on one curve add up), so nothing jumps.
 *
 * The class never dereferences a window or an output. It compares them and
 * hands the output to its clock and repaint callbacks, so the test drives it
 * with fake handles.
 */
class ResizeFollow
{
public:
    using OutputClockResolver = std::function<PhosphorAnimation::IMotionClock*(KWin::LogicalOutput*)>;
    using RepaintRequest = std::function<void(KWin::LogicalOutput*)>;

    /// A window of the strip that follows the resize, and the side of the
    /// resized column that it is on.
    struct Member
    {
        KWin::EffectWindow* window = nullptr;
        QString windowId;
        ResizeFollowDecisions::Side side = ResizeFollowDecisions::Side::None;
    };

    ResizeFollow() = default;
    ResizeFollow(const ResizeFollow&) = delete;
    ResizeFollow& operator=(const ResizeFollow&) = delete;

    void setOutputClockResolver(OutputClockResolver resolver);
    /// Damage hook for an output whose offsets changed. The whole output,
    /// because the columns on both sides of the resized one can move.
    void setRepaintRequest(RepaintRequest request);
    /// With animations off, a release drops the offset at once, as the batch
    /// places the windows at once.
    void setEnabled(bool enabled);

    /// Start following a resize of the column whose frame is @p resizedStart,
    /// on the strip of @p output. A follow that still holds offsets hands them
    /// over first, on @p handOverProfile, so a second resize that starts before
    /// the batch of the first does not make them jump.
    void begin(KWin::LogicalOutput* output, bool vertical, const QRectF& resizedStart, const QVector<Member>& members,
               const PhosphorAnimation::Profile& handOverProfile);
    bool isTracking() const
    {
        return m_tracking;
    }
    /// The resized window committed @p resizedFrame. It does nothing once the offsets are held.
    void track(const QRectF& resizedFrame);
    /// The resize is over: hold each offset where it is until its window's
    /// release. Zero offsets are dropped.
    void freeze();

    /// Whether @p window holds an offset that waits for its release.
    bool holds(KWin::EffectWindow* window) const;
    /// Let @p window's held offset decay to zero on @p profile. No-op for a
    /// window that holds none, so a batch during the drag takes nothing.
    /// @p moved is how far the batch moved the window's paint without the
    /// offset (where it is painted now, less where it was painted before the
    /// batch). The decay starts that much nearer to zero, so the window stays
    /// where it was painted. A leg from the committed frame moves nothing, and
    /// a placement without a leg moves the paint by its whole jump.
    void release(KWin::EffectWindow* window, const PhosphorAnimation::Profile& profile, const QPointF& moved = {});
    /// The windows that hold an offset, for the batch to note where they are
    /// painted before it places them.
    QVector<KWin::EffectWindow*> heldWindows() const;
    /// release() for every held offset.
    void releaseAll(const PhosphorAnimation::Profile& profile);

    /// The paint translation of @p window, null when it follows nothing.
    QPointF offsetFor(KWin::EffectWindow* window) const;
    /// The same by window id, for the tab indicators, which know their windows
    /// by id only.
    QPointF offsetForWindowId(const QString& windowId) const;

    bool isActive() const
    {
        return !m_entries.empty();
    }
    bool isActiveOnOutput(KWin::LogicalOutput* output) const;

    void advanceAnimations();

    /// Drop @p window's offset at once: it is gone, or the batch placed it
    /// with no leg to hand the offset to.
    void forget(KWin::EffectWindow* window);
    /// Drop every entry on @p output, and the tracking when the resize is on
    /// it (a disconnect, a desktop or activity switch).
    void forgetOutput(KWin::LogicalOutput* output);
    /// Drop the decays driven by @p clock (a dying output's clock).
    int reapAnimationsForClock(const PhosphorAnimation::IMotionClock* clock);
    /// Drop everything, with a repaint of each output that held an offset.
    void reset();

private:
    enum class Phase {
        Tracking,
        Held,
        Decaying,
    };
    struct Entry
    {
        KWin::LogicalOutput* output = nullptr;
        QString windowId;
        bool vertical = false;
        ResizeFollowDecisions::Side side = ResizeFollowDecisions::Side::None;
        Phase phase = Phase::Tracking;
        /// The tracked or held offset along the strip.
        qreal along = 0.0;
        /// A release's decay, which can still run when a new resize makes the
        /// window follow again: the two add.
        PhosphorAnimation::AnimatedValue<qreal> decay;

        qreal offset() const
        {
            return along + (decay.isAnimating() ? decay.value() : 0.0);
        }
    };

    void releaseEntry(Entry& entry, const PhosphorAnimation::Profile& profile, qreal moved = 0.0);
    void repaint(KWin::LogicalOutput* output) const;
    PhosphorAnimation::IMotionClock* clockForOutput(KWin::LogicalOutput* output) const;
    /// Erase the entries with nothing left to paint.
    void eraseSettled();

    std::unordered_map<KWin::EffectWindow*, Entry> m_entries;
    OutputClockResolver m_outputClockResolver;
    RepaintRequest m_repaintRequest;
    KWin::LogicalOutput* m_output = nullptr;
    ResizeFollowDecisions::Extent m_start;
    bool m_vertical = false;
    bool m_tracking = false;
    bool m_enabled = true;
};

} // namespace PlasmaZones
