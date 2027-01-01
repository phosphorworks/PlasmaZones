// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QList>
#include <QRectF>
#include <QStringView>
#include <QtGlobal>

#include <algorithm>
#include <optional>
#include <utility>

/// Whether the window that gets the focus came to the front over a window that
/// covered part of it, header-only so the rule is unit-testable without a
/// compositor (same pattern as gestureenddecisions.h). The effect feeds
/// FocusRaiseTracker from windowActivated and stackingOrderChanged in
/// window_lifecycle.cpp to play the focus animation only for that raise, as
/// the Animations.FocusedMode setting asks.
///
/// Each stack holds only the windows that can cover another one: normal
/// windows and dialogs on the desktop their own output shows and on the
/// current activity that are not minimized, deleted or kept above. Each is
/// ordered bottom to top, as KWin's stackingOrder() is. A window that is
/// missing from the earlier stack was not there to be covered, so a window
/// that just opened never counts as raised: its open animation already
/// accounts for it. A minimize or restore resyncs the stack without a
/// comparison, and the effect skips the raise that ends a restore
/// (endsRestore).
namespace PlasmaZones::RaiseDecisions {

/// Identifies a window in a stack. The effect uses the EffectWindow address and
/// only compares it.
using WindowKey = quintptr;

/// The key of a window: its address, only compared.
inline WindowKey keyOf(const void* window)
{
    return reinterpret_cast<WindowKey>(window);
}

/// When the Focused animation plays, and on which part of the window: the
/// Animations.FocusedMode host setting (HostSettings::focusedModeOptions has
/// the tokens).
enum class FocusedMode {
    /// On every focus change, over the whole window. The default, and the
    /// behavior from before the setting existed.
    Always,
    /// Only when the window that gets the focus comes to the front over a
    /// window that covered part of it, over the whole window.
    Covered,
    /// As Covered, but the animation runs only on the part that was covered and
    /// fades out over RevealFeatherPx past the covering windows' edges.
    Revealed,
};

/// The mode for a setting token. Anything the effect does not know, such as a
/// newer daemon's token, plays as Always, the setting's default. The daemon
/// normalizes case and whitespace before it stores a token, so this compares
/// exactly.
inline FocusedMode parseFocusedMode(QStringView token)
{
    if (token == u"covered") {
        return FocusedMode::Covered;
    }
    if (token == u"revealed") {
        return FocusedMode::Revealed;
    }
    return FocusedMode::Always;
}

/// The focus leg plays when FocusRaiseTracker pairs a focus change with a
/// raise over a cover, instead of on every activation.
inline bool playsOnRaise(FocusedMode mode)
{
    return mode != FocusedMode::Always;
}

/// How far, in logical pixels, the Revealed mode's animation runs on past the
/// edge of a covering window before it has faded out. Wide enough that the
/// pack's distortion dies out in a visible gradient instead of stopping on a
/// hard line at the covering window's edge.
inline constexpr qreal RevealFeatherPx = 120.0;

struct StackedWindow
{
    WindowKey key = 0;
    /// The part of the window's frame that the outputs show (visibleFrame).
    QRectF frame;
};

/// The facts about a window that decide whether it can cover another one.
struct CoverCandidate
{
    bool deleted = false;
    bool minimized = false;
    bool keepAbove = false;
    /// The window is on the desktop that its own output shows
    /// (desktopvisibility.h), and on the current activity.
    bool inView = false;
    /// A normal window or a dialog. Docks, panels, popups and the desktop
    /// never count.
    bool normalOrDialog = false;
};

/// Whether a window takes part in the cover rule at all, as a cover or as a
/// window that comes up over one. The same rule for every placement mode.
/// Kept-above windows (docks, a pinned player) sit over everything by design,
/// so passing in front of one is not something the user did.
inline bool canCover(const CoverCandidate& w)
{
    return !w.deleted && !w.minimized && !w.keepAbove && w.inView && w.normalOrDialog;
}

/// The part of @p frame that the outputs show: the bounding rectangle of its
/// overlap with each output in @p outputs. Empty when no output shows it.
///
/// A scrolling strip parks its tiles that are out of view below every output,
/// with each tile flush with the same edge, so their whole frames overlap.
/// Clipped, a parked tile neither covers a window nor is covered by one. A
/// part of a frame that is in the bounding rectangle of the outputs but on no
/// output (outputs of different sizes) hides nothing either.
inline QRectF visibleFrame(const QRectF& frame, const QList<QRectF>& outputs)
{
    QRectF visible;
    for (const QRectF& output : outputs) {
        const QRectF part = frame.intersected(output);
        if (!part.isEmpty()) {
            visible = visible.isEmpty() ? part : visible.united(part);
        }
    }
    return visible;
}

/// The index of @p key in @p stack, or -1.
inline qsizetype indexOfKey(const QList<StackedWindow>& stack, WindowKey key)
{
    for (qsizetype i = 0; i < stack.size(); ++i) {
        if (stack.at(i).key == key) {
            return i;
        }
    }
    return -1;
}

/// Overlap a covering window must exceed on BOTH axes, in logical pixels.
/// Rounding at a fractional scale can leave two windows that only touch, such
/// as neighboring zones with no gap, sharing a sliver one pixel wide. That
/// sliver hides nothing, so it does not count as covering.
inline constexpr qreal MinCoverPx = 1.0;

/// @p a and @p b overlap by more than MinCoverPx on each axis.
inline bool covers(const QRectF& a, const QRectF& b)
{
    const QRectF overlap = a.intersected(b);
    return overlap.width() > MinCoverPx && overlap.height() > MinCoverPx;
}

/// The frames of the windows that @p key came up through: each window that
/// was above it in @p before, is below it in @p after and covers it. Whole
/// frames, not their overlaps with the raised window, because the Revealed
/// mask measures the distance to their edges, and an edge beyond the raised
/// window's border must not read as one inside it. Ordered by overlap area,
/// largest first, so a mask that takes only a few keeps the ones that hid the
/// most. Empty when nothing that covers @p key changed sides.
inline QList<QRectF> coverFramesOfRaise(WindowKey key, const QList<WindowKey>& before,
                                        const QList<StackedWindow>& after)
{
    QList<QRectF> frames;
    const qsizetype was = before.indexOf(key);
    if (was < 0) {
        return frames;
    }
    const qsizetype is = indexOfKey(after, key);
    if (is < 0) {
        return frames;
    }
    const QRectF& frame = after.at(is).frame;
    QList<std::pair<qreal, QRectF>> overlaps;
    for (qsizetype i = was + 1; i < before.size(); ++i) {
        const WindowKey above = before.at(i);
        for (qsizetype j = 0; j < is; ++j) {
            if (after.at(j).key == above && covers(frame, after.at(j).frame)) {
                const QRectF overlap = frame.intersected(after.at(j).frame);
                overlaps.append({overlap.width() * overlap.height(), after.at(j).frame});
            }
        }
    }
    std::stable_sort(overlaps.begin(), overlaps.end(), [](const auto& a, const auto& b) {
        return a.first > b.first;
    });
    frames.reserve(overlaps.size());
    for (const auto& entry : std::as_const(overlaps)) {
        frames.append(entry.second);
    }
    return frames;
}

/// True when @p key is in both stacks and a window that was above it in
/// @p before is below it in @p after and covers it. @p before holds the keys of
/// the earlier stack, @p after the later stack with each window's frame. The
/// raised window does not have to be the top one: a covered parent that comes
/// up under its own transient dialog counts. Neither does it have to move
/// itself: a cover that was lowered below it counts too. False when @p key is
/// missing from either stack, and when nothing that covers it changed sides.
inline bool wasRaisedOverCover(WindowKey key, const QList<WindowKey>& before, const QList<StackedWindow>& after)
{
    return !coverFramesOfRaise(key, before, after).isEmpty();
}

/// True when @p key is in @p stack and a window above it covers it. A window
/// restored from minimized under a cover is marked with this, so that the
/// raise that ends its restore does not play (endsRestore).
inline bool isUnderCover(WindowKey key, const QList<StackedWindow>& stack)
{
    const qsizetype at = indexOfKey(stack, key);
    if (at < 0) {
        return false;
    }
    for (qsizetype i = at + 1; i < stack.size(); ++i) {
        if (covers(stack.at(at).frame, stack.at(i).frame)) {
            return true;
        }
    }
    return false;
}

/// How long, in milliseconds, a restack stays paired with a focus change that
/// comes after it. A click raises the window and then focuses it
/// (Workspace::activateWindow and the default click action). On Wayland the
/// two are one call, and on X11 the focus waits for one round trip to the
/// client. A raise that comes before the focus by more than this was not the
/// same act, so a window that was raised without the focus, and focused
/// later while already in front, plays nothing.
inline constexpr qint64 RaiseThenFocusMs = 300;

/// Whether a covered raise at @p nowMs ends the restore that left the window
/// under a cover at @p restoredAtMs, so that the un-minimize animation already
/// shows it. Only a raise within RaiseThenFocusMs of the restore is part of
/// the same act (a script or applet that restores and then raises). A later
/// raise is one the user made, and plays.
inline bool endsRestore(qint64 restoredAtMs, qint64 nowMs)
{
    return nowMs - restoredAtMs <= RaiseThenFocusMs;
}

/// A decision to play the Focused animation: the window that got the focus,
/// and the frames of the windows it came up through (coverFramesOfRaise).
struct FocusRaise
{
    WindowKey key = 0;
    QList<QRectF> covers;
};

/// The most covers that the reveal mask takes. A raise uncovers more than
/// this only rarely, and coverFramesOfRaise puts the largest first, so the
/// dropped ones hid the least. The GLSL block of the mask
/// (RevealMask::glsl) declares an array of this many rects.
inline constexpr int MaxRevealCovers = 4;

/// What the Revealed mode does with a Focused leg that a raise started.
enum class RevealVerdict {
    /// The leg plays on the whole window: not the Revealed mode, a leg that
    /// was already running before the raise, or no covers.
    WholeWindow,
    /// The pack draws past the window's edges (bounce, fly-in, genie): its
    /// quad spans the output, so the mask's plain-window sample would stretch
    /// the window over the whole output. The leg plays on the whole window. A
    /// pack that handles the covers itself needs no mask and never gets this.
    SurfaceExtent,
    /// The leg runs only on the part that the covers hid, through the mask or
    /// in a pack that handles the covers itself.
    Mask,
};

/// The verdict for a leg of @p mode. @p freshLeg is false when the install
/// kept a leg running from an earlier event, or when the leg has no time to
/// run. @p unmaskable is true for a surface-extent pack that does not read
/// iCoverCount. The same verdict on every placement mode: the covers are kept
/// relative to the raised window (revealRects), so a window that moves during
/// its leg, a scrolling strip that slides it into view among them, keeps the
/// mask on the part that was hidden.
inline RevealVerdict revealVerdict(FocusedMode mode, bool freshLeg, bool unmaskable, qsizetype coverCount)
{
    if (mode != FocusedMode::Revealed || !freshLeg || coverCount <= 0) {
        return RevealVerdict::WholeWindow;
    }
    return unmaskable ? RevealVerdict::SurfaceExtent : RevealVerdict::Mask;
}

/// @p covers relative to the top left of @p frame, the raised window's frame
/// at the raise, at most MaxRevealCovers of them (the first ones, which hid
/// the most).
inline QList<QRectF> revealRects(const QRectF& frame, const QList<QRectF>& covers)
{
    QList<QRectF> rects;
    rects.reserve(std::min<qsizetype>(covers.size(), MaxRevealCovers));
    for (const QRectF& cover : covers) {
        if (rects.size() >= MaxRevealCovers) {
            break;
        }
        rects.append(cover.translated(-frame.topLeft()));
    }
    return rects;
}

/// A rect of revealRects in the pixel space of the rect that the shader's
/// vTexCoord spans (@p textureGeo, Y-down, logical px), for the window whose
/// frame is now @p frame.
inline QRectF revealRectInTexture(const QRectF& rect, const QRectF& frame, const QRectF& textureGeo)
{
    return rect.translated(frame.topLeft() - textureGeo.topLeft());
}

/// Pairs each focus change with the restack that brings the focused window to
/// the front, in either order, and decides when the Focused animation plays.
///
/// - Raise, then focus (a click, Workspace::activateWindow): the restack is
///   compared with the stack from before the first restack of the last
///   RaiseThenFocusMs.
/// - Focus, then raise (raise on release, focus follows mouse with auto
///   raise). The focused window waits for a restack that brings it up over
///   a cover, for as long as it keeps the focus. A window counts as a cover
///   only while it stays above the focused window, from the focus change
///   through every restack after it. So a window that went below it with no
///   overlap does not count after a drag. Neither does one that came above
///   it later and went below again.
///
/// Each focus change plays at most once. A window that is uncovered while it
/// does not have the focus plays nothing, because a Focused animation is about
/// the window that gets the focus. Only the window that the last focusMoved
/// named can wait for its raise, so a report of a window that does not have
/// the focus (the bring-up fallback) plays nothing. Times are in milliseconds
/// from any steady clock.
class FocusRaiseTracker
{
public:
    /// The current stack, bottom to top.
    const QList<StackedWindow>& stack() const
    {
        return m_stack;
    }

