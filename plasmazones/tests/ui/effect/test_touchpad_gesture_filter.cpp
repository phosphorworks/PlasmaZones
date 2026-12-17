// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plasmazoneseffect/touchpad_gesture_router.h"

#include <QTest>
#include <QVector>

#include <cmath>
#include <functional>

using namespace PlasmaZones;
namespace TG = PhosphorEngine::TouchpadGestures;

namespace {

class FakeGestureHost final : public ITouchpadGestureHost
{
public:
    struct ReplayedSwipe
    {
        SwipeBeginSample begin;
        QVector<SwipeUpdateSample> updates;
    };

    struct CommitCall
    {
        QString screenId;
        double deltaPx = 0.0;
        double velocityPxPerSec = 0.0;
    };

    struct ActionCall
    {
        QString screenId;
        int mode = 0;
        int action = 0;
        int direction = 0;
    };

    TargetContext target;
    std::function<void()> onReplayHook;

    QVector<ReplayedSwipe> replayedSwipes;
    int panBegins = 0;
    int panUpdates = 0;
    int panEnds = 0;
    int panCancels = 0;
    double simulatedPanOffset = 0.0;
    QVector<CommitCall> commitCalls;
    QVector<ActionCall> actionCalls;

    TargetContext resolveCursorTarget() const override
    {
        return target;
    }

    void replayBufferedSwipe(const SwipeBeginSample& begin, const QVector<SwipeUpdateSample>& updates) override
    {
        replayedSwipes.push_back(ReplayedSwipe{begin, updates});
        if (onReplayHook) {
            onReplayHook();
        }
    }

    void beginInteractivePan(const QString&, PhosphorCompositor::OutputId, PhosphorProtocol::ScrollAxis) override
    {
        ++panBegins;
    }

    void updateInteractivePan(const QString&, double panDeltaPx) override
    {
        ++panUpdates;
        simulatedPanOffset -= panDeltaPx;
    }

    double currentPanOffsetAlongAxis(const QString&) const override
    {
        return simulatedPanOffset;
    }

    void finishInteractivePan(const QString&, bool cancelled) override
    {
        if (cancelled) {
            ++panCancels;
        } else {
            ++panEnds;
        }
        simulatedPanOffset = 0.0;
    }

    void dispatchCommitScrollPan(const QString& screenId, double deltaPx, double velocityPxPerSec) override
    {
        commitCalls.push_back(CommitCall{screenId, deltaPx, velocityPxPerSec});
    }

    void dispatchTriggerGestureAction(const QString& screenId, int mode, int action, int direction) override
    {
        actionCalls.push_back(ActionCall{screenId, mode, action, direction});
    }
};

TG::GestureConfig makeTestConfig()
{
    TG::GestureConfig cfg;
    cfg.enabled = true;
    cfg.naturalScroll = false;
    cfg.swipeThreshold = 60.0;
    cfg.pinchThreshold = 0.20;
    cfg.axisLockDeadzone = 12.0;
    cfg.panSensitivity = 1.0;
    cfg.bindings = {
        {TG::PlacementMode::Scroll, TG::GestureType::Swipe, 3, TG::GestureDirection::AlongAxis,
         TG::GestureAction::ScrollPanStrip},
        {TG::PlacementMode::Snap, TG::GestureType::Swipe, 3, TG::GestureDirection::Left,
         TG::GestureAction::SnapFocusDirection},
        {TG::PlacementMode::Snap, TG::GestureType::Swipe, 3, TG::GestureDirection::Right,
         TG::GestureAction::SnapFocusDirection},
        {TG::PlacementMode::Snap, TG::GestureType::Pinch, 3, TG::GestureDirection::PinchIn,
         TG::GestureAction::SnapToggleOverlay},
        {TG::PlacementMode::Snap, TG::GestureType::Hold, 3, TG::GestureDirection::Any,
         TG::GestureAction::SnapToggleFloat},
    };
    return cfg;
}

} // namespace

