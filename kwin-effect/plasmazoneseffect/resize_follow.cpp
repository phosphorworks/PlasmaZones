// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// The resize follow: during an interactive resize of a scrolling strip
// column, the other columns of its strip move with the edges of the resized
// window, as a paint offset (compositor/resizefollow.h). This file is the
// KWin side: which windows follow, the frames they follow, and the hand-over
// to the strip's batch after the release.
//
// The timeline of one resize:
// 1. The resize starts (windowStartUserMovedResized): the columns of the
//    resized window's strip that are wholly before or after it follow.
// 2. Each frame the resized window commits moves them (the frame watch). The
//    committed frame, not KWin's request: a client that keeps another size
//    than the one it was sent is followed at the size it keeps.
// 3. The resize hold drains (the client answered the size it was released at,
//    or the ack deadline passed): the offsets are held, and the drain reports
//    the resize to the daemon.
// 4. The strip's batch places each column (TilingHandler's batch apply). The
//    batch first notes where each held column is painted. After its apply,
//    the held offset decays on the profile of the column's new leg, from
//    where the column was painted (see ResizeFollow). A leg from the
//    committed frame takes the whole offset. A placement without a leg, or
//    one that moves the paint by itself (a park relocation, an arrival from
//    an edge), takes the rest. A column that the batch does not place by the
//    hand-over deadline decays on the animator's profile.
// When the resized window closes during the resize, the offsets decay at once.
// Escape restores the start frame, and the offsets decay at once.

#include "plasmazoneseffect.h"
#include "compositor/effectlogging.h"
#include "compositor/resizefollow.h"
#include "compositor/windowanimator.h"
#include "handlers/navigationhandler.h"
#include "tilinghandler/tilinghandler.h"

#include <effect/effecthandler.h>

#include <QPointer>
#include <QTimer>