    /// Start again from @p stack: after a desktop or activity switch, or a
    /// change of the setting. Forgets the pending raise. A window that waits
    /// for its raise and is in @p stack keeps waiting, compared with @p stack.
    /// It must, because KWin focuses the window of the new desktop before it
    /// announces the switch. A window that is not in @p stack stops waiting.
    void reset(QList<StackedWindow> stack)
    {
        m_stack = std::move(stack);
        m_recentBefore.clear();
        m_recentAt.reset();
        m_focusedBefore.clear();
        if (m_focused != 0) {
            m_focusedBefore = keysOf(m_stack);
            if (!m_focusedBefore.contains(m_focused)) {
                m_focused = 0;
                m_focusedBefore.clear();
            }
        }
    }

    /// Take @p stack as the current one with no restack to compare: a minimize
    /// or restore changes which windows can cover another without always
    /// restacking. Keeps the pending raise and focus.
    void resync(QList<StackedWindow> stack)
    {
        m_stack = std::move(stack);
    }

    /// Drop every trace of @p key, so a recycled address cannot read as a
    /// window that was there before.
    void forget(WindowKey key)
    {
        const auto sameKey = [key](const StackedWindow& w) {
            return w.key == key;
        };
        m_stack.removeIf(sameKey);
        m_recentBefore.removeAll(key);
        m_focusedBefore.removeAll(key);
        if (m_focused == key) {
            m_focused = 0;
            m_focusedBefore.clear();
        }
        if (m_active == key) {
            m_active = 0;
        }
    }

