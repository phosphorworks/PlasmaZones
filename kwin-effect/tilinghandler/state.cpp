// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// Screen and behavior state for TilingHandler, most of it published BY the
// daemon and consumed by the effect: which screens the daemon manages, which
// of those run the scrolling engine, the active layout per screen, and the
// daemon-resolved scroll behaviors (the focus-follows-mouse, straddler-crop
// and strip-axis screen sets, plus the per-WINDOW set naming what the
// focus-follows-mouse scroll cap refuses). That state is per-session and is
// dropped on daemon loss.
//
// Other state lives here because its writers sit beside those sets, and it
// keeps other lifetimes:
//  - the focus-follows-mouse and wheel-focus settings, mirrored from the
//    daemon's settings fetch and kept across a daemon loss;
//  - the strip epochs (slotStripContextChanged) and the strip-scoped state an
//    epoch change retires (retireStripScopedState, dropStripMotion), the
//    epochs cleared only at the successor's bring-up (clearPerSessionDaemonState);
//  - the effect's own bookkeeping the managed set gates: tiled membership
//    (clearTiledTracking) and the autotile centering targets
//    (dropCenteringTarget, clearCenteringTargetsForTeardown), and the
//    per-window scroll companions every untrack sheds (dropScrollCompanions).
//
// The shared hazard: the managed set, the scrolling set and the active
// layouts arrive on independent D-Bus signals with no ordering guarantee
// between them, so any predicate reading two of them can see a transient
// disagreement. isScrollingScreen and scrollingScreenIntersection answer over
// the intersection for that reason; hasScrollingScreens and
// scrollTrackedScreenFor read the raw scrolling set deliberately.
//
// Split out of this file: monocle and windowed-fullscreen ownership
// (windowedfullscreen.cpp), pre-tile geometry (pretilegeometry.cpp),
// eligibility plus float shed (floatcleanup.cpp), and the wheel-chord dispatch
// (wheelchord.cpp). The wheel SETTINGS stay here with the other daemon-fed
// state; only the chord that reads them moved.

#include "tilinghandler.h"
#include "stripretire.h"
#include "compositor/scrollbehaviourparse.h"
#include "compositor/stripviewanimator.h"
#include "plasmazoneseffect/plasmazoneseffect.h"
#include "compositor/effectlogging.h"

#include <PhosphorCompositor/ScrollDecisions.h>
#include <PhosphorCompositor/StripKeys.h>
#include <PhosphorProtocol/ServiceConstants.h>

#include <core/output.h>
#include <effect/effecthandler.h>
#include <effect/effectwindow.h>

#include <QDBusVariant>
#include <QHash>
#include <QList>
#include <QLoggingCategory>
#include <QMetaType>
#include <QPointer>
#include <QVariant>

#include <optional>
#include <utility> // std::as_const over the collected sets and lists, std::exchange on the seed

