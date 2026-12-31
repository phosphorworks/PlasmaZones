// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// The untile diff: what a completed tile batch does to the windows its screen
// tracked as tiled and no longer carries. Split from tiling.cpp, whose
// onComplete runs it once per batch screen.

#include "tilinghandler.h"
#include <PhosphorCompositor/UntileDecisions.h>
#include <PhosphorIdentity/VirtualScreenId.h>
#include "handlers/dragtracker.h"
#include "handlers/screenchangehandler.h"
#include "plasmazoneseffect/desktopvisibility.h"
#include "plasmazoneseffect/plasmazoneseffect.h"

#include <effect/effecthandler.h>

namespace PlasmaZones {

namespace UntileDecisions = PhosphorCompositor::UntileDecisions;

void TilingHandler::untileWindowOnScreen(const QString& screenId, const QString& wid, KWin::LogicalOutput* batchOutput,
                                         const QString& dragged)
{
    // Exact resolve only: findWindowById's appId fuzzy fallback could hand
    // back a same-app SIBLING for a gone id, and the jurisdiction test
    // must read the REAL window's desktop and activity (a vanished window
    // resolves null and still clears).
    KWin::EffectWindow* win = m_effect->findWindowByIdExact(wid);
    const auto move = m_expectedOutputMove.constFind(wid);
    // The batch's jurisdiction (UntileDecisions::untilesOnBatchScreen):
    // not a window on a desktop or activity the batch's output is not
    // showing (#808, F211), not the window the user is dragging (F185),
    // not a window whose output move the daemon armed from this screen
    // (F283). Genuine untiles off-context (float, close) flow through
    // funnels that clear every screen regardless.
    if (!UntileDecisions::untilesOnBatchScreen(win != nullptr, win && isOnDesktopShownOn(win, batchOutput),
                                               win && win->isOnCurrentActivity(), !dragged.isEmpty() && dragged == wid,
                                               move != m_expectedOutputMove.constEnd()
                                                   && move->sourceScreenId == screenId)) {
        return;
    }
    // Every untiled window drops its per-screen tiled tracking,
    // minimized/unresolvable or not.
    clearWindowTiledOnScreen(screenId, wid);
    noteRetainedScrollWindowPlacedOrReleased(wid);
    if (scrollTrackedScreenFor(wid).isEmpty()) {
        m_effect->syncWindowScreenToDaemon(wid, QString());
    }
    // The strip companions die with the tiled tracking, as the teardown
    // funnels shed them: a window in a SUPERSEDED batch's entry never
    // reached the per-entry write, so a window this batch no longer carries
    // would otherwise keep the previous batch's park position, and a window
    // untiled by a rule change kept the column it was last OFFERED (on
    // re-tile the apply read columnUnchanged against that stale offer and
    // skipped offering the column).
    dropScrollCompanions(wid);
    if (!win || win->isMinimized()) {
        // A minimized (or vanished) window is left to its own funnel.
        // Minimizing a tile floats it, and that float's cleanup
        // (applyFloatCleanup for an autotile minimize-float,
        // applyPassiveFloatShed for a strip tile) drops its centering maps
        // and releases its claims; a vanished window's close cleanup does
        // the same. A re-tile on unminimize records a fresh centering
        // target of its own.
        return;
    }
    // A daemon-initiated untile that is not a float/fullscreen/close (a
    // rule change dropping the window from the layout) must not leave a
    // stale centering target that teleport-centers the window on its next
    // frameGeometryChanged.
    dropCenteringTarget(wid);
    // The one strip exit with no other release owner (float, close,
    // cross-output transfer, mode/screen change and teardown all have
    // theirs): every claim the window held goes, windowed fullscreen,
    // monocle and column maximize, in the release order (F186).
    releaseAllClaims(wid, win, ScrollDecisions::ClaimScope::StripExit);
}

void TilingHandler::slotWindowsUntiledOnScreen(const QString& screenId, const QStringList& windowIds)
{
    if (screenId.isEmpty() || windowIds.isEmpty() || !m_effect) {
        return;
    }
    if (m_switchAnnounce.isOwed(::PhosphorIdentity::VirtualScreenId::extractPhysicalId(screenId))) {
        return;
    }
    QSet<QString> tracked = m_effect->m_placement.windowsOn(PlacementMode::Tiled, screenId);
    if (tracked.isEmpty()) {
        return;
    }
    KWin::LogicalOutput* const batchOutput = m_effect->outputForScreenId(screenId);
    const QString dragged =
        m_effect->m_dragTracker->isDragging() ? m_effect->m_dragTracker->draggedWindowId() : QString();
    for (const QString& wid : windowIds) {
        QString liveId = wid;
        if (!tracked.contains(liveId)) {
            if (KWin::EffectWindow* win = m_effect->findWindowByInstanceId(wid)) {
                liveId = m_effect->getWindowId(win);
            }
        }
        if (!tracked.remove(liveId)) {
            continue;
        }
        if (!m_effect->m_placement.windowsOn(PlacementMode::Tiled, screenId).contains(liveId)) {
            continue;
        }
        untileWindowOnScreen(screenId, liveId, batchOutput, dragged);
    }
}

QString TilingHandler::contextInView(const KWin::EffectWindow* w)
{
    const KWin::VirtualDesktop* const desktop = desktopShownOn(w);
    return (desktop ? desktop->id() : QString()) + QLatin1Char('|') + KWin::effects->currentActivity();
}

void TilingHandler::slotWindowsReleasedFromTiling(const QStringList& windowIds)
{
    // The windows of an output that goes or returns wait for the verdicts of
    // the settle, which also keep the maximize that KWin holds for them.
    if (!m_effect || m_effect->m_screenChangeHandler->isScreenChangeInProgress()) {
        return;
    }
    for (const QString& releasedId : windowIds) {
        KWin::EffectWindow* const w = m_effect->findWindowByInstanceId(releasedId);
        if (!w || w->isDeleted()) {
            continue;
        }
        const QString windowId = m_effect->getWindowId(w);
        const bool inView = isOnOwnOutputCurrentDesktop(w) && w->isOnCurrentActivity();
        if (inView && m_managedScreens.contains(m_effect->getWindowScreenId(w))) {
            if (spansContexts(w)) {
                m_releasedInOtherContext.insert(windowId, contextInView(w));
            }
            continue;
        }
        m_savedNotifiedForDesktopReturn.remove(windowId);
        m_notifiedWindows.remove(windowId);
        m_notifiedWindowScreens.remove(windowId);
        noteRetainedScrollWindowPlacedOrReleased(windowId);
        if (scrollTrackedScreenFor(windowId).isEmpty()) {
            m_effect->syncWindowScreenToDaemon(windowId, QString());
        }
        qCInfo(lcEffect) << "Released from tiling:" << windowId << "in view:" << inView;
        // Not only for a window that was tracked: when the last mode goes off,
        // slotEnabledChanged has dropped the parked windows already. An offered
        // column that stays would keep the size of the window in the next strip.
        dropScrollCompanions(windowId);
        // The rest is one state for all contexts of the window, and another
        // one can still tile it. An engine ignores a second announce of a
        // window that it holds.
        if (spansContexts(w)) {
            continue;
        }
        // The pre-tile rect stays: it is the free position of the window.
        dropFullscreenHoldRecords(windowId);
        releaseAllClaims(windowId, w, ScrollDecisions::ClaimScope::StripExit);
        clearWindowTiledAllScreens(windowId);
        dropCenteringTarget(windowId);
    }
}

void TilingHandler::untileWindowsLeftOnScreen(const QString& screenId, const QSet<QString>& newSet)
{
    const QSet<QString> previous = m_effect->m_placement.windowsOn(PlacementMode::Tiled, screenId);
    const QSet<QString> untiled = previous - newSet;
    KWin::LogicalOutput* const batchOutput = m_effect->outputForScreenId(screenId);
    const QString dragged =
        m_effect->m_dragTracker->isDragging() ? m_effect->m_dragTracker->draggedWindowId() : QString();
    for (const QString& wid : untiled) {
        untileWindowOnScreen(screenId, wid, batchOutput, dragged);
    }
}

} // namespace PlasmaZones