namespace PlasmaZones {

namespace {

/// How long the held offsets wait for the strip's batch, in milliseconds.
/// The daemon relays out at once after the resize report, so the batch is a
/// round trip away. A resize that changes nothing in the strip sends no batch,
/// and the offsets then decay at this deadline.
constexpr int kHandOverDeadlineMs = 500;
/// How many deadlines an offset that a batch carries waits for that batch to apply it. A cascade applies
/// one entry each stagger interval, 40 ms by default and 200 ms at most. 20 rounds (10 s) let a strip of 50
/// columns at the slowest interval place every column. A batch that a newer one superseded never applies
/// its entries, and the offset then decays at the cap.
constexpr int kHandOverDeadlineRounds = 20;

} // namespace

void PlasmaZonesEffect::beginResizeFollow(KWin::EffectWindow* w)
{
    disconnect(m_resizeFollowWatch);
    ++m_resizeFollowGeneration;
    m_resizeFollowSubject = nullptr;
    // begin() and releaseAll() below hand over every offset still held, so
    // no batch waits for them.
    m_resizeFollowNotes.clear();
    const PhosphorAnimation::Profile& handOver = m_windowAnimator->profile();
    // Only a scrolling strip has columns that a resize moves. A resize of a
    // window that no strip holds hands over what an earlier follow still holds.
    const QString windowId = w ? getWindowId(w) : QString();
    const QString screenId = windowId.isEmpty() || !m_tilingHandler->hasScrollingScreens()
        ? QString()
        : m_tilingHandler->scrollTrackedScreenFor(windowId);
    KWin::LogicalOutput* const output = screenId.isEmpty() ? nullptr : outputForScreenId(screenId);
    if (!output || m_navigationHandler->isWindowFloating(windowId) || !KWin::effects) {
        m_resizeFollow->releaseAll(handOver);
        return;
    }
    const QString strip = m_tilingHandler->stripKeyFor(screenId);
    const bool vertical = m_tilingHandler->scrollAxisForScreen(screenId) == PhosphorProtocol::ScrollAxis::Vertical;
    const QRectF start = w->frameGeometry();
    const ResizeFollowDecisions::Extent startExtent = ResizeFollowDecisions::extentAlong(start, vertical);
    QVector<ResizeFollow::Member> members;
    const auto windows = KWin::effects->stackingOrder();
    for (KWin::EffectWindow* other : windows) {
        if (other == w) {
            continue;
        }
        const ScrollManagedAnswer managed = scrollManagedFor(other);
        if (managed.output != output || managed.strip != strip) {
            continue;
        }
        // Where the column is on the strip: a parked column is committed off
        // every output and drawn at its strip position, and its side is read
        // there. A window parked with no strip position (a hidden tab) is not
        // painted, and its park says nothing about its side.
        const QString otherId = getWindowId(other);
        if (m_tilingHandler->atScrollPark(other) && !m_scrollVisualDelta.contains(otherId)) {
            continue;
        }
        QRectF at = other->frameGeometry();
        at.translate(scrollVisualTranslationFor(otherId, at));
        const auto side = ResizeFollowDecisions::sideOf(ResizeFollowDecisions::extentAlong(at, vertical), startExtent);
        if (side != ResizeFollowDecisions::Side::None) {
            members.append({other, otherId, side});
        }
    }
    m_resizeFollow->begin(output, vertical, start, members, handOver);
    qCDebug(lcEffect) << "Resize follow of" << windowId << "on strip" << strip << ":" << members.size()
                      << "columns follow";
    if (members.isEmpty()) {
        return;
    }
    m_resizeFollowSubject = w;
    m_resizeFollowWatch = connect(w, &KWin::EffectWindow::windowFrameGeometryChanged, this,
                                  [this, safeW = QPointer<KWin::EffectWindow>(w)]() {
                                      if (safeW) {
                                          m_resizeFollow->track(safeW->frameGeometry());
                                      }
                                  });
}

void PlasmaZonesEffect::freezeResizeFollow(bool canceled)
{
    disconnect(m_resizeFollowWatch);
    m_resizeFollowSubject = nullptr;
    if (!m_resizeFollow->isTracking()) {
        return;
    }
    m_resizeFollow->freeze();
    if (canceled) {
        // KWin put the window back at once. The columns go back by the
        // animator's own motion, as a leg back to their frames would.
        m_resizeFollow->releaseAll(m_windowAnimator->profile());
        return;
    }
    armResizeFollowDeadline(1);
}

quint64 PlasmaZonesEffect::noteResizeFollowBases(const QVector<KWin::EffectWindow*>& carried)
{
    const quint64 serial = ++m_resizeFollowBatchSerial;
    if (!m_resizeFollow->isActive()) {
        return serial;
    }
    for (KWin::EffectWindow* w : carried) {
        if (w && m_resizeFollow->holds(w)) {
            m_resizeFollowNotes.insert(w, ResizeFollowNote{serial, resizeFollowBaseFor(w), {}, std::nullopt});
        }
    }
    return serial;
}

void PlasmaZonesEffect::noteResizeFollowPrologue(quint64 serial)
{
    // Only this batch's notes: a note of an earlier batch still waiting on
    // its stagger timer measures its own apply.
    for (auto it = m_resizeFollowNotes.begin(); it != m_resizeFollowNotes.end(); ++it) {
        if (it->serial == serial && !it->preApply) {
            it->prologueShift = resizeFollowBaseFor(it.key()) - it->base;
        }
    }
}

void PlasmaZonesEffect::noteResizeFollowPreApply(KWin::EffectWindow* w, quint64 serial)
{
    if (const auto it = m_resizeFollowNotes.find(w); it != m_resizeFollowNotes.end()) {
        it->preApply = resizeFollowBaseFor(w);
    } else if (m_resizeFollow->holds(w)) {
        // The batch began while the follow still tracked, so its prologue had
        // no offset of this window to account for.
        const QPointF base = resizeFollowBaseFor(w);
        m_resizeFollowNotes.insert(w, ResizeFollowNote{serial, base, {}, base});
    }
}

void PlasmaZonesEffect::dropResizeFollowNote(KWin::EffectWindow* w, quint64 serial)
{
    if (const auto it = m_resizeFollowNotes.constFind(w);
        it != m_resizeFollowNotes.constEnd() && it->serial == serial) {
        m_resizeFollowNotes.erase(it);
    }
}

QPointF PlasmaZonesEffect::resizeFollowBaseFor(KWin::EffectWindow* w) const
{
    // The terms the paint adds (paintWindow): the animator's rect, the park
    // relocation against the committed frame, and the view offset. The
    // follow's own offset is left out.
    const QRectF frame = w->frameGeometry();
    QPointF base = m_windowAnimator->currentValue(w, frame).topLeft();
    const QPoint relocation = scrollVisualTranslationFor(getWindowId(w), frame);
    base += QPointF(relocation.x(), relocation.y());
    return base + scrollViewOffsetFor(w) - m_resizeFollow->offsetFor(w);
}

void PlasmaZonesEffect::handOverResizeFollow(KWin::EffectWindow* w)
{
    if (!w) {
        return;
    }
    const std::optional<ResizeFollowNote> note =
        m_resizeFollowNotes.contains(w) ? std::optional<ResizeFollowNote>(m_resizeFollowNotes.take(w)) : std::nullopt;
    if (!m_resizeFollow->holds(w)) {
        return;
    }
    // Parked off every output with no relocation: it is not painted.
    if (w->isDeleted() || (m_tilingHandler->atScrollPark(w) && !m_scrollVisualDelta.contains(getWindowId(w)))) {
        m_resizeFollow->forget(w);
        return;
    }
    // How far the batch moved the paint of the window, without the offset:
    // its view legs in the prologue, then its own apply. The apply part is
    // measured from just before the apply, because a cascade applies the
    // window some stagger intervals after the prologue.
    QPointF moved;
    if (note && note->preApply) {
        moved = note->prologueShift + (resizeFollowBaseFor(w) - *note->preApply);
    }
    // The leg the batch just started, or retargeted, sets the curve, so the
    // two parts of the motion add up to one leg. A window the batch did not
    // give a leg has its offset decay on the animator's profile, as a leg
    // back to its frame would.
    const auto* leg = m_windowAnimator->animationFor(w);
    m_resizeFollow->release(w, leg ? leg->spec().profile : m_windowAnimator->profile(), moved);
}

void PlasmaZonesEffect::noteResizeRelayout(KWin::EffectWindow* w)
{
    ++m_resizeRelayoutGeneration;
    m_resizeRelayoutWindow.clear();
    // Only a tiled column of a strip has a relayout that carries view travel.
    // A floating window, or one that no strip holds, gets no batch for its
    // resize, and a later batch must not take its mark.
    const QString windowId = w ? getWindowId(w) : QString();
    if (windowId.isEmpty() || !m_tilingHandler->hasScrollingScreens()
        || m_tilingHandler->scrollTrackedScreenFor(windowId).isEmpty()
        || m_navigationHandler->isWindowFloating(windowId)) {
        return;
    }
    m_resizeRelayoutWindow = w;
    // A resize that changes nothing in the strip sends no batch: the mark
    // goes at the hand-over deadline, as the offsets that no batch carries do.
    QTimer::singleShot(kHandOverDeadlineMs, this, [this, generation = m_resizeRelayoutGeneration]() {
        if (m_resizeRelayoutGeneration == generation) {
            m_resizeRelayoutWindow.clear();
        }
    });
}

void PlasmaZonesEffect::armResizeFollowDeadline(int round)
{
    QTimer::singleShot(kHandOverDeadlineMs, this, [this, round, generation = m_resizeFollowGeneration]() {
        if (m_resizeFollowGeneration != generation) {
            return;
        }
        bool waiting = false;
        for (KWin::EffectWindow* w : m_resizeFollow->heldWindows()) {
            if (round < kHandOverDeadlineRounds && m_resizeFollowNotes.contains(w)) {
                // A batch carries it and has not applied it yet (a cascade).
                waiting = true;
                continue;
            }
            m_resizeFollowNotes.remove(w);
            m_resizeFollow->release(w, m_windowAnimator->profile());
        }
        if (waiting) {
            armResizeFollowDeadline(round + 1);
        }
    });
}

} // namespace PlasmaZones
