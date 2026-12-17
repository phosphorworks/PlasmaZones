// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "touchpad_gesture_router.h"

#include <input.h>
#include <input_event.h>

namespace PlasmaZones {

class PlasmaZonesEffect;

/**
 * @brief KWin 6 InputEventFilter adapter around TouchpadGestureRouter.
 *
 * Installed at KWin::InputFilterOrder::GlobalShortcut (LIFO within equal
 * weight), deterministically running after LockScreen/DragAndDrop/TabBox and
 * immediately before KWin's GlobalShortcutFilter.
 */
class TouchpadGestureInputFilter : public KWin::InputEventFilter, private ITouchpadGestureHost
{
public:
    explicit TouchpadGestureInputFilter(PlasmaZonesEffect* effect);
    ~TouchpadGestureInputFilter() override;

    void setConfig(const PhosphorEngine::TouchpadGestures::GestureConfig& config);
    [[nodiscard]] const PhosphorEngine::TouchpadGestures::GestureConfig& config() const noexcept
    {
        return m_router.config();
    }

    /// Cancels any active gesture and rolls back any live interactive strip pan.
    void cancelActiveGesture();

    bool swipeGestureBegin(KWin::PointerSwipeGestureBeginEvent* event) override;
    bool swipeGestureUpdate(KWin::PointerSwipeGestureUpdateEvent* event) override;
    bool swipeGestureEnd(KWin::PointerSwipeGestureEndEvent* event) override;
    bool swipeGestureCancelled(KWin::PointerSwipeGestureCancelEvent* event) override;

    bool pinchGestureBegin(KWin::PointerPinchGestureBeginEvent* event) override;
    bool pinchGestureUpdate(KWin::PointerPinchGestureUpdateEvent* event) override;
    bool pinchGestureEnd(KWin::PointerPinchGestureEndEvent* event) override;
    bool pinchGestureCancelled(KWin::PointerPinchGestureCancelEvent* event) override;

    bool holdGestureBegin(KWin::PointerHoldGestureBeginEvent* event) override;
    bool holdGestureEnd(KWin::PointerHoldGestureEndEvent* event) override;
    bool holdGestureCancelled(KWin::PointerHoldGestureCancelEvent* event) override;

private:
    TargetContext resolveCursorTarget() const override;
    void replayBufferedSwipe(const SwipeBeginSample& begin, const QVector<SwipeUpdateSample>& updates) override;
    void beginInteractivePan(const QString& stripKey, PhosphorCompositor::OutputId outputId,
                             PhosphorProtocol::ScrollAxis axis) override;
    void updateInteractivePan(const QString& stripKey, double panDeltaPx) override;
    double currentPanOffsetAlongAxis(const QString& stripKey) const override;
    void finishInteractivePan(const QString& stripKey, bool cancelled) override;
    void dispatchCommitScrollPan(const QString& screenId, double deltaPx, double velocityPxPerSec) override;
    void dispatchTriggerGestureAction(const QString& screenId, int mode, int action, int direction) override;

    PlasmaZonesEffect* m_effect;
    TouchpadGestureRouter m_router;
};

} // namespace PlasmaZones
