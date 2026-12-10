// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// The placement lock of the KeepPlacement rule action. One mechanism for every
// engine mode: applyWindowGeometry records the target of each placement
// command, the frame and maximize hooks note each change of the window, and a
// settled check applies the pure PlacementLockDecisions::verdict. Without a
// KeepPlacement rule nothing is checked, and each mode keeps its default.

#include "plasmazoneseffect.h"
#include "placementlockdecisions.h"
#include "tilinghandler/tilinghandler.h"
#include "handlers/screenchangehandler.h"
#include "shader_internal.h"
#include "shader_resolve.h"
#include "compositor/effectlogging.h"

#include <effect/effecthandler.h>
#include <window.h>

#include <QLoggingCategory>
#include <QPointer>
#include <QTimer>

#include <utility>

namespace PlasmaZones {

void PlasmaZonesEffect::recordPlacementLock(KWin::EffectWindow* window, const QRect& target)
{
    if (m_placementLockReasserting || !window || window->isDeleted()) {
        return;
    }
    // A repeat of the same rect (a batch sent twice, the autotile hold, the
    // scrolling counter-assert, a daemon restatement) is the same command: it
    // keeps the acceptance and the budget. After the user changed the window or
    // the budget is spent, the engine's next placement starts the lock again.
    auto& entry = m_placementLocks[window];
    const PlacementLockDecisions::State& s = entry.state;
    if (s.target == target && !s.yielded && s.reasserts < PlacementLockDecisions::MaxReassertsPerCommand) {
        return;
    }
    entry.state = PlacementLockDecisions::commanded(target, window->frameGeometry().toRect());
}

void PlasmaZonesEffect::notePlacementLockFrame(KWin::EffectWindow* window)
{
    const auto it = m_placementLocks.find(window);
    if (it == m_placementLocks.end() || window->isDeleted()) {
        return;
    }
    // Acceptance is noted on every change, also inside the effect's own apply:
    // an X11 window takes its target synchronously there.
    if (!it->state.accepted && PlacementLockDecisions::matches(window->frameGeometry().toRect(), it->state.target)) {
        it->state.accepted = true;
    }
    if (!m_shaderManager.hasKeepPlacementRules() || m_daemonGate.inGeometryApply) {
        return;
    }
    if (window->isUserMove() || window->isUserResize()) {
        it->state.yielded = true;
        return;
    }
    schedulePlacementLockCheck(window, PlacementLockDecisions::SettleMs);
}

void PlasmaZonesEffect::schedulePlacementLockCheck(KWin::EffectWindow* window, int delayMs)
{
    const auto it = m_placementLocks.find(window);
    if (it == m_placementLocks.end() || it->checkPending) {
        return;
    }
    it->checkPending = true;
    const QPointer<KWin::EffectWindow> safeWindow = window;
    QTimer::singleShot(delayMs, this, [this, safeWindow]() {
        if (safeWindow && !safeWindow->isDeleted()) {
            runPlacementLockCheck(safeWindow.data());
        }
    });
}

bool PlasmaZonesEffect::ruleKeepsPlacement(KWin::EffectWindow* window, const QString& windowId) const
{
    if (!m_shaderManager.hasKeepPlacementRules() || windowId.isEmpty()) {
        return false;
    }
    // The verdict evaluator, as for ScrollFactor: the lock is not an animation,
    // so an ExcludeAnimations rule must not stop the walk that fills its slot.
    return resolveKeepPlacement(resolveRuleVerdictActions(window, windowId));
}

bool PlasmaZonesEffect::placementLockHolds(KWin::EffectWindow* window) const
{
    const auto it = m_placementLocks.constFind(window);
    if (it == m_placementLocks.constEnd() || !it->state.accepted || it->state.yielded
        || it->state.reasserts >= PlacementLockDecisions::MaxReassertsPerCommand) {
        return false;
    }
    return ruleKeepsPlacement(window, getWindowId(window));
}

void PlasmaZonesEffect::runPlacementLockCheck(KWin::EffectWindow* window)
{
    using PlacementLockDecisions::Verdict;
    const auto it = m_placementLocks.find(window);
    if (it == m_placementLocks.end()) {
        return;
    }
    it->checkPending = false;
    KWin::Window* kw = window->window();
    const QString windowId = getWindowId(window);
    if (!kw || windowId.isEmpty()) {
        return;
    }

    PlacementLockDecisions::Window in;
    in.locked = ruleKeepsPlacement(window, windowId);
    if (!in.locked) {
        return;
    }
    in.placed = !isWindowFloating(windowId) && m_placement.isPlaced(windowId);
    in.frame = window->frameGeometry().toRect();
    in.requested = kw->moveResizeGeometry().toRect().size();
    in.maximized = kw->requestedMaximizeMode() != KWin::MaximizeRestore;
    in.engineMaximize = m_tilingHandler->holdsEngineMaximize(windowId);
    in.fullScreen = fullscreenBailsApply(window);
    // A KWin tile that the nudge did not make is the user's own verb (a KWin
    // quick-tile shortcut), as a move or a resize is.
    const bool nudging = m_waylandTileNudgeActive.contains(window);
    in.userGesture = window->isUserMove() || window->isUserResize() || (kw->requestedTile() && !nudging);
    in.minimized = window->isMinimized();
    in.parked = m_tilingHandler->rectAtScrollPark(it->state.target);
    in.settling = m_screenChangeHandler->isScreenChangeInProgress() || nudging;

    const qint64 nowMs = ShaderInternal::shaderClockNowMs();
    PlacementLockDecisions::State& s = it->state;
    const Verdict verdict = PlacementLockDecisions::verdict(s, in, nowMs);
    switch (verdict) {
    case Verdict::Hold:
        return;
    case Verdict::Accept:
        s.accepted = true;
        return;
    case Verdict::Yield:
        s.yielded = true;
        return;
    case Verdict::Wait:
        schedulePlacementLockCheck(window, PlacementLockDecisions::retryDelayMs(s, nowMs));
        return;
    case Verdict::Pause:
        if (!s.pauseLogged) {
            s.pauseLogged = true;
            qCInfo(lcEffect) << "Placement lock stops for" << windowId << "after" << s.reasserts
                             << "put-backs: the window keeps" << in.frame << "until it is placed again";
            // The mode's own handling takes the window again: the scrolling
            // strip reads its size as the column answer.
            if (window->isWaylandClient() && m_scrollOfferedColumn.contains(windowId)) {
                readColumnAnswer(window, windowId);
            }
        }
        return;
    case Verdict::Reassert:
    case Verdict::Unmaximize:
        break;
    }

    const QRect target = s.target;
    ++s.reasserts;
    s.lastReassertMs = nowMs;
    qCInfo(lcEffect) << "Placement lock puts" << windowId << "back from" << in.frame
                     << (verdict == Verdict::Unmaximize ? "(maximized)" : "") << "to" << target;
    const bool autotileWayland = window->isWaylandClient() && isWindowMarkedTiled(windowId)
        && !m_tilingHandler->isScrollingScreen(m_tilingHandler->notifiedScreenFor(windowId));
    // Bracketed like every other apply, and not a new command: the window keeps
    // its stamp, so a batch entry already scheduled for it still lands, as for
    // the scrolling counter-assert.
    const auto applyGuard = geometryApplyScope();
    const bool wasReasserting = std::exchange(m_placementLockReasserting, true);
    if (verdict == Verdict::Unmaximize) {
        kw->setGeometryRestore(KWin::RectF(target));
        // The restore is the lock's own, not the user's unmaximize: no
        // placeOut morph from the maximized frame, and the IsMaximized rule
        // field reads again.
        m_shaderManager.noteMaximizeDemotedForSnap(window);
        invalidateRuleCacheForStateChange(windowId);
        m_tilingHandler->applyMaximizeSuppressed(kw, KWin::MaximizeRestore);
    }
    const quint64 latestCommand = m_daemonGate.commandStamps.current(window);
    applyWindowGeometry(window, target, /*allowDuringDrag=*/false, /*skipAnimation=*/true);
    const quint64 applyStamp = m_daemonGate.commandStamps.current(window);
    m_daemonGate.commandStamps.reinstate(window, latestCommand);
    m_daemonGate.commandStamps.carryStaleAck(window, applyStamp);
    m_placementLockReasserting = wasReasserting;
    // The put-back is not a new command, so the nudge that the apply scheduled
    // under its own stamp would find it superseded. It runs under the
    // reinstated one: a client that drops its target size and then ignores a
    // configure without a tiled state (winewayland.drv) gets the tiled one.
    if (window->isWaylandClient() && in.frame.size() != target.size()) {
        scheduleWaylandTileResizeNudge(window, target, in.frame.size(), latestCommand);
    }
    // The apply dropped the autotile centering target. Arm it again, so that
    // the centering pass centers the window in its tile if the client refuses
    // the put-back, as it does for the tile batch.
    if (autotileWayland) {
        m_tilingHandler->armCentring(windowId, target);
    }
}

} // namespace PlasmaZones
