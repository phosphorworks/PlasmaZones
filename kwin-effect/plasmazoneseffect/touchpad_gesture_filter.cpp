// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "touchpad_gesture_filter.h"

#include "compositor/iplacementtransport.h"
#include "compositor/kwinhost.h"
#include "compositor/stripviewanimator.h"
#include "desktopvisibility.h"
#include "handlers/dragtracker.h"
#include "plasmazoneseffect.h"
#include "tilinghandler/tilinghandler.h"

#include <PhosphorAnimation/ProfilePaths.h>
#include <PhosphorProtocol/ServiceConstants.h>
#include <PhosphorRules/WindowQuery.h>

#include <effect/effecthandler.h>
#include <effect/effectwindow.h>
#include <wayland_server.h>

#include <QPoint>

#include <chrono>

namespace PlasmaZones {

namespace TG = PhosphorEngine::TouchpadGestures;

TouchpadGestureInputFilter::TouchpadGestureInputFilter(PlasmaZonesEffect* effect)
    : KWin::InputEventFilter(KWin::InputFilterOrder::GlobalShortcut)
    , m_effect(effect)
    , m_router(*this)
{
    if (KWin::input()) {
        KWin::input()->installInputEventFilter(this);
    }
}

TouchpadGestureInputFilter::~TouchpadGestureInputFilter()
{
    // Tear down router state without starting a new spring-back animation while
    // PlasmaZonesEffect is unloading.
    m_router.teardown();
}

void TouchpadGestureInputFilter::setConfig(const TG::GestureConfig& config)
{
    m_router.setConfig(config);
}

void TouchpadGestureInputFilter::cancelActiveGesture()
{
    m_router.cancelActiveGesture();
}

ITouchpadGestureHost::TargetContext TouchpadGestureInputFilter::resolveCursorTarget() const
{
    TargetContext ctx;
    if (!m_effect || !m_effect->m_daemonGate.serviceRegistered || !KWin::effects) {
        ctx.suppressed = true;
        return ctx;
    }
    if (KWin::effects->hasActiveFullScreenEffect()) {
        ctx.suppressed = true;
        return ctx;
    }
    if (KWin::waylandServer() && KWin::waylandServer()->isScreenLocked()) {
        ctx.suppressed = true;
        return ctx;
    }
    if (PlasmaZonesEffect::isShowingDesktop()) {
        ctx.suppressed = true;
        return ctx;
    }
    if (m_effect->m_dragTracker
        && (m_effect->m_dragTracker->isDragging() || m_effect->m_dragTracker->compositorMoveResizeActive())) {
        ctx.suppressed = true;
        return ctx;
    }

    const QPointF pos = KWin::effects->cursorPos();
    const QPoint rounded(qRound(pos.x()), qRound(pos.y()));
    KWin::LogicalOutput* output = KWin::effects->screenAt(rounded);
    if (!output) {
        ctx.suppressed = true;
        return ctx;
    }

    // Suppress gesture claims while a true fullscreen window covers this output
    // (games, videos), while still permitting windowed-fullscreen strip columns.
    const auto windows = KWin::effects->stackingOrder();
    for (KWin::EffectWindow* w : windows) {
        if (!w || w->isDeleted() || !w->isFullScreen() || !isOnOwnOutputCurrentDesktop(w) || !w->isOnCurrentActivity()
            || w->isMinimized() || w->isHiddenByShowDesktop()) {
            continue;
        }
        if (m_effect->m_windowedFullscreenWindows.contains(m_effect->getWindowId(w))) {
            continue;
        }
        if (m_effect->windowOutput(w) == output) {
            ctx.suppressed = true;
            return ctx;
        }
    }

    ctx.screenId = m_effect->resolveEffectiveScreenId(rounded, output);
    if (ctx.screenId.isEmpty()) {
        ctx.suppressed = true;
        return ctx;
    }
    if (m_effect->host()) {
        ctx.outputId = m_effect->host()->outputIdFor(output);
    }

    TilingHandler* tiling = m_effect->tilingHandler();
    if (tiling && tiling->isScrollingScreen(ctx.screenId)) {
        ctx.mode = TG::PlacementMode::Scroll;
        ctx.axis = tiling->scrollAxisForScreen(ctx.screenId);
        ctx.stripKey = tiling->stripKeyFor(ctx.screenId);
    } else if (tiling && tiling->isManagedScreen(ctx.screenId)) {
        ctx.mode = TG::PlacementMode::Autotile;
    } else {
        ctx.mode = TG::PlacementMode::Snap;
    }
    return ctx;
}

void TouchpadGestureInputFilter::replayBufferedSwipe(const SwipeBeginSample& begin,
                                                     const QVector<SwipeUpdateSample>& updates)
{
    KWin::InputRedirection* input = KWin::input();
    if (!input) {
        return;
    }
    KWin::PointerSwipeGestureBeginEvent beginEvent{begin.fingers, std::chrono::microseconds(begin.timeUs)};
    input->processFilters(&KWin::InputEventFilter::swipeGestureBegin, &beginEvent);
    for (const SwipeUpdateSample& sample : updates) {
        KWin::PointerSwipeGestureUpdateEvent updateEvent{QPointF(sample.dx, sample.dy),
                                                         std::chrono::microseconds(sample.timeUs)};
        input->processFilters(&KWin::InputEventFilter::swipeGestureUpdate, &updateEvent);
    }
}

void TouchpadGestureInputFilter::beginInteractivePan(const QString& stripKey, PhosphorCompositor::OutputId outputId,
                                                     PhosphorProtocol::ScrollAxis axis)
{
    if (m_effect && m_effect->m_stripViewAnimator) {
        m_effect->m_stripViewAnimator->beginInteractivePan(stripKey, outputId, axis);
    }
}

void TouchpadGestureInputFilter::updateInteractivePan(const QString& stripKey, double panDeltaPx)
{
    if (m_effect && m_effect->m_stripViewAnimator) {
        m_effect->m_stripViewAnimator->updateInteractivePan(stripKey, panDeltaPx);
    }
}

double TouchpadGestureInputFilter::currentPanOffsetAlongAxis(const QString& stripKey) const
{
    if (m_effect && m_effect->m_stripViewAnimator) {
        return m_effect->m_stripViewAnimator->offsetAlongAxis(stripKey);
    }
    return 0.0;
}

void TouchpadGestureInputFilter::finishInteractivePan(const QString& stripKey, bool cancelled)
{
    if (!m_effect || !m_effect->m_stripViewAnimator || stripKey.isEmpty()) {
        return;
    }
    const PhosphorAnimation::Profile profile = m_effect->resolveEventMotionProfile(
        PhosphorAnimation::ProfilePaths::ScrollingView, PhosphorRules::WindowQuery{}, QString());
    if (cancelled) {
        m_effect->m_stripViewAnimator->cancelInteractivePan(stripKey, profile);
    } else {
        m_effect->m_stripViewAnimator->endInteractivePan(stripKey, profile);
    }
}

void TouchpadGestureInputFilter::dispatchCommitScrollPan(const QString& screenId, double deltaPx,
                                                         double velocityPxPerSec)
{
    if (!m_effect || !m_effect->placementTransport() || screenId.isEmpty()) {
        return;
    }
    m_effect->placementTransport()->callAsync(m_effect, QLatin1String(PhosphorProtocol::Service::Interface::Scrolling),
                                              QStringLiteral("commitScrollPan"), {screenId, deltaPx, velocityPxPerSec},
                                              {});
}

void TouchpadGestureInputFilter::dispatchTriggerGestureAction(const QString& screenId, int mode, int action,
                                                              int direction)
{
    if (!m_effect || !m_effect->placementTransport() || screenId.isEmpty()) {
        return;
    }
    m_effect->placementTransport()->callAsync(m_effect, QLatin1String(PhosphorProtocol::Service::Interface::Control),
                                              QStringLiteral("triggerGestureAction"),
                                              {screenId, mode, action, direction}, {});
}

bool TouchpadGestureInputFilter::swipeGestureBegin(KWin::PointerSwipeGestureBeginEvent* event)
{
    return event && m_router.onSwipeBegin(static_cast<qint64>(event->time.count()), event->fingerCount);
}

bool TouchpadGestureInputFilter::swipeGestureUpdate(KWin::PointerSwipeGestureUpdateEvent* event)
{
    return event
        && m_router.onSwipeUpdate(static_cast<qint64>(event->time.count()), event->delta.x(), event->delta.y());
}

bool TouchpadGestureInputFilter::swipeGestureEnd(KWin::PointerSwipeGestureEndEvent* event)
{
    return event && m_router.onSwipeEnd(static_cast<qint64>(event->time.count()));
}

bool TouchpadGestureInputFilter::swipeGestureCancelled(KWin::PointerSwipeGestureCancelEvent* event)
{
    return event && m_router.onSwipeCancelled(static_cast<qint64>(event->time.count()));
}

bool TouchpadGestureInputFilter::pinchGestureBegin(KWin::PointerPinchGestureBeginEvent* event)
{
    return event && m_router.onPinchBegin(static_cast<qint64>(event->time.count()), event->fingerCount);
}

bool TouchpadGestureInputFilter::pinchGestureUpdate(KWin::PointerPinchGestureUpdateEvent* event)
{
    return event && m_router.onPinchUpdate(static_cast<qint64>(event->time.count()), event->scale);
}

bool TouchpadGestureInputFilter::pinchGestureEnd(KWin::PointerPinchGestureEndEvent* event)
{
    return event && m_router.onPinchEnd(static_cast<qint64>(event->time.count()));
}

bool TouchpadGestureInputFilter::pinchGestureCancelled(KWin::PointerPinchGestureCancelEvent* event)
{
    return event && m_router.onPinchCancelled(static_cast<qint64>(event->time.count()));
}

bool TouchpadGestureInputFilter::holdGestureBegin(KWin::PointerHoldGestureBeginEvent* event)
{
    return event && m_router.onHoldBegin(static_cast<qint64>(event->time.count()), event->fingerCount);
}

bool TouchpadGestureInputFilter::holdGestureEnd(KWin::PointerHoldGestureEndEvent* event)
{
    return event && m_router.onHoldEnd(static_cast<qint64>(event->time.count()));
}

bool TouchpadGestureInputFilter::holdGestureCancelled(KWin::PointerHoldGestureCancelEvent* event)
{
    return event && m_router.onHoldCancelled(static_cast<qint64>(event->time.count()));
}

} // namespace PlasmaZones