class TestTouchpadGestureFilter : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void unboundFingerCountPassesThroughImmediately();
    void bufferedSwipeReplaysOnUnboundAxisAndPendingEnd();
    void replayBufferCapsAtMaxAndIsReentrantSafe();
    void midGestureCancelDrainsWithoutLeakingUnpairedEvents();
    void midGestureConfigUpdateDefersUntilEndAndDisableCancels();
    void continuousPanCommitsRenderedOffsetIncludingCapturedSpring();
    void sameTimestampUpdateUsesSafeDefaultDt();
    void pinchAndHoldClaimingAndTypeGating();
    void teardownResetsWithoutStartingSpring();
};

void TestTouchpadGestureFilter::unboundFingerCountPassesThroughImmediately()
{
    FakeGestureHost host;
    host.target.screenId = QStringLiteral("DP-1");
    host.target.mode = TG::PlacementMode::Snap;

    TouchpadGestureRouter router(host);
    router.setConfig(makeTestConfig());

    // 2-finger swipe has no binding: returns false on Begin immediately.
    QVERIFY(!router.onSwipeBegin(1000, 2));
    QCOMPARE(router.phase(), TouchpadGestureRouter::Phase::Idle);
    QVERIFY(!router.onSwipeUpdate(2000, 50.0, 0.0));
    QVERIFY(!router.onSwipeEnd(3000));
    QVERIFY(host.replayedSwipes.isEmpty());
    QVERIFY(host.actionCalls.isEmpty());

    // Suppressed context also declines immediately.
    host.target.suppressed = true;
    QVERIFY(!router.onSwipeBegin(4000, 3));
    QCOMPARE(router.phase(), TouchpadGestureRouter::Phase::Idle);
}

void TestTouchpadGestureFilter::bufferedSwipeReplaysOnUnboundAxisAndPendingEnd()
{
    FakeGestureHost host;
    host.target.screenId = QStringLiteral("DP-1");
    host.target.mode = TG::PlacementMode::Snap;

    TouchpadGestureRouter router(host);
    router.setConfig(makeTestConfig());

    // 3-finger vertical swipe in Snap mode (only Left/Right bound):
    // Deadzone update buffers, axis-locking update replays Begin + buffered update and returns false.
    QVERIFY(router.onSwipeBegin(1000, 3));
    QCOMPARE(router.phase(), TouchpadGestureRouter::Phase::Pending);
    QVERIFY(router.onSwipeUpdate(17000, 1.0, 4.0));
    QCOMPARE(router.phase(), TouchpadGestureRouter::Phase::Pending);
    QVERIFY(!router.onSwipeUpdate(33000, 0.0, 20.0));
    QCOMPARE(router.phase(), TouchpadGestureRouter::Phase::Replayed);
    QCOMPARE(host.replayedSwipes.size(), 1);
    QCOMPARE(host.replayedSwipes[0].begin.fingers, 3);
    QCOMPARE(host.replayedSwipes[0].updates.size(), 1);
    // Remaining updates and End pass through unchecked.
    QVERIFY(!router.onSwipeUpdate(49000, 0.0, 30.0));
    QVERIFY(!router.onSwipeEnd(65000));
    QCOMPARE(router.phase(), TouchpadGestureRouter::Phase::Idle);

    // Ending while still Pending (never left deadzone) also replays cleanly.
    host.replayedSwipes.clear();
    QVERIFY(router.onSwipeBegin(100000, 3));
    QVERIFY(router.onSwipeUpdate(116000, 2.0, 1.0));
    QVERIFY(!router.onSwipeEnd(132000));
    QCOMPARE(router.phase(), TouchpadGestureRouter::Phase::Idle);
    QCOMPARE(host.replayedSwipes.size(), 1);
    QCOMPARE(host.replayedSwipes[0].updates.size(), 1);

    // Cancelling while still Pending also replays cleanly.
    host.replayedSwipes.clear();
    QVERIFY(router.onSwipeBegin(200000, 3));
    QVERIFY(router.onSwipeUpdate(216000, 2.0, 1.0));
    QVERIFY(!router.onSwipeCancelled(232000));
    QCOMPARE(router.phase(), TouchpadGestureRouter::Phase::Idle);
    QCOMPARE(host.replayedSwipes.size(), 1);
}