namespace PlasmaZones {

namespace ScrollDecisions = PhosphorCompositor::ScrollDecisions;
namespace StripKeys = PhosphorCompositor::StripKeys;

void TilingHandler::clearTiledTracking()
{
    // Bookkeeping only. Physical title-bar restores are the
    // DecorationManager's job — teardown callers pair this with
    // DecorationManager::restoreAll().
    for (const QString& wid : m_effect->m_placement.windowsIn(PlacementMode::Tiled)) {
        m_shared.clearWindowTiledAllScreens(wid);
    }
    m_effect->m_placement.forgetAll(PlacementMode::Tiled);
    // The tile cascade's completion (untile diff, raises, decorations) checks
    // only the global epoch, so a teardown bumps it here too; the successor's
    // bring-up bumps it again, harmlessly (F405). No announce of the dead
    // session will settle a switch the effect saw, so the ledger goes too.
    ++m_tileStaggerGeneration;
    m_switchAnnounce = {};
    // The screen set belongs to the daemon session that published it. Both
    // callers (daemon loss, effect teardown) mean that session is gone, and
    // keeping the set let stale membership answer isManagedScreen until the
    // next bring-up reply. With it cleared the bring-up starts from an empty
    // set, so every published screen reads as added; the removed-screen work
    // is done by the teardown's own restores.
    //
    // This write takes the named teardown exemption from the
    // scrollingScreenIntersection snapshot/compare/invalidate contract (see
    // the header) — it is valid only while every caller is a teardown.
    m_managedScreens.clear();
    m_shared.setManagedScreens({});
}

QHash<QString, QRect> TilingHandler::unparkStripColumnsForTeardown()
{
    QHash<QString, QRect> targets;
    if (!KWin::effects) {
        return targets;
    }
    // Collected first: the apply below changes frames, and a frame change can
    // reach handlers that edit the maps read here. A guarded pointer, because
    // an apply emits into effect handlers at once (see setScrollingScreens).
    QList<std::pair<QPointer<KWin::EffectWindow>, QRect>> moves;
    for (KWin::EffectWindow* w : KWin::effects->stackingOrder()) {
        if (!w || w->isDeleted() || !m_effect->shouldHandleWindow(w)) {
            continue;
        }
        const QString windowId = m_effect->getWindowId(w);
        // Only a column the strip put there. A window the user moved off
        // screen has no strip record, and stays where the user put it.
        const auto commanded = m_effect->m_scrollCommandedRects.constFind(windowId);
        const bool stripColumn = isTiledWindow(windowId) || m_effect->m_scrollVisualDelta.contains(windowId)
            || m_effect->m_scrollOfferedColumn.contains(windowId)
            || (commanded != m_effect->m_scrollCommandedRects.constEnd() && commanded->parked);
        const QRect frame = w->frameGeometry().toRect();
        if (!stripColumn || !rectAtScrollPark(frame)) {
            continue;
        }
        QString screenId = scrollStripScreenFor(windowId);
        if (screenId.isEmpty()) {
            screenId = m_notifiedWindowScreens.value(windowId);
        }
        const KWin::LogicalOutput* output = screenId.isEmpty() ? nullptr : m_effect->outputForScreenId(screenId);
        if (!output) {
            output = m_effect->windowOutput(w);
        }
        if (!output) {
            continue;
        }
        const QRect outputArea = QRect(output->geometry());
        const QRect workArea = KWin::effects->clientArea(KWin::MaximizeArea, output).toRect();
        const QRect freeFrame =
            screenId.isEmpty() ? QRect() : preTileRestoreRectFor(windowId, screenId, QRectF(frame)).toRect();
        moves.append({w, ScrollDecisions::unparkRectAfterDaemonLoss(frame, freeFrame, outputArea, workArea)});
    }
    for (const auto& [w, rect] : std::as_const(moves)) {
        if (!w || w->isDeleted()) {
            continue;
        }
        const QString windowId = m_effect->getWindowId(w);
        if (!windowId.isEmpty()) {
            targets.insert(windowId, rect);
        }
        qCInfo(lcEffect) << "Teardown: moving parked column" << windowId << "from" << w->frameGeometry() << "to"
                         << rect;
        const auto applyGuard = m_effect->geometryApplyScope();
        m_effect->applyWindowGeometry(w, rect, /*allowDuringDrag=*/false, /*skipAnimation=*/true);
    }
    return targets;
}

void TilingHandler::setFocusFollowsMouse(bool enabled)
{
    m_focusFollowsMouse = enabled;
    if (ffmOffEverywhere()) {
        // handleCursorMoved disarms the suppression latch at its
        // off-everywhere bail, but only on the next pointer move, so a latch
        // set just before the setting was turned off would keep its anchor
        // through a stretch with no pointer motion and swallow the first move
        // after FFM is turned back on. The latch is shared across both modes,
        // so it clears only when NO screen can focus-follow, which is the
        // ffmOffEverywhere predicate, per-screen scrolling membership included.
        m_ffmSuppressPending = false;
    }
}

void TilingHandler::setWheelFocusEnabled(bool enabled)
{
    if (m_wheelFocusEnabled == enabled) {
        return;
    }
    m_wheelFocusEnabled = enabled;
    // Nothing to re-register. The chords are matched per axis event in
    // handleWheelChord, reached from ScrollOverhangInputFilter and, while the
    // tab-pill interception is held, from PlasmaZonesEffect::pointerAxis; it
    // re-reads this flag on every event, so turning the setting off stops the
    // very next event being claimed.
}

void TilingHandler::setWheelFocusInverted(bool inverted)
{
    if (m_wheelFocusInverted == inverted) {
        return;
    }
    m_wheelFocusInverted = inverted;
    // Read at match time to pick a direction, like m_wheelFocusEnabled.
}

void TilingHandler::setWheelFocusTriggers(const QVector<PhosphorCompositor::ParsedTrigger>& triggers)
{
    if (m_wheelFocusTriggers == triggers) {
        return;
    }
    m_wheelFocusTriggers = triggers;
    // A real rebind ends whatever gesture was in flight: the banked sub-notch
    // remainder belongs to the chord the user just replaced.
    resetWheelAccumulators();
}

void TilingHandler::setWheelViewTriggers(const QVector<PhosphorCompositor::ParsedTrigger>& triggers)
{
    if (m_wheelViewTriggers == triggers) {
        return;
    }
    m_wheelViewTriggers = triggers;
    resetWheelAccumulators();
}

bool TilingHandler::isManagedScreen(const QString& screenId) const
{
    return m_managedScreens.contains(screenId);
}

bool TilingHandler::scrollTabInterceptionHeld() const
{
    return m_scrollTabCursorOverridden;
}

void TilingHandler::slotScrollEffectBehaviourChanged(const QVariantMap& behaviour)
{
    applyScrollEffectBehaviour(behaviour);
}

void TilingHandler::applyScrollEffectBehaviour(const QVariantMap& behaviour)
{
    // Any apply voids in-flight property replies, identical map or not — the
    // writer is always newer than a reply dispatched earlier (the
    // setScrollingScreens shape; see the m_scrollEffectBehaviourGeneration
    // doc). Before the change gate for the same reason the twin bumps first.
    ++m_scrollEffectBehaviourGeneration;
    // The daemon publishes the whole map every time (never a delta), so a
    // straight replace is correct even if a previous signal was missed.
    //
    // Boundary validation, mirroring slotActiveLayoutsChanged: this map
    // crosses D-Bus from another process, and every key of it decides
    // compositor behavior (focus stealing, forced composition, which way the
    // strip slides). An a{sv} value arrives either already demarshalled (the
    // property Get path, which qdbus_cast unwraps) or still wrapped in a
    // QDBusVariant (a signal delivered without a registered argument type).
    // parseIdList unwraps one level before its type test; without that every
    // live update would read as malformed: focus-follows-mouse and crop would
    // fall to empty, the axis would freeze at its last good membership, and
    // each apply would log a warning. Empty screen ids are dropped: no window
    // resolves to one, and they only defeat the change gate below. A wire
    // regression is warned about rather than being indistinguishable from a
    // legitimately-off session.
    //
    // The return is OPTIONAL so the three keys can take different directions
    // on a MALFORMED value (as opposed to an absent one, which is a legitimate
    // publish and reads as an empty set for all three). Empty is the safe
    // direction for focus-follows-mouse and crop — both are behaviors that
    // simply stay off — but it is the WRONG direction for the axis, where it
    // silently re-lays every vertical strip horizontally on the next tile
    // batch. The axis arm below keeps the previous membership instead.
    //
    // The parse itself lives in compositor/scrollbehaviourparse.h so its
    // three-way contract is unit-tested — an on-screen failure here is
    // silent, which is why the contract must not rest on this file alone.
    QStringList parseWarnings;
    const auto toSet = [&parseWarnings](const QVariant& raw, QLatin1StringView key) {
        return ScrollBehaviourParse::parseIdList(raw, key, parseWarnings);
    };
    // One spelling per key, shared with the daemon's producer through
    // PhosphorProtocol, so the lookup and its diagnostic label cannot drift.
    using PhosphorProtocol::Service::ScrollBehaviourKey::CropStraddlers;
    using PhosphorProtocol::Service::ScrollBehaviourKey::FocusFollowsMouse;
    using PhosphorProtocol::Service::ScrollBehaviourKey::VerticalAxis;
    const QSet<QString> ffm = toSet(behaviour.value(FocusFollowsMouse), FocusFollowsMouse).value_or(QSet<QString>());
    const QSet<QString> crop = toSet(behaviour.value(CropStraddlers), CropStraddlers).value_or(QSet<QString>());
    // Membership: a screen IN the list runs its strip vertically. An ABSENT
    // key reads as an empty set, which means horizontal everywhere — that is
    // what the daemon publishes on a session with no vertical strip.
    //
    // A MALFORMED value keeps the CURRENT membership rather than emptying it.
    // The two siblings can fail to an empty set because empty means their
    // behavior is off; this one has no off, and empty means "horizontal",
    // which is an active claim about geometry the engine has already committed
    // the other way. Falling to it would shear every vertical strip for the
    // rest of the session with no batch coming to correct it, and the last
    // good membership is a strictly better guess than the historical default.
    const QSet<QString> verticalAxis =
        toSet(behaviour.value(VerticalAxis), VerticalAxis).value_or(m_scrollVerticalAxisScreens);
    // The parser collects rather than logs (it is a headless-tested pure
    // function); the warnings reach the journal here, once per apply.
    for (const QString& warning : std::as_const(parseWarnings)) {
        qCWarning(lcEffect).noquote() << warning;
    }
    // Seeded BEFORE the change gate, the m_activeLayoutsSeeded shape: an
    // identical map is still a real map, and the daemon's first publish is
    // legitimately all-empty on a session with no scrolling screen. Gating the
    // flag would leave blocksDirectScanout permanently falling back to the
    // global setting there.
    //
    // The first seed of a session also releases the answers the committed-size
    // report deferred for want of an axis map (reportStripCommit). The walk is
    // queued, so it reads the axis set this function writes below, on either
    // side of its change gate (F138).
    if (!std::exchange(m_scrollEffectBehaviourSeeded, true)) {
        m_effect->scheduleColumnAnswerCatchUp();
    }
    m_scrollFocusFollowsMouseScreens = ffm;
    // This write can take the LAST focus-follows-mouse screen away while the
    // autotile global was already off. handleCursorMoved would disarm the
    // latch on the next pointer move, but a latch armed by an engine-driven
    // strip move with no pointer motion since would keep its stale anchor and
    // swallow the first move after the rule turns FFM back on, so it is
    // cleared here.
    if (ffmOffEverywhere()) {
        m_ffmSuppressPending = false;
    }
    // BOTH sets take part in the gate. Testing crop alone would drop an
    // axis-only change on the floor — which is exactly what a monitor rotation
    // produces when the crop membership happens not to move, and it would
    // leave the effect sliding the strip along the old axis with no batch
    // coming to correct it. (The repaint below is for crop; the axis half takes
    // it defensively.)
    const bool cropChanged = crop != m_scrollCropStraddlerScreens;
    const bool axisChanged = verticalAxis != m_scrollVerticalAxisScreens;
    if (!cropChanged && !axisChanged) {
        return;
    }
    // Screens whose axis MEMBERSHIP flipped, captured before the write below
    // consumes the old set. Consumed after the write, but derived here.
    const QSet<QString> axisFlipped =
        (verticalAxis - m_scrollVerticalAxisScreens) + (m_scrollVerticalAxisScreens - verticalAxis);
    m_scrollCropStraddlerScreens = crop;
    m_scrollVerticalAxisScreens = verticalAxis;
    // An axis flip landing MID-LEG must cancel that screen's view spring and
    // armed strip pass, the setScrollingScreens teardown shape: the painted
    // axis lives in StripViewAnimator's per-strip stamp, which only its two
    // delta entry points (applyBatchDelta, applyImmediateDelta) rewrite, and
    // both return early on a ZERO delta, so the flip's own re-layout batch (a
    // reflow, not a scroll) never restamps it. Without this the stale leg keeps sliding the strip along
    // the axis the screen no longer has until the next genuine scroll.
    for (const QString& flippedScreen : axisFlipped) {
        dropStripMotion(flippedScreen);
    }
    // The crop set gates blocksDirectScanout, which KWin re-evaluates only on
    // a composited frame, so a change repaints to take effect without waiting
    // for incidental damage (the strip's geometry did not necessarily move and
    // no tile batch is guaranteed). The paint clip does not read it.
    //
    // The axis set is NOT read by the paint path — StripViewAnimator holds the
    // per-strip stamp that offsetFor and the shader pass answer from. It is
    // damaged here anyway, defensively: an axis change means the daemon has
    // re-resolved a screen's layout, and a full repaint on that is cheap
    // against getting it wrong. Do not cite this repaint as evidence the set
    // is painted state; the teardown clear deliberately has no such bookend
    // for exactly that reason.
    //
    // The focus-follows-mouse set needs no bookend; it is read fresh on the
    // next pointer move.
    if (KWin::effects) {
        KWin::effects->addRepaintFull();
    }
}

void TilingHandler::slotScrollFocusScrollBlockedWindowsChanged(const QStringList& windowIds)
{
    applyScrollFocusScrollBlockedWindows(windowIds);
}

void TilingHandler::applyScrollFocusScrollBlockedWindows(const QStringList& windowIds)
{
    // Bumped before the assignment, the applyScrollEffectBehaviour shape: an
    // identical list is still a real write, and it still proves this state is
    // newer than any property reply dispatched earlier.
    ++m_scrollFocusScrollBlockedGeneration;
    // No parse contract to honor here, unlike the behavior map: this is a
    // typed `as` on its own property, so the live signal's QStringList slot and
    // the bring-up reply's type test refuse anything that is not a string list,
    // and an empty list is the only "nothing" this can be. Empty ids are dropped
    // for the same reason the map's parser drops them — no window resolves to
    // one, and they would only defeat the change gate below.
    QSet<QString> next;
    next.reserve(windowIds.size());
    for (const QString& id : windowIds) {
        if (!id.isEmpty()) {
            next.insert(id);
        }
    }
    if (next == m_scrollFocusScrollBlockedWindows) {
        return;
    }
    m_scrollFocusScrollBlockedWindows = next;
    // Deliberately no repaint and no latch touch. The set is read once per
    // pointer event in handleCursorMoved and feeds no painted state, so there
    // is nothing on screen to invalidate; and unlike the focus-follows-mouse
    // membership it cannot change whether ANY screen can focus-follow, so
    // ffmOffEverywhere cannot flip here and the suppression latch stays as it
    // is.
}

void TilingHandler::clearScrollingScreensForTeardown()
{
    ++m_scrollingScreensGeneration;
    m_scrollingScreensSeeded = false;
    m_scrollingScreens.clear();
    m_shared.setScrollingScreens({});
    // The behavior sets belong to the same dead session, and all of
    // them outlive it if they are not cleared here: a stale crop entry
    // keeps forcing composition session-wide, a stale
    // focus-follows-mouse entry answers for a screen the new daemon may
    // not run the scrolling engine on at all, a stale vertical-axis
    // entry answers Vertical for a screen the new daemon may lay out
    // horizontally, and the scroll-cap block list — which arrives on
    // its own property and is keyed by window rather than by screen —
    // would keep refusing focus for windows whose strip is gone.
    clearScrollEffectBehaviourForTeardown();
    // The wheel chords need no teardown of their own. They are matched
    // per event against the (now empty) scrolling-screen set rather than
    // registered with the compositor, so a dead session simply stops
    // matching and every axis event passes straight through.
}

void TilingHandler::clearScrollEffectBehaviourForTeardown()
{
    // Bumped for the same reason both sibling teardowns bump theirs: a Get
    // dispatched by the dying session can still land after this clear, and the
    // fetch replies gate on nothing but these counters. Without the bumps a
    // reply passes its guards and repopulates the sets from the dead session,
    // which is exactly what this function exists to prevent. Both channels
    // need one, because the blocked-window list has its own property and so
    // its own in-flight reply.
    ++m_scrollEffectBehaviourGeneration;
    ++m_scrollFocusScrollBlockedGeneration;
    m_scrollEffectBehaviourSeeded = false;
    m_scrollFocusFollowsMouseScreens.clear();
    // Cleared with the set it caps: a block list outliving the session that
    // published it would refuse focus for windows whose strip is gone.
    m_scrollFocusScrollBlockedWindows.clear();
    if (ffmOffEverywhere()) {
        // Same latch reasoning as the apply above — the dead session's set was
        // the last thing keeping FFM alive anywhere, and its anchor names a
        // cursor position from before the teardown.
        m_ffmSuppressPending = false;
    }
    // ABOVE the crop early return, not after it: cropping is off by default,
    // so an all-empty crop set is the common case and a clear appended at the
    // tail would never run there — the axis set would outlive the session that
    // published it and answer Vertical for a screen the next daemon may run
    // horizontally. No repaint bookend of its own, unlike the crop set: the
    // axis the paint path reads is StripViewAnimator's per-output copy, not
    // this set, and no batch lands with the daemon gone, so the painted half
    // is StripViewAnimator::reset()'s to undo.
    m_scrollVerticalAxisScreens.clear();
    if (m_scrollCropStraddlerScreens.isEmpty()) {
        return;
    }
    m_scrollCropStraddlerScreens.clear();
    // The same bookend the live apply takes: blocksDirectScanout reads this
    // set and is re-evaluated only on a composited frame.
    if (KWin::effects) {
        KWin::effects->addRepaintFull();
    }
}

void TilingHandler::slotScrollingScreensChanged(const QStringList& screenIds, bool isContextSwitch,
                                                const QStringList& leavingToAutotile)
{
    // The set is an input to ruleQuery's Mode stamp AND the trigger of the
    // engine flip inside the tiling union (setScrollingScreens). Rule verdicts
    // are memoized per window: on an autotile↔scrolling flip the union does
    // not move, so slotScreensChanged never invalidates anything and a `Mode
    // Equals "scrolling"` rule would keep its stale verdict. The switch flag
    // and the screens leaving for autotile tell that flip from a switch and
    // from a move out of the union. Empty ids are dropped at this boundary like
    // the sibling slots' (nonEmptyIdSet).
    setScrollingScreens(ScrollDecisions::nonEmptyIdSet(screenIds), /*announceFlipped=*/true, isContextSwitch,
                        ScrollDecisions::nonEmptyIdSet(leavingToAutotile));
}

void TilingHandler::slotStripContextChanged(const QString& screenId, const QString& epoch, const QString& debugLabel)
{
    if (screenId.isEmpty()) {
        // Boundary validation, like every sibling slot in this file. An empty
        // id is not merely useless here, it is destructive: the retire selects
        // windows by comparing a screen id against a QHash::value lookup that
        // answers an empty QString for anything unrecorded, so "" would match
        // every untracked window and drop its relocation.
        qCWarning(lcEffect) << "stripContext: dropping announcement with an empty screen id";
        return;
    }
    const auto it = m_stripEpochByScreen.constFind(screenId);
    const bool known = it != m_stripEpochByScreen.constEnd();
    if (known && *it == epoch) {
        return;
    }
    m_stripEpochByScreen.insert(screenId, epoch);
    if (!known) {
        // FIRST epoch for this screen. Nothing was retained under a previous
        // strip, so there is nothing to retire — and retiring here would throw
        // away the state a batch that raced ahead of this announcement just
        // established. Record and return.
        qCDebug(lcStripDiag) << "strip context: first epoch for" << screenId << debugLabel;
        return;
    }
    qCDebug(lcStripDiag) << "strip context: retiring strip state for" << screenId << "->" << debugLabel;
    retireStripScopedState(screenId);
}

void TilingHandler::applyStripEpochs(const QVariantMap& epochs, const QHash<QString, QString>& epochsAtDispatch)
{
    for (auto it = epochs.constBegin(); it != epochs.constEnd(); ++it) {
        const QString& screenId = it.key();
        if (it.value().typeId() != QMetaType::QString || it.value().toString().isEmpty()) {
            qCWarning(lcEffect) << "Strip epochs: ignoring a malformed epoch for" << screenId;
            continue;
        }
        // A live announcement that landed after the dispatch is at least as
        // new as this reply, so the reply leaves that screen alone.
        const auto now = m_stripEpochByScreen.constFind(screenId);
        const auto then = epochsAtDispatch.constFind(screenId);
        const bool hadThen = then != epochsAtDispatch.constEnd();
        const bool hasNow = now != m_stripEpochByScreen.constEnd();
        if (hadThen != hasNow || (hasNow && *now != *then)) {
            continue;
        }
        // The same rule as a live announcement. A screen with no epoch yet
        // records this one, and a screen whose epoch differs missed a switch
        // and retires.
        slotStripContextChanged(screenId, it.value().toString(), QStringLiteral("bring-up seed"));
    }
}

QString TilingHandler::stripKeyFor(const QString& screenId) const
{
    KWin::LogicalOutput* const out = m_effect->outputForScreenId(screenId);
    return StripKeys::stripKey(screenId, out ? m_effect->outputScreenId(out) : QString());
}

QRect TilingHandler::stripScreenRect(const QString& screenId) const
{
    KWin::LogicalOutput* const out = m_effect->outputForScreenId(screenId);
    if (!out) {
        return QRect();
    }
    return StripKeys::screenRect(
        screenId, QRect(out->geometry()),
        m_effect->m_virtualScreenDefs.value(PhosphorIdentity::VirtualScreenId::extractPhysicalId(screenId)));
}

bool TilingHandler::dropStripMotion(const QString& screenId)
{
    KWin::LogicalOutput* const out = m_effect->outputForScreenId(screenId);
    if (!out) {
        return false;
    }
    // Both halves, as at every site that drops a strip's motion: the spring
    // alone leaves an armed transition leg running with the OUTGOING strip's
    // parameters. The whole output is damaged, not the strip's rect: a column
    // and its tab pills are each cut at the strip's virtual screen (F1059),
    // but a screen can leave the scrolling set because its virtual screens
    // were redefined, and stripScreenRect then answers from the new
    // definitions, not the rect the leg drew in (F1115).
    const QString strip = stripKeyFor(screenId);
    m_effect->cancelTouchpadGesture();
    m_effect->m_stripTransition.stripRemoved(strip);
    m_effect->m_stripViewAnimator->forgetStrip(strip);
    if (KWin::effects) {
        KWin::effects->addRepaint(KWin::Rect(out->geometry()));
    }
    return true;
}

void TilingHandler::retireStripScopedState(const QString& screenId)
{
    // THE RETIRE-SET RULE IS ON THIS FUNCTION'S DECLARATION. Read it before
    // adding or removing anything here. The short form: retire an entry when
    // what invalidates it is the STRIP changing; keep it when what invalidates
    // it is the CLIENT responding or the window dying. Which relocations go is
    // StripRetire::retireForStripChange (stripretire.h, unit-tested), which
    // also keeps the client negotiation maps.
    const bool droppedAny = StripRetire::retireForStripChange(
        StripRetire::WindowStripMaps<ScrollVisualPlacement, ScrollCommandedRect, ScrollOfferedColumn>{
            m_effect->m_scrollVisualDelta, m_effect->m_scrollCommandedRects, m_effect->m_scrollOfferedColumn},
        m_notifiedWindowScreens, m_effect->m_placement, screenId);
    // The strip's view spring is strip-scoped for the same reason and is the
    // other half of a parked column's drawn position: its offset accumulated
    // from the OUTGOING strip's travel, and a parked column on the incoming one
    // would be painted at its own strip position plus a stranger's offset.
    const bool stripMotionDropped = dropStripMotion(screenId);
    if (StripRetire::needsFullRepaint(stripMotionDropped, droppedAny) && KWin::effects) {
        KWin::effects->addRepaintFull();
    }
}

void TilingHandler::setScrollingScreens(const QSet<QString>& newSet, bool announceFlipped, bool isContextSwitch,
                                        const QSet<QString>& leavingToAutotile, bool markSeeded)
{
    // Any authoritative write voids in-flight property replies, identical
    // set or not — the writer is always newer than a reply dispatched
    // earlier (see the m_scrollingScreensGeneration doc).
    ++m_scrollingScreensGeneration;
    const bool becameSeeded = markSeeded && !std::exchange(m_scrollingScreensSeeded, true);
    if (!markSeeded) {
        m_scrollingScreensSeeded = false;
    }
    if (newSet == m_scrollingScreens) {
        if (becameSeeded && m_effect && m_effect->m_daemonGate.readyWindowStateProcessed
            && !m_effect->m_windowScreenInitialSyncPending) {
            reconcileRetainedScrollScreensForTiledWindows();
        }
        return;
    }
    m_effect->cancelTouchpadGesture();
    const QSet<QString> oldSet = m_scrollingScreens;

    // Engine-flip re-announce. A screen that changes tiling ENGINE while
    // staying in the union (autotile↔scrolling) never transits
    // managedScreensChanged — the union is emit-on-change and does not move —
    // so slotScreensChanged cannot demote and re-announce its windows. The
    // daemon side has already torn the old engine's state down and the new
    // engine claims an EMPTY screen: windows keep their old rects and every
    // verb on the new engine refuses. Re-announce the flipped screens'
    // windows here; the daemon routes windowOpened by the screen's current
    // mode, so the receiving engine adopts them (order-seeded from the
    // capture the daemon took during the flip). A screen entering from
    // snapping is not in m_managedScreens yet, and one leaving for snapping is
    // not in the list the daemon sends, so slotScreensChanged handles both;
    // a desktop or activity switch flips nothing (ScrollDecisions::engineFlipScreens).
    const QSet<QString> flipped =
        ScrollDecisions::engineFlipScreens(oldSet, newSet, m_managedScreens, isContextSwitch, leavingToAutotile);
    const bool announcing = announceFlipped && !flipped.isEmpty();

    // The re-announce's per-window screen ids are resolved HERE, under the
    // OLD scrolling set, and threaded into the batch. getWindowScreenId's
    // engine-authoritative override is gated on m_scrollingScreens membership
    // (via scrollTrackedScreenFor), so the moment the assignment below drops a
    // screen from the set, a parked strip column — which the strip places
    // ENTIRELY outside its own output — resolves POSITIONALLY to the output
    // nearest its park below every output, which can be a neighbor. The
    // batch would then filter it out against
    // `flipped` and never announce it, stranding the window at its parked rect
    // with neither engine owning it. The entering direction needs no such care
    // (those windows are on-canvas, so positional and override agree), but
    // resolving both under the old set keeps one rule for the whole batch.
    // Collected as QPointer: the release loops below call into the compositor
    // (setFullScreen(false), maximize(), moveResize), which emits synchronously
    // into effect handlers, so a raw pointer collected here is not safe to test
    // with isDeleted() afterwards. The re-announce takes the windows still
    // alive. announceScreens stays keyed by the raw pointer: the leaving loop
    // below reads it before any release runs, and notifyWindowsAddedBatch looks
    // it up only with a pointer from the live list built at the re-announce, so
    // a dead key is never dereferenced.
    QList<QPointer<KWin::EffectWindow>> announceWindows;
    QHash<KWin::EffectWindow*, QString> announceScreens;
    if (announcing && KWin::effects) {
        const QList<KWin::EffectWindow*> stack = KWin::effects->stackingOrder();
        announceWindows.reserve(stack.size());
        announceScreens.reserve(stack.size());
        for (KWin::EffectWindow* w : stack) {
            // Close-grabbed dying windows linger in the stacking order and
            // resolving one re-pollutes the scrubbed id caches — the same bail
            // the batch itself takes before any id lookup.
            if (w && !w->isDeleted()) {
                announceWindows.append(w);
                announceScreens.insert(w, m_effect->getWindowScreenId(w));
            }
        }
    }

    // Windowed fullscreen ends for windows on screens leaving the scrolling
    // set: their strip is gone, and the new engine's batches (which would
    // otherwise un-flag them entry by entry) skip windows it floats, so the
    // batch path alone cannot be relied on. Collected against the
    // PRE-CAPTURED screen map — the engine-authoritative override dies with
    // the assignment below, and a live resolve after it lands parked
    // columns on the wrong output (the announceScreens comment above).
    // Membership keyed iteration: the hash value is a rect, so the window's
    // screen comes from the capture, never from the hash.
    //
    // DEPENDENCY, stated rather than removed: announceScreens is populated
    // only when `announcing` is true, so this release rides the RE-ANNOUNCE
    // and not the set shrinking on its own. A change that flips no screen
    // releases nothing here: a desktop or activity switch (engineFlipScreens
    // answers empty for it), and a screen leaving the strip for snapping,
    // whose claims slotScreensChanged's removed-screen pass releases when the
    // managed set drops it. Of the two announceFlipped=false callers,
    // drainDeadSessionState runs restoreAllWindowedFullscreen,
    // restoreAllMonocleMaximized and restoreAllMaximizedToEdges before it
    // empties the set. The bring-up fetch reply in fetchScrollingScreens is
    // voided by its generation guards after any live write that follows its
    // dispatch, so it lands on the set as it stood at dispatch: the empty one
    // the drain (or a fresh effect) left, unless a live scrollingScreensChanged
    // landed between the drain and the dispatch. A future announceFlipped=false
    // caller that can reach here with a non-empty old set owes those three
    // restores, or must resolve the leaving screens independently of the announce.
    QStringList windowedFsLeavingScrolling;
    // QPointer for the reason given at announceWindows above (the shape
    // slotWindowFloatingChanged also keeps): the release loop below runs
    // releaseWindowedFullscreenState first, whose setFullScreen(false) emits
    // synchronously into effect handlers, and a raw pointer collected before
    // that is not safe to test with isDeleted() afterwards — that check is
    // undefined on a dangling pointer rather than a guard.
    QList<QPointer<KWin::EffectWindow>> maximizeClaimsLeavingScrolling;
    {
        const QSet<QString> leavingScrolling = oldSet - newSet;
        for (auto it = announceScreens.constBegin(); it != announceScreens.constEnd(); ++it) {
            if (!leavingScrolling.contains(it.value())) {
                continue;
            }
            const QString wid = m_effect->getWindowId(it.key());
            // The offered column describes a strip this window is leaving. An
            // engine flip does not move the window, so nothing else sheds it:
            // the batch apply's size-continuity block only runs for windows on
            // a SCROLLING screen, and this screen has just stopped being one.
            // Left behind, it is read again if the screen flips back, and the
            // apply then treats a column the client was never offered as
            // already answered.
            //
            // Rides the same announce enumeration the windowed-fullscreen
            // release above depends on, and inherits the same stated
            // limitation: an announceFlipped=false caller leaves this empty and
            // sheds nothing. A stale offer is not cheap: the next strip batch
            // can read the column as already answered, hand back the window's
            // held size instead of offering the column, and keep doing so until
            // the column size changes. Neither announceFlipped=false caller
            // leaves one today (the drain's per-session clear drops every offer,
            // and the bring-up reply normally lands on an empty set; see the
            // DEPENDENCY note above), which is why this is noted rather than
            // handled here.
            //
            // The other two per-window scroll companions go with it, the way
            // the teardown funnels shed all three together. Leaving
            // them behind lets a flip BACK to scrolling, before the new
            // engine's first batch, re-arm the dead session's park relocation
            // and counter-assert a rect the strip no longer owns. The
            // relocation is a paint input, so its removal carries damage.
            dropScrollCompanions(wid);
            if (m_effect->m_windowedFullscreenWindows.contains(wid)) {
                forgetWindowedFullscreen(wid);
                windowedFsLeavingScrolling.append(wid);
            }
            // The column mirror leaves with the strip for the same reason,
            // and is deferred past the scrolling-set write below on the same
            // split: releaseMaximizedToEdges moveResizes, and doing that while
            // m_scrollingScreens still names this screen would re-enter the
            // scrolling paths for a screen that is mid-flip. The destination
            // engine's first batch releases any window it TILES. A window it
            // floats (over maxWindows, excluded, minimize-floated) never gets a
            // batch entry, which is exactly the case this loop exists for.
            //
            // Monocle membership qualifies on its own, not only alongside a
            // maximize-to-edges claim. The claim table releases all three on a
            // mode flip, and a monocle-only member here would otherwise not be
            // collected at all — this loop is the payer for a mode flip that
            // leaves the engine running (the bulk restoreAll* drains run only
            // on disable, teardown and daemon bring-up), and both its release calls are no-ops
            // for a non-member, so widening the predicate costs nothing.
            if (m_maximizedToEdgesWindows.contains(wid) || m_monocleMaximizedWindows.contains(wid)) {
                maximizeClaimsLeavingScrolling.append(it.key());
            }
        }
        for (const QString& screenId : leavingScrolling) {
            m_stripScreenRectAtBatch.remove(screenId); // no strip left to have moved under (F815)
        }
    }

    m_scrollingScreens = newSet;
    syncSharedScrollingScreens();
    for (const QString& wid : std::as_const(windowedFsLeavingScrolling)) {
        releaseWindowedFullscreenState(wid);
    }
    for (const QPointer<KWin::EffectWindow>& w : std::as_const(maximizeClaimsLeavingScrolling)) {
        if (w && !w->isDeleted()) {
            const QString wid = m_effect->getWindowId(w);
            // Monocle goes with it. The claim table says a mode flip releases
            // all three, and this loop paid two — a monocle member on a screen
            // leaving the scrolling set has no strip left to hand its bit
            // back, and the destination engine's first batch only covers a
            // window it TILES. No-op for a non-member, and it must precede the
            // column release for the funnel's stated order.
            unmaximizeMonocleWindow(wid);
            releaseMaximizedToEdges(wid, w);
        }
    }

    // A screen LEAVING the scrolling set mid-leg must take its view spring
    // and strip shader pass with it. The instant the set changes,
    // scrollManagedOutputFor answers null for every column on that screen,
    // so the paint path stops applying the offset (the columns snap to
    // committed geometry) — but the spring and the armed pass know nothing
    // of the set, so the pass would keep capturing and decorating a scene
    // that is no longer scrolling for the leg's remaining duration, with
    // the whole capture now classified as wallpaper-under-everything.
    // The last presented frame carries the dying offset/pass and nothing
    // else is scheduled to repaint it away (dropStripMotion damages it).
    for (const QString& removedScreen : oldSet - newSet) {
        dropStripMotion(removedScreen);
    }

    m_effect->invalidateAllRuleCaches();
    m_effect->scheduleBorderSweep();
    // Mode is a ruleQuery input too, so the same static-window problem the
    // active-layout write documents applies here: a `Mode Equals "scrolling"`
    // SetOpacity rule flips verdict on an engine swap, and an undamaged
    // window would keep its last-painted alpha until incidental damage.
    if (m_effect->m_shaderManager.hasOpacityRules() && KWin::effects) {
        KWin::effects->addRepaintFull();
    }
    if (becameSeeded && m_effect->m_daemonGate.readyWindowStateProcessed
        && !m_effect->m_windowScreenInitialSyncPending) {
        reconcileRetainedScrollScreensForTiledWindows();
    }
    // Keep the daemon's compositor-private screen map aligned with the live
    // scrolling screen set (e.g. a screen entering or leaving scrolling mode).
    m_effect->syncAllAuthoritativeWindowScreens();

    if (announcing) {
        qCInfo(lcEffect) << "Scrolling flip within managed union — re-announcing windows on" << flipped;
        // A flipped screen's pending staggered applies were computed by the
        // OLD engine; void them per-screen before the re-announce drives the
        // new engine's batch. The new batch captures its generations at
        // build time, after this bump, so it is unaffected. (This is the
        // union-internal twin of slotScreensChanged's removed-screens bump —
        // the global epoch stays reserved for desktop switches.)
        for (const QString& screenId : std::as_const(flipped)) {
            ++m_tileStaggerGenByScreen[screenId];
        }
        // enteringAutotile=true: the flag is a MODE-ENTRY discriminator, not an
        // autotile-specific one. claimAlreadyMinimizedAsFloated sets the
        // untiled-minimize marker only on a mode entry (it re-asserts the
        // per-screen float on every pass either way), and without the marker an
        // already-minimized window on the flipped screen sat at the PRIOR
        // engine's rect on unminimize for the animation grace and then visibly
        // hopped into its new tile — the same class as the
        // minimized-window-on-mode-swap regression.
        QList<KWin::EffectWindow*> liveAnnounce;
        liveAnnounce.reserve(announceWindows.size());
        for (const QPointer<KWin::EffectWindow>& w : std::as_const(announceWindows)) {
            if (w && !w->isDeleted()) {
                liveAnnounce.append(w);
            }
        }
        notifyWindowsAddedBatch(liveAnnounce, flipped, /*resetNotified=*/true,
                                /*enteringAutotile=*/true, announceScreens);
    }
}

void TilingHandler::slotActiveLayoutsChanged(const QVariantMap& activeLayouts)
{
    // Boundary validation: this map crosses D-Bus from another process and
    // lands directly in a rule-match input. An empty key would be a screen id
    // no window can ever resolve to (dead weight that still defeats the
    // change gate), and a non-string value would silently stringify to
    // something no authored rule can match.
    QHash<QString, QString> next;
    next.reserve(activeLayouts.size());
    for (auto it = activeLayouts.cbegin(); it != activeLayouts.cend(); ++it) {
        if (it.key().isEmpty()) {
            qCWarning(lcEffect) << "activeLayouts: dropping entry with empty screen id";
            continue;
        }
        // a{sv} values can arrive either already demarshalled to their inner
        // type (the property Get path, which qdbus_cast unwraps) or still
        // wrapped in a QDBusVariant (a signal delivered without a registered
        // argument type). Unwrap one level before the type test so the guard
        // filters genuinely wrong types instead of silently discarding every
        // entry the moment the transport shape changes.
        QVariant value = it.value();
        if (value.typeId() == QMetaType::fromType<QDBusVariant>().id()) {
            value = qvariant_cast<QDBusVariant>(value).variant();
        }
        if (value.typeId() != QMetaType::QString) {
            qCWarning(lcEffect) << "activeLayouts: dropping non-string layout id for screen" << it.key() << "type"
                                << value.typeName();
            continue;
        }
        next.insert(it.key(), value.toString());
    }
    setActiveLayouts(next);
}

void TilingHandler::setActiveLayouts(const QHash<QString, QString>& activeLayouts)
{
    // Any authoritative write voids in-flight property replies, identical
    // map or not — the writer is always newer than a reply dispatched
    // earlier (see the m_activeLayoutsGeneration doc).
    ++m_activeLayoutsGeneration;
    // Seed BEFORE the change gate: an identical map is still a real map, and
    // the first map can be empty (the daemon names every effective screen, so
    // it is empty only before its first engine pass or with no screen at all),
    // which the gate would read as no change. Gating the flag would leave the
    // effect unseeded there, holding every ActiveLayout rule out of the
    // evaluator.
    if (!m_activeLayoutsSeeded) {
        m_activeLayoutsSeeded = true;
        // Seeding edge: ActiveLayout-referencing rules were held out of every
        // effect-bound rule set while the map was unknown (see
        // activeLayoutsSeeded). Re-fetch the store so the admission filter
        // re-runs with the field admitted. Above the change gate because an
        // all-empty first map is still the edge; async, so it lands after
        // everything below regardless of where it sits here.
        //
        // Gated on the effect's withheld marker: the re-drive costs a
        // getAllRules round-trip, a full RuleSet parse and an
        // updateAllDecorations sweep, and it can only change an outcome when
        // the last admission pass actually dropped a rule for referencing
        // ActiveLayout. Every getAllRules pass that parses assigns the marker
        // (a pass that ran with the map already seeded leaves it false, which
        // is right: it admitted the field itself). The reply arms that admit
        // nothing set it true, because this edge consumed it before
        // dispatching: retry exhaustion, both payload caps, non-object JSON and
        // a refused RuleSet. clearActiveLayoutsForTeardown's re-slice sets it
        // when it actually removed a rule, so an unseed that withheld nothing
        // does not arm this edge. The marker is consumed here so a later
        // unseed→seed cycle re-drives only on its own evidence.
        if (m_effect->m_activeLayoutRulesWithheld) {
            m_effect->m_activeLayoutRulesWithheld = false;
            m_effect->loadRuleAnimationsFromDbus();
        }
    }
    if (activeLayouts == m_activeLayouts) {
        return;
    }
    m_activeLayouts = activeLayouts;
    // Rule verdicts are memoized per window and ActiveLayout is a ruleQuery
    // input: a layout/template change on any screen can flip a border,
    // opacity, decoration, or animation-exclusion verdict, so the whole
    // cache goes (there is no per-screen invalidation surface) and the
    // sweep repaints borders that changed.
    m_effect->invalidateAllRuleCaches();
    m_effect->scheduleBorderSweep();
    // The sweep re-folds decorations, but a SetOpacity rule scoped on
    // ActiveLayout alters paint output for windows that are otherwise static
    // and undamaged — those never reach a paint pass to pick the new alpha
    // up. Same bookend loadRuleAnimationsFromDbus takes on a rule edit,
    // gated on rule PRESENCE so a session with no opacity rule pays nothing.
    // The KWin::effects term matches every sibling bookend in this file, and
    // like them it is belt and braces: the global is never null while this
    // effect is alive (see PlasmaZonesEffect::windowOutput).
    if (m_effect->m_shaderManager.hasOpacityRules() && KWin::effects) {
        KWin::effects->addRepaintFull();
    }
}

void TilingHandler::clearCenteringTargetsForTeardown()
{
    // All of them. m_tileTargetZones arms the centering pass, which runs off the
    // window's own frame changes with no daemon gate. The centered stamp and
    // its frame are read only by the tile batch's redundant-apply skip, so a
    // survivor there would carry a dead session's stamp into the next one.
    // See the header.
    m_tileTargetZones.clear();
    m_centeredWaylandZones.clear();
    m_centeredWaylandFrames.clear();
    // The tile holds re-assert a tile off the window's own commits too, so
    // they go with the targets.
    m_tileHoldZones.clear();
    m_tileHoldSpent.clear();
}

void TilingHandler::dropCenteringTarget(const QString& windowId)
{
    m_tileTargetZones.remove(windowId);
    m_centeredWaylandZones.remove(windowId);
    // A new command: the tile the hold kept is no longer the window's, and the
    // new command gets its own re-assert.
    m_tileHoldZones.remove(windowId);
    m_tileHoldSpent.remove(windowId);
}

bool TilingHandler::dropScrollCompanions(const QString& windowId, bool damage)
{
    // The counter-assert rect, the offered column and the park relocation go
    // together, as every untrack and strip exit sheds them. The relocation is
    // a paint input, so its removal repaints unless the caller batches its own
    // damage (it gets the answer back for that).
    m_effect->m_scrollCommandedRects.remove(windowId);
    m_effect->m_scrollOfferedColumn.remove(windowId);
    const bool droppedRelocation = m_effect->m_scrollVisualDelta.remove(windowId) > 0;
    if (droppedRelocation && damage && KWin::effects) {
        KWin::effects->addRepaintFull();
    }
    return droppedRelocation;
}

void TilingHandler::clearActiveLayoutsForTeardown()
{
    ++m_activeLayoutsGeneration;
    m_activeLayouts.clear();
    m_activeLayoutsSeeded = false;
    // Take the rules that resolve against the map back out of the effect's
    // rule sets — see the header doc for why leaving them bound over the
    // daemon-down interval over-matches. This also arms the seed edge above
    // (it sets m_activeLayoutRulesWithheld when it removed anything), so the
    // rules are re-admitted from the live store on the next real map.
    //
    // No border sweep and no cache invalidation here, by the call-site
    // contract: both callers run invalidateAllRuleCaches (which drops the
    // verdicts these removals change, and carries the window-layer sweep)
    // immediately after, and each then rebuilds what those verdicts had baked
    // into decorations its own way — drainDeadSessionState with scheduleBorderSweep,
    // the serviceUnregistered teardown with clearAllDecorations, which tears
    // the decorations down outright and so needs no sweep. The re-slice does take
    // the SetOpacity repaint bookend, which neither caller covers on the
    // handover path — see its own doc.
    m_effect->sliceActiveLayoutRulesForUnseededMap();
}

} // namespace PlasmaZones
