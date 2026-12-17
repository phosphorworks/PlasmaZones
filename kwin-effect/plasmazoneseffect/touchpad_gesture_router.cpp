// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "touchpad_gesture_router.h"

#include <QScopedValueRollback>

#include <utility>

namespace PlasmaZones {

namespace TG = PhosphorEngine::TouchpadGestures;

namespace {
constexpr double kDefaultDtSec = 0.016;
} // namespace

TouchpadGestureRouter::TouchpadGestureRouter(ITouchpadGestureHost& host)
    : m_host(host)
{
}

void TouchpadGestureRouter::setConfig(const TG::GestureConfig& config)
{
    if (!config.enabled) {
        m_pendingConfig.reset();
        if (m_phase == Phase::Pending || m_phase == Phase::Claimed) {
            cancelActiveGesture();
        }
        m_machine.setConfig(config);
        return;
    }
    if (m_phase == Phase::Pending || m_phase == Phase::Claimed) {
        m_pendingConfig = config;
        return;
    }
    m_pendingConfig.reset();
    if (m_machine.config() == config) {
        return;
    }
    m_machine.setConfig(config);
}

void TouchpadGestureRouter::cancelActiveGesture()
{
    if (m_phase == Phase::Idle || m_phase == Phase::Cancelled) {
        return;
    }
    if (m_phase == Phase::Replayed) {
        // Downstream already received Begin; do not swallow its remaining events.
        m_machine.cancel();
        resetGestureState();
        return;
    }

    const TG::GestureType cancelledType = m_activeType;
    const QString panStrip = m_stripKey;
    const bool hadPan = m_panActive;
    const TG::GestureOutcome outcome = m_machine.cancel();
    if ((hadPan || outcome.kind == TG::OutcomeKind::CancelScrollPan) && !panStrip.isEmpty()) {
        m_host.finishInteractivePan(panStrip, /*cancelled=*/true);
    }
    resetGestureState();
    // Stay in Phase::Cancelled so remaining Update/End/Cancel events for this
    // gesture are swallowed instead of leaking unpaired downstream.
    m_phase = Phase::Cancelled;
    m_activeType = cancelledType;
}

void TouchpadGestureRouter::teardown()
{
    m_pendingConfig.reset();
    m_machine.cancel();
    resetGestureState();
}

void TouchpadGestureRouter::dispatchOutcome(const TG::GestureOutcome& outcome)
{
    const QString screenId = m_screenId;
    const QString stripKey = m_stripKey;
    const TG::PlacementMode mode = m_mode;
    const bool hadPan = m_panActive;
    m_panActive = false;

    switch (outcome.kind) {
    case TG::OutcomeKind::None:
    case TG::OutcomeKind::CancelScrollPan:
        if (hadPan && !stripKey.isEmpty()) {
            m_host.finishInteractivePan(stripKey, /*cancelled=*/true);
        }
        return;

    case TG::OutcomeKind::CommitScrollPan: {
        double commitDeltaPx = outcome.totalPanPx;
        if (hadPan && !stripKey.isEmpty()) {
            // Sample the live animator offset before ending interactive pan so
            // grabbing a mid-flight spring commits relative to the rendered
            // strip position rather than only the post-grab delta.
            commitDeltaPx = -m_host.currentPanOffsetAlongAxis(stripKey);
            m_host.finishInteractivePan(stripKey, /*cancelled=*/false);
        }
        if (!screenId.isEmpty()) {
            m_host.dispatchCommitScrollPan(screenId, commitDeltaPx, outcome.velocityPxPerSec);
        }
        return;
    }

    case TG::OutcomeKind::TriggerAction:
        if (hadPan && !stripKey.isEmpty()) {
            m_host.finishInteractivePan(stripKey, /*cancelled=*/true);
        }
        if (!screenId.isEmpty()) {
            m_host.dispatchTriggerGestureAction(screenId, static_cast<int>(mode), static_cast<int>(outcome.action),
                                                static_cast<int>(outcome.resolvedDirection));
        }
        return;
    }
}

void TouchpadGestureRouter::resetGestureState()
{
    m_phase = Phase::Idle;
    m_screenId.clear();
    m_stripKey.clear();
    m_outputId = {};
    m_mode = TG::PlacementMode::None;
    m_axis = PhosphorProtocol::ScrollAxis::Horizontal;
    m_panActive = false;
    m_lastTimeUs = 0;
    m_pendingSwipeBegin = {};
    m_bufferedSwipeUpdates.clear();
    if (m_pendingConfig.has_value()) {
        m_machine.setConfig(*m_pendingConfig);
        m_pendingConfig.reset();
    }
}

bool TouchpadGestureRouter::onSwipeBegin(qint64 timeUs, int fingers)
{
    if (m_replaying) {
        return false;
    }
    if (m_phase != Phase::Idle) {
        cancelActiveGesture();
        resetGestureState();
    }
    const ITouchpadGestureHost::TargetContext ctx = m_host.resolveCursorTarget();
    if (ctx.suppressed) {
        return false;
    }
    const bool stripVertical = (ctx.axis == PhosphorProtocol::ScrollAxis::Vertical);
    if (!m_machine.beginSwipe(fingers, ctx.mode, stripVertical, /*suppressed=*/false)) {
        return false;
    }
    m_phase = Phase::Pending;
    m_activeType = TG::GestureType::Swipe;
    m_screenId = ctx.screenId;
    m_stripKey = ctx.stripKey;
    m_outputId = ctx.outputId;
    m_mode = ctx.mode;
    m_axis = ctx.axis;
    m_panActive = false;
    m_lastTimeUs = timeUs;
    m_pendingSwipeBegin = ITouchpadGestureHost::SwipeBeginSample{timeUs, fingers};
    m_bufferedSwipeUpdates.clear();
    return true;
}

bool TouchpadGestureRouter::onSwipeUpdate(qint64 timeUs, double dx, double dy)
{
    if (m_replaying || m_phase == Phase::Idle || m_phase == Phase::Replayed || m_activeType != TG::GestureType::Swipe) {
        return false;
    }
    if (m_phase == Phase::Cancelled) {
        return true;
    }
    const double dtSec =
        (m_lastTimeUs > 0 && timeUs > m_lastTimeUs) ? static_cast<double>(timeUs - m_lastTimeUs) / 1e6 : kDefaultDtSec;
    m_lastTimeUs = timeUs;

    const TG::SwipeUpdate upd = m_machine.updateSwipe(dx, dy, dtSec);
    if (!upd.axisLocked && upd.claimed) {
        if (m_bufferedSwipeUpdates.size() < kMaxBufferedSwipeUpdates) {
            m_bufferedSwipeUpdates.push_back(ITouchpadGestureHost::SwipeUpdateSample{timeUs, dx, dy});
        }
        return true;
    }
    if (!upd.claimed) {
        const auto beginCopy = m_pendingSwipeBegin;
        const auto updatesCopy = std::move(m_bufferedSwipeUpdates);
        m_bufferedSwipeUpdates.clear();
        m_phase = Phase::Replayed;
        const QScopedValueRollback<bool> guard(m_replaying, true);
        m_host.replayBufferedSwipe(beginCopy, updatesCopy);
        return false;
    }

    m_phase = Phase::Claimed;
    m_bufferedSwipeUpdates.clear();
    if (upd.continuousPan && !m_stripKey.isEmpty() && m_outputId.isValid()) {
        if (!m_panActive) {
            m_host.beginInteractivePan(m_stripKey, m_outputId, m_axis);
            m_panActive = true;
        }
        m_host.updateInteractivePan(m_stripKey, upd.panDeltaPx);
    }
    return true;
}

bool TouchpadGestureRouter::onSwipeEnd(qint64 /*timeUs*/)
{
    if (m_replaying || m_phase == Phase::Idle || m_activeType != TG::GestureType::Swipe) {
        return false;
    }
    if (m_phase == Phase::Cancelled) {
        resetGestureState();
        return true;
    }
    if (m_phase == Phase::Replayed) {
        resetGestureState();
        return false;
    }
    if (m_phase == Phase::Pending) {
        m_machine.cancel();
        const auto beginCopy = m_pendingSwipeBegin;
        const auto updatesCopy = std::move(m_bufferedSwipeUpdates);
        resetGestureState();
        const QScopedValueRollback<bool> guard(m_replaying, true);
        m_host.replayBufferedSwipe(beginCopy, updatesCopy);
        return false;
    }
    const TG::GestureOutcome outcome = m_machine.endSwipe();
    dispatchOutcome(outcome);
    resetGestureState();
    return true;
}

bool TouchpadGestureRouter::onSwipeCancelled(qint64 /*timeUs*/)
{
    if (m_replaying || m_phase == Phase::Idle || m_activeType != TG::GestureType::Swipe) {
        return false;
    }
    if (m_phase == Phase::Cancelled) {
        resetGestureState();
        return true;
    }
    if (m_phase == Phase::Replayed) {
        resetGestureState();
        return false;
    }
    if (m_phase == Phase::Pending) {
        m_machine.cancel();
        const auto beginCopy = m_pendingSwipeBegin;
        const auto updatesCopy = std::move(m_bufferedSwipeUpdates);
        resetGestureState();
        const QScopedValueRollback<bool> guard(m_replaying, true);
        m_host.replayBufferedSwipe(beginCopy, updatesCopy);
        return false;
    }
    const TG::GestureOutcome outcome = m_machine.cancel();
    dispatchOutcome(outcome);
    resetGestureState();
    return true;
}

bool TouchpadGestureRouter::onPinchBegin(qint64 timeUs, int fingers)
{
    if (m_replaying) {
        return false;
    }
    if (m_phase != Phase::Idle) {
        cancelActiveGesture();
        resetGestureState();
    }
    const ITouchpadGestureHost::TargetContext ctx = m_host.resolveCursorTarget();
    if (ctx.suppressed) {
        return false;
    }
    if (!m_machine.beginPinch(fingers, ctx.mode, /*suppressed=*/false)) {
        return false;
    }
    m_phase = Phase::Claimed;
    m_activeType = TG::GestureType::Pinch;
    m_screenId = ctx.screenId;
    m_stripKey = ctx.stripKey;
    m_outputId = ctx.outputId;
    m_mode = ctx.mode;
    m_axis = ctx.axis;
    m_panActive = false;
    m_lastTimeUs = timeUs;
    return true;
}

bool TouchpadGestureRouter::onPinchUpdate(qint64 timeUs, double scale)
{
    if (m_replaying || m_phase == Phase::Idle || m_activeType != TG::GestureType::Pinch) {
        return false;
    }
    if (m_phase == Phase::Cancelled) {
        return true;
    }
    if (m_phase != Phase::Claimed) {
        return false;
    }
    m_lastTimeUs = timeUs;
    m_machine.updatePinch(scale);
    return true;
}

bool TouchpadGestureRouter::onPinchEnd(qint64 /*timeUs*/)
{
    if (m_replaying || m_phase == Phase::Idle || m_activeType != TG::GestureType::Pinch) {
        return false;
    }
    if (m_phase == Phase::Cancelled) {
        resetGestureState();
        return true;
    }
    if (m_phase != Phase::Claimed) {
        return false;
    }
    const TG::GestureOutcome outcome = m_machine.endPinch();
    dispatchOutcome(outcome);
    resetGestureState();
    return true;
}

bool TouchpadGestureRouter::onPinchCancelled(qint64 /*timeUs*/)
{
    if (m_replaying || m_phase == Phase::Idle || m_activeType != TG::GestureType::Pinch) {
        return false;
    }
    if (m_phase == Phase::Cancelled) {
        resetGestureState();
        return true;
    }
    if (m_phase != Phase::Claimed) {
        return false;
    }
    const TG::GestureOutcome outcome = m_machine.cancel();
    dispatchOutcome(outcome);
    resetGestureState();
    return true;
}

bool TouchpadGestureRouter::onHoldBegin(qint64 timeUs, int fingers)
{
    if (m_replaying) {
        return false;
    }
    if (m_phase != Phase::Idle) {
        cancelActiveGesture();
        resetGestureState();
    }
    const ITouchpadGestureHost::TargetContext ctx = m_host.resolveCursorTarget();
    if (ctx.suppressed) {
        return false;
    }
    if (!m_machine.beginHold(fingers, ctx.mode, /*suppressed=*/false)) {
        return false;
    }
    m_phase = Phase::Claimed;
    m_activeType = TG::GestureType::Hold;
    m_screenId = ctx.screenId;
    m_stripKey = ctx.stripKey;
    m_outputId = ctx.outputId;
    m_mode = ctx.mode;
    m_axis = ctx.axis;
    m_panActive = false;
    m_lastTimeUs = timeUs;
    return true;
}

bool TouchpadGestureRouter::onHoldEnd(qint64 /*timeUs*/)
{
    if (m_replaying || m_phase == Phase::Idle || m_activeType != TG::GestureType::Hold) {
        return false;
    }
    if (m_phase == Phase::Cancelled) {
        resetGestureState();
        return true;
    }
    if (m_phase != Phase::Claimed) {
        return false;
    }
    const TG::GestureOutcome outcome = m_machine.endHold();
    dispatchOutcome(outcome);
    resetGestureState();
    return true;
}

bool TouchpadGestureRouter::onHoldCancelled(qint64 /*timeUs*/)
{
    if (m_replaying || m_phase == Phase::Idle || m_activeType != TG::GestureType::Hold) {
        return false;
    }
    if (m_phase == Phase::Cancelled) {
        resetGestureState();
        return true;
    }
    if (m_phase != Phase::Claimed) {
        return false;
    }
    const TG::GestureOutcome outcome = m_machine.cancel();
    dispatchOutcome(outcome);
    resetGestureState();
    return true;
}

} // namespace PlasmaZones