void TestTouchpadGestureFilter::replayBufferCapsAtMaxAndIsReentrantSafe()
{
    FakeGestureHost host;
    host.target.screenId = QStringLiteral("DP-1");
    host.target.mode = TG::PlacementMode::Snap;

    TouchpadGestureRouter router(host);
    router.setConfig(makeTestConfig());

    // Push more than kMaxBufferedSwipeUpdates tiny sub-deadzone updates.
    QVERIFY(router.onSwipeBegin(1000, 3));
    for (int i = 0; i < TouchpadGestureRouter::kMaxBufferedSwipeUpdates + 20; ++i) {
        QVERIFY(router.onSwipeUpdate(1000 + (i + 1) * 1000, 0.0, 0.05));
    }

    // Re-entrant callbacks during replay (both swipe events and cancelActiveGesture)
    // must not loop or corrupt phase state.
    bool sawReplayedPhaseInHook = false;
    bool reentrantBegin = true;
    bool reentrantUpdate = true;
    host.onReplayHook = [&]() {
        sawReplayedPhaseInHook = (router.phase() == TouchpadGestureRouter::Phase::Replayed);
        reentrantBegin = router.onSwipeBegin(1000, 3);
        reentrantUpdate = router.onSwipeUpdate(2000, 0.0, 1.0);
        router.cancelActiveGesture();
    };
    QVERIFY(!router.onSwipeUpdate(100000, 0.0, 30.0));
    QVERIFY(sawReplayedPhaseInHook);
    QVERIFY(!reentrantBegin);
    QVERIFY(!reentrantUpdate);
    QCOMPARE(host.replayedSwipes.size(), 1);
    QCOMPARE(host.replayedSwipes[0].updates.size(), TouchpadGestureRouter::kMaxBufferedSwipeUpdates);
    // Re-entrant cancelActiveGesture() on Replayed reset cleanly to Idle without entering Cancelled.
    QCOMPARE(router.phase(), TouchpadGestureRouter::Phase::Idle);
}

void TestTouchpadGestureFilter::midGestureCancelDrainsWithoutLeakingUnpairedEvents()
{
    FakeGestureHost host;
    host.target.screenId = QStringLiteral("DP-1");
    host.target.stripKey = QStringLiteral("DP-1");
    host.target.outputId = PhosphorCompositor::OutputId{1};
    host.target.mode = TG::PlacementMode::Scroll;

    TouchpadGestureRouter router(host);
    router.setConfig(makeTestConfig());

    // Claimed scrolling pan cancelled mid-gesture (e.g. desktop switch / fullscreen effect).
    QVERIFY(router.onSwipeBegin(1000, 3));
    QVERIFY(router.onSwipeUpdate(17000, 30.0, 0.0));
    QCOMPARE(router.phase(), TouchpadGestureRouter::Phase::Claimed);
    QCOMPARE(host.panBegins, 1);

    router.cancelActiveGesture();
    QCOMPARE(router.phase(), TouchpadGestureRouter::Phase::Cancelled);
    QCOMPARE(host.panCancels, 1);
    QVERIFY(host.commitCalls.isEmpty());

    // Subsequent Update and End for the cancelled swipe MUST be swallowed (return true)
    // so downstream recognizers never receive unpaired Update/End without Begin.
    QVERIFY(router.onSwipeUpdate(33000, 40.0, 0.0));
    QCOMPARE(router.phase(), TouchpadGestureRouter::Phase::Cancelled);
    QVERIFY(router.onSwipeEnd(49000));
    QCOMPARE(router.phase(), TouchpadGestureRouter::Phase::Idle);
    QVERIFY(host.commitCalls.isEmpty());
    QVERIFY(host.replayedSwipes.isEmpty());

    // Interrupted Begin while Cancelled/Claimed resets cleanly and starts a new gesture.
    QVERIFY(router.onSwipeBegin(100000, 3));
    QVERIFY(router.onSwipeUpdate(116000, 25.0, 0.0));
    router.cancelActiveGesture();
    QCOMPARE(router.phase(), TouchpadGestureRouter::Phase::Cancelled);
    QVERIFY(router.onSwipeBegin(200000, 3));
    QCOMPARE(router.phase(), TouchpadGestureRouter::Phase::Pending);
}

