// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The snap hold: armSnapHold, which starts holding a window in the zone it
// was snapped to, and holdSnapAgainstSelfResize, the frame-change slot that
// puts the zone back over a size the client gave itself and reports that
// size to the daemon as the window's free size. The decisions are
// snapholddecisions.h.

#include "plasmazoneseffect.h"
#include "compositor/effectlogging.h"
#include "compositor/iplacementtransport.h"
#include "tilinghandler/tilinghandler.h"

#include <PhosphorProtocol/ServiceConstants.h>

#include <effect/effectwindow.h>
#include <window.h>

#include <QLoggingCategory>

namespace PlasmaZones {

void PlasmaZonesEffect::armSnapHold(KWin::EffectWindow* window, const QRect& zone)
{
    if (!window) {
        return;
    }
    m_snapHolds.remove(window);
    KWin::Window* kw = window->window();
    // A maximized or fullscreen window keeps that state over the zone (the
    // placement statement), so its frame is not the zone. The requested state
    // counts: a snap that ends a maximize arms while the client has not yet
    // answered the restore. Only a Wayland client's own resize reaches the
    // slot as a commit: an X11 client's arrives as a KWin request, which ends
    // a hold.
    if (!kw || !zone.isValid() || !window->isWaylandClient() || kw->isRequestedFullScreen()
        || kw->requestedMaximizeMode() != KWin::MaximizeRestore) {
        return;
    }
    SnapHoldDecisions::Hold hold;
    hold.zone = zone;
    // A window that fills the zone already gets no answer to wait for.
    const QSizeF frame = window->frameGeometry().size();
    const QSizeF commanded = kw->moveResizeGeometry().size();
    constexpr qreal Slack = PhosphorCompositor::CentringDecisions::MinCenteringDeltaPx;
    hold.answered = qAbs(frame.width() - zone.width()) <= Slack && qAbs(frame.height() - zone.height()) <= Slack
        && qAbs(commanded.width() - frame.width()) <= 1.0 && qAbs(commanded.height() - frame.height()) <= 1.0;
    m_snapHolds.insert(window, hold);
}

void PlasmaZonesEffect::holdSnapAgainstSelfResize(KWin::EffectWindow* window)
{
    const auto it = m_snapHolds.find(window);
    if (it == m_snapHolds.end()) {
        return;
    }
    // The effect's own applies, the hold's re-assert included, are commands,
    // not the client's resizes.
    if (m_daemonGate.inGeometryApply) {
        return;
    }
    KWin::Window* kw = window->window();
    if (window->isDeleted() || !kw) {
        m_snapHolds.erase(it);
        return;
    }
    const QString windowId = getWindowId(window);
    // An unsnap (a float, a drag out, a screen change) ends the hold, and so
    // does a maximize or fullscreen. The effect's own placement record says
    // whether the window is snapped: the arm sites write it at once, while
    // the daemon's zone notice comes later. The requested state counts, as in
    // armSnapHold: KWin emits the frame change of a commit before it takes
    // the state that the commit acknowledges, so the commit that answers a
    // snap out of a maximize still shows the maximize.
    if (!isWindowMarkedSnapped(windowId) || kw->isRequestedFullScreen()
        || kw->requestedMaximizeMode() != KWin::MaximizeRestore) {
        m_snapHolds.erase(it);
        return;
    }

    using SnapHoldDecisions::Step;
    const QSizeF actual = window->frameGeometry().size();
    const QSizeF minFrame(TilingHandler::declaredMinSize(window));
    const Step step = SnapHoldDecisions::advance(*it, kw->moveResizeGeometry().size(), actual, minFrame,
                                                 window->isUserMove() || window->isUserResize());
    switch (step) {
    case Step::Wait:
    case Step::Keep:
        return;
    case Step::Drop:
        m_snapHolds.erase(it);
        return;
    case Step::Release:
        qCDebug(lcEffect) << "Snap hold: released, window" << windowId << "zone" << it->zone << "answer" << actual;
        m_snapHolds.erase(it);
        return;
    case Step::YieldToMinSize:
        qCInfo(lcEffect) << "Snap hold: kept the minimum size, window" << windowId << "size" << actual << "minimum"
                         << minFrame << "zone" << it->zone;
        m_snapHolds.erase(it);
        return;
    case Step::GiveUp:
        qCInfo(lcEffect) << "Snap hold: gave up, window" << windowId << "re-asserts" << SnapHoldDecisions::MaxReasserts
                         << "size" << actual;
        m_snapHolds.erase(it);
        return;
    case Step::Reassert:
        break;
    }

    // The client asks for this size of its own. It is the size the window
    // has when it leaves the zone. A title bar that a rule hides only in the
    // zone is back then, around the same client. A title bar that a rule
    // hides everywhere stays hidden.
    const QSize asked = SnapHoldDecisions::freeFrameSize(actual, m_hiddenDecorations.value(window),
                                                         titleBarHiddenWhenFree(window, windowId))
                            .toSize();
    const QRect zone = it->zone;
    qCInfo(lcEffect) << "Snap hold: re-asserted the zone, window" << windowId << "zone" << zone << "size" << actual
                     << "free size" << asked;
    // With no daemon the report has nowhere to go. The zone is still put back.
    if (m_daemonGate.serviceRegistered) {
        placementTransport()->callFireAndForget(this, PhosphorProtocol::Service::Interface::Snap,
                                                QStringLiteral("windowResizedItselfInZone"),
                                                {windowId, asked.width(), asked.height()});
    }
    // Bracketed like every effect-issued commit: the synchronous frame change
    // must not reach this slot or the crossing detectors as an outside move.
    const auto applyGuard = geometryApplyScope();
    kw->moveResize(QRectF(zone));
}

void PlasmaZonesEffect::noteSnapHoldCommand(KWin::EffectWindow* window, const QRect& commanded, bool answerDue)
{
    const auto it = m_snapHolds.find(window);
    if (it != m_snapHolds.end() && !SnapHoldDecisions::noteCommand(*it, commanded, answerDue)) {
        m_snapHolds.erase(it);
    }
}

QRect PlasmaZonesEffect::snapHoldZone(KWin::EffectWindow* window) const
{
    const auto it = m_snapHolds.constFind(window);
    return it == m_snapHolds.constEnd() ? QRect() : it->zone;
}

void PlasmaZonesEffect::noteTitleBarHidden(KWin::EffectWindow* window, const QMargins& decoration)
{
    if (!window) {
        return;
    }
    if (decoration.isNull()) {
        m_hiddenDecorations.remove(window);
        return;
    }
    m_hiddenDecorations.insert(window, decoration);
}

} // namespace PlasmaZones
