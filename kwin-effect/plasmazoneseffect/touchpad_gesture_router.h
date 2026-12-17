// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorCompositor/HostTypes.h>
#include <PhosphorEngine/TouchpadGestures.h>
#include <PhosphorProtocol/ScrollAxisEnum.h>

#include <QString>
#include <QVector>

#include <optional>

namespace PlasmaZones {

/**
 * @brief KWin-free host seam for TouchpadGestureRouter.
 *
 * Implemented by TouchpadGestureInputFilter against KWin/StripViewAnimator/D-Bus
 * and by test doubles in plasmazones/tests/ui/effect/test_touchpad_gesture_filter.cpp.
 */
class ITouchpadGestureHost
{
public:
    struct TargetContext
    {
        QString screenId;
        QString stripKey;
        PhosphorCompositor::OutputId outputId;
        PhosphorEngine::TouchpadGestures::PlacementMode mode = PhosphorEngine::TouchpadGestures::PlacementMode::None;
        PhosphorProtocol::ScrollAxis axis = PhosphorProtocol::ScrollAxis::Horizontal;
        bool suppressed = false;
    };

    struct SwipeBeginSample
    {
        qint64 timeUs = 0;
        int fingers = 0;
    };

    struct SwipeUpdateSample
    {
        qint64 timeUs = 0;
        double dx = 0.0;
        double dy = 0.0;
    };

    virtual ~ITouchpadGestureHost() = default;

    [[nodiscard]] virtual TargetContext resolveCursorTarget() const = 0;
    virtual void replayBufferedSwipe(const SwipeBeginSample& begin, const QVector<SwipeUpdateSample>& updates) = 0;
    virtual void beginInteractivePan(const QString& stripKey, PhosphorCompositor::OutputId outputId,
                                     PhosphorProtocol::ScrollAxis axis) = 0;
    virtual void updateInteractivePan(const QString& stripKey, double panDeltaPx) = 0;
    [[nodiscard]] virtual double currentPanOffsetAlongAxis(const QString& stripKey) const = 0;
    virtual void finishInteractivePan(const QString& stripKey, bool cancelled) = 0;
    virtual void dispatchCommitScrollPan(const QString& screenId, double deltaPx, double velocityPxPerSec) = 0;
    virtual void dispatchTriggerGestureAction(const QString& screenId, int mode, int action, int direction) = 0;
};

/**
 * @brief Compositor-independent touchpad gesture phase/buffer/replay/pan router.
 *
 * Manages selective gesture claiming without wedging downstream recognizers or
 * Wayland clients:
 *  - Unbound finger counts return false on Begin immediately.
 *  - Candidate swipes buffer Begin and sub-deadzone Updates in Phase::Pending.
 *    If the locked axis is unbound, state transitions to Replayed/Idle BEFORE
 *    invoking ITouchpadGestureHost::replayBufferedSwipe() under a re-entrancy
 *    guard.
 *  - Cancelling mid-gesture (disable, mode switch, desktop switch, fullscreen
 *    effect, output removal) transitions Pending/Claimed gestures into
 *    Phase::Cancelled so remaining Update/End/Cancel events for that gesture
 *    are swallowed rather than leaking unpaired downstream.
 *  - Live config changes while a gesture is Pending/Claimed (and gestures
 *    remain enabled) are deferred until the gesture ends so sensitivity or
 *    direction flips never cause mid-pan discontinuities.
 */
class TouchpadGestureRouter
{
public:
    static constexpr int kMaxBufferedSwipeUpdates = 64;

    enum class Phase {
        Idle,
        Pending,
        Claimed,
        Replayed,
        Cancelled,
    };

    explicit TouchpadGestureRouter(ITouchpadGestureHost& host);

    void setConfig(const PhosphorEngine::TouchpadGestures::GestureConfig& config);
    [[nodiscard]] const PhosphorEngine::TouchpadGestures::GestureConfig& config() const noexcept
    {
        return m_machine.config();
    }

    [[nodiscard]] Phase phase() const noexcept
    {
        return m_phase;
    }

    [[nodiscard]] bool isPanActive() const noexcept
    {
        return m_panActive;
    }

    /// Cancels any active Pending/Claimed gesture, rolls back any live
    /// interactive pan, and enters Phase::Cancelled so remaining events for
    /// the physically active gesture drain without leaking unpaired downstream.
    void cancelActiveGesture();

    /// Resets router state during effect teardown without starting a new
    /// spring-back animation in the animator.
    void teardown();

    bool onSwipeBegin(qint64 timeUs, int fingers);
    bool onSwipeUpdate(qint64 timeUs, double dx, double dy);
    bool onSwipeEnd(qint64 timeUs);
    bool onSwipeCancelled(qint64 timeUs);

    bool onPinchBegin(qint64 timeUs, int fingers);
    bool onPinchUpdate(qint64 timeUs, double scale);
    bool onPinchEnd(qint64 timeUs);
    bool onPinchCancelled(qint64 timeUs);

    bool onHoldBegin(qint64 timeUs, int fingers);
    bool onHoldEnd(qint64 timeUs);
    bool onHoldCancelled(qint64 timeUs);

private:
    void dispatchOutcome(const PhosphorEngine::TouchpadGestures::GestureOutcome& outcome);
    void resetGestureState();

    ITouchpadGestureHost& m_host;
    PhosphorEngine::TouchpadGestures::GestureStateMachine m_machine;
    std::optional<PhosphorEngine::TouchpadGestures::GestureConfig> m_pendingConfig;

    Phase m_phase = Phase::Idle;
    PhosphorEngine::TouchpadGestures::GestureType m_activeType = PhosphorEngine::TouchpadGestures::GestureType::Swipe;
    bool m_replaying = false;

    QString m_screenId;
    QString m_stripKey;
    PhosphorCompositor::OutputId m_outputId;
    PhosphorEngine::TouchpadGestures::PlacementMode m_mode = PhosphorEngine::TouchpadGestures::PlacementMode::None;
    PhosphorProtocol::ScrollAxis m_axis = PhosphorProtocol::ScrollAxis::Horizontal;
    bool m_panActive = false;
    qint64 m_lastTimeUs = 0;

    ITouchpadGestureHost::SwipeBeginSample m_pendingSwipeBegin{};
    QVector<ITouchpadGestureHost::SwipeUpdateSample> m_bufferedSwipeUpdates;
};

} // namespace PlasmaZones