void TestTouchpadGestureFilter::midGestureConfigUpdateDefersUntilEndAndDisableCancels()
{
    FakeGestureHost host;
    host.target.screenId = QStringLiteral("DP-1");
    host.target.stripKey = QStringLiteral("DP-1");
    host.target.outputId = PhosphorCompositor::OutputId{1};
    host.target.mode = TG::PlacementMode::Scroll;

    TouchpadGestureRouter router(host);
    TG::GestureConfig cfg = makeTestConfig();
    router.setConfig(cfg);

    // Start a continuous pan with panSensitivity = 1.0, naturalScroll = false.
    QVERIFY(router.onSwipeBegin(1000, 3));
    QVERIFY(router.onSwipeUpdate(17000, 30.0, 0.0));
    QCOMPARE(router.phase(), TouchpadGestureRouter::Phase::Claimed);
    QVERIFY(std::abs(host.simulatedPanOffset - (-30.0)) < 1e-6);

    // Flip naturalScroll and double panSensitivity mid-pan: must defer until End so
    // the next update does NOT jump discontinuously.
    TG::GestureConfig updated = cfg;
    updated.naturalScroll = true;
    updated.panSensitivity = 2.0;
    router.setConfig(updated);
    QCOMPARE(router.config().naturalScroll, false);

    QVERIFY(router.onSwipeUpdate(33000, 20.0, 0.0));
    QVERIFY(std::abs(host.simulatedPanOffset - (-50.0)) < 1e-6);
    QVERIFY(router.onSwipeEnd(49000));
    QCOMPARE(router.phase(), TouchpadGestureRouter::Phase::Idle);
    // Deferred config is now applied cleanly.
    QCOMPARE(router.config().naturalScroll, true);
    QCOMPARE(router.config().panSensitivity, 2.0);

    // Disabling gestures mid-gesture cancels immediately into Cancelled drain state.
    host.commitCalls.clear();
    QVERIFY(router.onSwipeBegin(100000, 3));
    QVERIFY(router.onSwipeUpdate(116000, 30.0, 0.0));
    TG::GestureConfig disabled = updated;
    disabled.enabled = false;
    router.setConfig(disabled);
    QCOMPARE(router.phase(), TouchpadGestureRouter::Phase::Cancelled);
    QVERIFY(router.onSwipeUpdate(132000, 30.0, 0.0));
    QVERIFY(router.onSwipeEnd(148000));
    QCOMPARE(router.phase(), TouchpadGestureRouter::Phase::Idle);
    QVERIFY(host.commitCalls.isEmpty());
}

void TestTouchpadGestureFilter::continuousPanCommitsRenderedOffsetIncludingCapturedSpring()
{
    FakeGestureHost host;
    host.target.screenId = QStringLiteral("DP-1");
    host.target.stripKey = QStringLiteral("DP-1");
    host.target.outputId = PhosphorCompositor::OutputId{1};
    host.target.mode = TG::PlacementMode::Scroll;
    // Simulate grabbing a mid-flight scroll spring with +200px offset already active.
    host.simulatedPanOffset = 200.0;

    TouchpadGestureRouter router(host);
    router.setConfig(makeTestConfig());

    QVERIFY(router.onSwipeBegin(1000, 3));
    QVERIFY(router.onSwipeUpdate(17000, 50.0, 0.0));
    // rendered offset = +200 - 50 = +150 -> commit delta relative to committed target = -150.
    QVERIFY(router.onSwipeEnd(33000));
    QCOMPARE(host.panEnds, 1);
    QCOMPARE(host.commitCalls.size(), 1);
    QCOMPARE(host.commitCalls[0].screenId, QStringLiteral("DP-1"));
    QVERIFY(std::abs(host.commitCalls[0].deltaPx - (-150.0)) < 1e-6);
}