    /// The window that has the focus, from the last focusMoved. 0 for none.
    WindowKey active() const
    {
        return m_active;
    }

    /// True while @p key, which has the focus, waits for its raise.
    bool waitsFor(WindowKey key) const
    {
        return key != 0 && m_focused == key;
    }

    /// The focus moved to @p key, or to no window for 0. Call it for every
    /// activation, also for the ones the animation ignores, and once when the
    /// effect starts: the focus-then-raise pairing lasts only while its window
    /// keeps the focus, and only that window can start one.
    void focusMoved(WindowKey key)
    {
        m_active = key;
        if (key != m_focused) {
            m_focused = 0;
            m_focusedBefore.clear();
        }
    }

    /// @p key was reported as focused at @p nowMs, and is a window the
    /// animation may play on. Returns the raise when a restack of the last
    /// RaiseThenFocusMs brought it up over a cover. Otherwise it waits for one
    /// (restacked). Does nothing for a window that does not have the focus
    /// (active()), and for a report of the window that already waits, so a
    /// second report does not move the start of its wait.
    std::optional<FocusRaise> focused(WindowKey key, qint64 nowMs)
    {
        if (key == 0 || key != m_active || waitsFor(key)) {
            return std::nullopt;
        }
        m_focused = 0;
        m_focusedBefore.clear();
        if (m_recentAt && nowMs - *m_recentAt <= RaiseThenFocusMs) {
            QList<QRectF> frames = coverFramesOfRaise(key, m_recentBefore, m_stack);
            if (!frames.isEmpty()) {
                m_recentBefore.clear();
                m_recentAt.reset();
                return FocusRaise{key, std::move(frames)};
            }
        }
        m_focused = key;
        m_focusedBefore = keysOf(m_stack);
        return std::nullopt;
    }