void TestTouchpadGestureFilter::sameTimestampUpdateUsesSafeDefaultDt()
{
    FakeGestureHost host;
    host.target.screenId = QStringLiteral("DP-1");
    host.target.stripKey = QStringLiteral("DP-1");
    host.target.outputId = PhosphorCompositor::OutputId{1};
    host.target.mode = TG::PlacementMode::Scroll;

    TouchpadGestureRouter router(host);
    router.setConfig(makeTestConfig());

    // Two updates at identical timestamp (0 us delta) must use 0.016s fallback
    // rather than clamping 0.0 -> 0.001s (which would spike velocity 16x to 20000 px/s).
    QVERIFY(router.onSwipeBegin(5000, 3));
    QVERIFY(router.onSwipeUpdate(5000, 20.0, 0.0));
    QVERIFY(router.onSwipeEnd(5000));
    QCOMPARE(host.commitCalls.size(), 1);
    QVERIFY2(
        std::abs(host.commitCalls[0].velocityPxPerSec) < 2500.0,
        qPrintable(
            QStringLiteral("Velocity spiked on same-timestamp update: %1").arg(host.commitCalls[0].velocityPxPerSec)));
}

void TestTouchpadGestureFilter::pinchAndHoldClaimingAndTypeGating()
{
    FakeGestureHost host;
    host.target.screenId = QStringLiteral("DP-1");
    host.target.mode = TG::PlacementMode::Snap;

    TouchpadGestureRouter router(host);
    router.setConfig(makeTestConfig());

    // 3-finger PinchIn claims and dispatches SnapToggleOverlay; mismatched Swipe/Hold events return false.
    QVERIFY(router.onPinchBegin(1000, 3));
    QVERIFY(!router.onSwipeUpdate(2000, 10.0, 0.0));
    QVERIFY(!router.onHoldEnd(2500));
    QVERIFY(router.onPinchUpdate(3000, 0.70));
    QVERIFY(router.onPinchEnd(4000));
    QCOMPARE(host.actionCalls.size(), 1);
    QCOMPARE(host.actionCalls[0].action, static_cast<int>(TG::GestureAction::SnapToggleOverlay));

    // Cancelled pinch drains cleanly on mid-gesture cancel.
    host.actionCalls.clear();
    QVERIFY(router.onPinchBegin(10000, 3));
    router.cancelActiveGesture();
    QVERIFY(router.onPinchUpdate(11000, 0.50));
    QVERIFY(router.onPinchCancelled(12000));
    QCOMPARE(router.phase(), TouchpadGestureRouter::Phase::Idle);
    QVERIFY(host.actionCalls.isEmpty());

    // 3-finger Hold claims and dispatches SnapToggleFloat.
    QVERIFY(router.onHoldBegin(20000, 3));
    QVERIFY(router.onHoldEnd(25000));
    QCOMPARE(host.actionCalls.size(), 1);
    QCOMPARE(host.actionCalls[0].action, static_cast<int>(TG::GestureAction::SnapToggleFloat));
}

void TestTouchpadGestureFilter::teardownResetsWithoutStartingSpring()
{
    FakeGestureHost host;
    host.target.screenId = QStringLiteral("DP-1");
    host.target.stripKey = QStringLiteral("DP-1");
    host.target.outputId = PhosphorCompositor::OutputId{1};
    host.target.mode = TG::PlacementMode::Scroll;

    TouchpadGestureRouter router(host);
    router.setConfig(makeTestConfig());

    QVERIFY(router.onSwipeBegin(1000, 3));
    QVERIFY(router.onSwipeUpdate(17000, 30.0, 0.0));
    QCOMPARE(host.panBegins, 1);

    router.teardown();
    QCOMPARE(router.phase(), TouchpadGestureRouter::Phase::Idle);
    QCOMPARE(host.panCancels, 0);
    QCOMPARE(host.panEnds, 0);
}

QTEST_MAIN(TestTouchpadGestureFilter)
#include "test_touchpad_gesture_filter.moc"