    /// The stack changed to @p stack at @p nowMs. Returns the raise when it
    /// brought the window that is waiting since its focus change up over a
    /// cover.
    std::optional<FocusRaise> restacked(QList<StackedWindow> stack, qint64 nowMs)
    {
        if (!m_recentAt || nowMs - *m_recentAt > RaiseThenFocusMs) {
            m_recentBefore = keysOf(m_stack);
            m_recentAt = nowMs;
        }
        m_stack = std::move(stack);
        if (m_focused == 0) {
            return std::nullopt;
        }
        QList<QRectF> frames = coverFramesOfRaise(m_focused, m_focusedBefore, m_stack);
        if (frames.isEmpty()) {
            // Keep only the windows that are still above the waiting one. A
            // window that went below it here, or that was not above it
            // before, cannot count as a cover when a drag makes it overlap.
            // The window keeps waiting even when none is left.
            m_focusedBefore = stillAbove(m_focused, m_focusedBefore, m_stack);
            return std::nullopt;
        }
        const WindowKey key = std::exchange(m_focused, 0);
        m_focusedBefore.clear();
        // This raise is spent, so a focus change that follows it cannot play it
        // a second time.
        m_recentBefore.clear();
        m_recentAt.reset();
        return FocusRaise{key, std::move(frames)};
    }

private:
    /// @p key, then each window above it in @p after that was also above it
    /// in @p before. Empty when @p key is missing from either stack.
    static QList<WindowKey> stillAbove(WindowKey key, const QList<WindowKey>& before, const QList<StackedWindow>& after)
    {
        const qsizetype was = before.indexOf(key);
        const qsizetype is = indexOfKey(after, key);
        if (was < 0 || is < 0) {
            return {};
        }
        QList<WindowKey> keys{key};
        for (qsizetype i = is + 1; i < after.size(); ++i) {
            if (before.indexOf(after.at(i).key) > was) {
                keys.append(after.at(i).key);
            }
        }
        return keys;
    }

    static QList<WindowKey> keysOf(const QList<StackedWindow>& stack)
    {
        QList<WindowKey> keys;
        keys.reserve(stack.size());
        for (const StackedWindow& w : stack) {
            keys.append(w.key);
        }
        return keys;
    }

    QList<StackedWindow> m_stack;
    // The stack before the first restack of the last RaiseThenFocusMs, for a
    // focus change that comes after its raise.
    QList<WindowKey> m_recentBefore;
    std::optional<qint64> m_recentAt;
    // The window that has the focus (focusMoved). 0 for none.
    WindowKey m_active = 0;
    // The focused window that waits for its raise, and the stack when it got
    // the focus. Each restack that does not play keeps only the windows still
    // above it. 0 when none waits.
    WindowKey m_focused = 0;
    QList<WindowKey> m_focusedBefore;
};

} // namespace PlasmaZones::RaiseDecisions
