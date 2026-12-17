// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// StripViewAnimator: the one spring that makes a scrolling strip move as a
// rigid object instead of as N independently sprung columns.
//
// StripViewAnimator keys outputs by PhosphorCompositor::OutputId values and
// passes them to the clock and repaint callbacks. This suite drives it with
// synthetic OutputId values, strip keys, and a hand-driven clock. No compositor
// is needed.

#include "compositor/stripviewanimator.h"
#include <PhosphorAnimation/Curve.h>
#include <PhosphorAnimation/Easing.h>
#include <PhosphorAnimation/IMotionClock.h>

#include <QtTest>

#include <limits>
#include <memory>

using namespace PlasmaZones;

/// Hand-driven clock: the test decides what "now" is, so a leg can be stepped
/// to any point of its curve deterministically. Deliberately NOT in an
/// anonymous namespace — it is a member type of the test class below, and an
/// internal-linkage member of an external-linkage class is ill-formed enough
/// for GCC to warn (-Wsubobject-linkage).
class FakeClock final : public PhosphorAnimation::IMotionClock
{
public:
    std::chrono::nanoseconds now() const override
    {
        return m_now;
    }
    qreal refreshRate() const override
    {
        return 60.0;
    }
    void requestFrame() override
    {
        ++frameRequests;
    }
    const void* epochIdentity() const override
    {
        return IMotionClock::steadyClockEpoch();
    }

    void advanceMs(int ms)
    {
        m_now += std::chrono::milliseconds(ms);
    }

    int frameRequests = 0;

private:
    std::chrono::nanoseconds m_now{0};
};

namespace {

/// Opaque stand-ins for outputs. Never dereferenced, only compared.
PhosphorCompositor::OutputId fakeOutputA()
{
    return PhosphorCompositor::OutputId{1};
}
PhosphorCompositor::OutputId fakeOutputB()
{
    return PhosphorCompositor::OutputId{2};
}

/// The strip keys of an unsplit output A and B, and of two virtual screens
/// sharing output A.
QString stripA()
{
    return QStringLiteral("A");
}
QString stripB()
{
    return QStringLiteral("B");
}
QString leftOfA()
{
    return QStringLiteral("A/vs:0");
}
QString rightOfA()
{
    return QStringLiteral("A/vs:1");
}

} // namespace

class TestStripViewAnimator : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init();
    void offsetResolvesOntoTheOutputsOwnAxis();
    void axisForAnswersPerOutputAndOutlivesTheLeg();
    void anAxisFlipCancelsRatherThanRetargets();
    void offsetStartsAtDeltaAndSettlesToZero();
    void secondDeltaMidFlightAccumulatesWithoutJumping();
    void outputsAreIndependent();
    void disabledPlacesOutright();
    void missingClockLeavesViewAtRest();
    void absurdDeltaIsClamped();
    void repaintsAreRequestedWhileInFlight();
    void reapingAClockDropsOnlyItsOwnOutput();
    void forgettingAnOutputDropsItsAccumulator();
    void batchDeltaReportsWhetherALegStarted();
    void midLegClockSwapRebindsWithoutRestarting();
    void twoStripsOnOneOutputSpringIndependently();
    void anyStripAnimatingAnswersForTheOutput();
    void forgettingAStripLeavesItsSibling();
    void forgettingAnOutputDropsEveryStripOnIt();
    void repaintFollowsTheStripsOutput();
    void axisIsPerStrip();
    void interactivePanTracksOffsetAndSpringsBackOnCancel();
    void interactivePanHandsOffToBatchDeltaWithZeroJump();
    void interactivePanCapturesInFlightSpringOffset();
    void interactivePanWorksOnVerticalStrip();
    void interactivePanHandlesMidPanBatchImmediateAndAxisFlip();
    void interactivePanEdgeGuardsAndDisabledClocklessRepaint();

private:
    std::unique_ptr<FakeClock> m_clock;
    std::unique_ptr<StripViewAnimator> m_animator;
    int m_repaints = 0;
    QList<PhosphorCompositor::OutputId> m_repaintedOutputs;

    /// AnimatedValue latches its start time on the FIRST advance() rather than
    /// in start(), so a fresh leg needs one tick before wall time means
    /// anything to it. The effect gets this for free, because every
    /// prePaintScreen advances, but a hand-driven clock has to say it. A
    /// retargeted leg needs no latch: its new segment starts at the last tick,
    /// so the next tick moves it by the time since that tick.
    void latch()
    {
        m_animator->advanceAnimations();
    }

    /// Step the clock and the leg together.
    void tick(int ms)
    {
        m_clock->advanceMs(ms);
        m_animator->advanceAnimations();
    }

    /// A short linear leg, so a step to the midpoint has an exactly
    /// predictable value — a spring's ringing would make the assertions
    /// approximate for no gain. The spring path is the library's concern and
    /// is covered by test_animatedvalue_scalar.
    void useLinearProfile(int durationMs)
    {
        // A cubic bezier through (0,0) and (1,1) IS the identity — the library
        // ships no named Linear, and building one here beats asserting against
        // a default ease's exact shape.
        auto linear = std::make_shared<PhosphorAnimation::Easing>();
        linear->x1 = 0.0;
        linear->y1 = 0.0;
        linear->x2 = 1.0;
        linear->y2 = 1.0;
        m_profile.curve = std::move(linear);
        m_profile.duration = durationMs;
    }

    /// The profile arrives per batch (the caller resolves the scrolling.view
    /// motion node), so every call site hands it in.
    ///
    /// The delta is a signed scalar ALONG @p axis, which defaults to
    /// horizontal so every pre-existing case keeps its meaning unchanged.
    /// Hands applyBatchDelta's verdict through: the bool is the SOLE input to
    /// the tiling handler's startedViewScreens set, which gates the
    /// residual-origin viewDelta branch — so the return arms are contract,
    /// not convenience, and batchDeltaReportsWhetherALegStarted pins them.
    bool scroll(const QString& strip, PhosphorCompositor::OutputId output, int delta,
                PhosphorProtocol::ScrollAxis axis = PhosphorProtocol::ScrollAxis::Horizontal)
    {
        return m_animator->applyBatchDelta(strip, output, delta, axis, m_profile);
    }

    PhosphorAnimation::Profile m_profile;
};

void TestStripViewAnimator::init()
{
    m_clock = std::make_unique<FakeClock>();
    m_repaints = 0;
    m_animator = std::make_unique<StripViewAnimator>();
    m_animator->setOutputClockResolver([this](PhosphorCompositor::OutputId) {
        return m_clock.get();
    });
    m_animator->setRepaintRequest([this](PhosphorCompositor::OutputId output) {
        ++m_repaints;
        m_repaintedOutputs.append(output);
    });
    m_repaintedOutputs.clear();
    useLinearProfile(100);
}

/// offsetFor resolves the scalar onto the output's own axis, so a paint site
/// cannot put it in the wrong component — which is the whole reason it returns
/// a point rather than a number.
void TestStripViewAnimator::offsetResolvesOntoTheOutputsOwnAxis()
{
    scroll(stripA(), fakeOutputA(), 600, PhosphorProtocol::ScrollAxis::Horizontal);
    latch();
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 600.0);
    QCOMPARE(m_animator->offsetFor(stripA()), QPointF(600.0, 0.0));

    // A second output, running vertically at the same moment: the same scalar
    // resolves onto y instead. Mixed orientations coexist, which is why the
    // axis is held per output rather than globally.
    scroll(stripB(), fakeOutputB(), 600, PhosphorProtocol::ScrollAxis::Vertical);
    latch();
    QCOMPARE(m_animator->offsetAlongAxis(stripB()), 600.0);
    QCOMPARE(m_animator->offsetFor(stripB()), QPointF(0.0, 600.0));

    // At rest it is a null point on either axis, not a zero in one component.
    tick(1000);
    QCOMPARE(m_animator->offsetFor(stripA()), QPointF());
    QCOMPARE(m_animator->offsetFor(stripB()), QPointF());
}

/// axisFor is not an accessor nobody reads: the strip shader pass asks it for
/// every screen it draws and binds the answer as `iStripAxis`, which is what
/// every ported pack multiplies its displacement by. A wrong answer smears the
/// whole pack along the axis the strip does not have, with no error anywhere.
///
/// The half that is easy to get wrong is the RESTING one. offsetAlongAxis and
/// offsetFor both go quiet once a leg settles, so it would look reasonable for
/// the axis to go quiet with them — but the map entry deliberately outlives the
/// leg (only forgetOutput, reset and the clock reap erase it), and the shader
/// pass keeps drawing for as long as its own fade runs. A settled vertical
/// strip that started answering Horizontal would flip the pack mid-fade.
void TestStripViewAnimator::axisForAnswersPerOutputAndOutlivesTheLeg()
{
    // Never seen: Horizontal, the historical layout and the only safe answer
    // before any batch has named an axis.
    QCOMPARE(m_animator->axisFor(stripA()), PhosphorProtocol::ScrollAxis::Horizontal);
    QCOMPARE(m_animator->axisFor(QString()), PhosphorProtocol::ScrollAxis::Horizontal);

    scroll(stripA(), fakeOutputA(), 600, PhosphorProtocol::ScrollAxis::Vertical);
    latch();
    QCOMPARE(m_animator->axisFor(stripA()), PhosphorProtocol::ScrollAxis::Vertical);
    // Per output, not global: a landscape monitor beside the portrait one keeps
    // its own answer, which is the whole reason the axis is held in the map.
    QCOMPARE(m_animator->axisFor(stripB()), PhosphorProtocol::ScrollAxis::Horizontal);
    scroll(stripB(), fakeOutputB(), 600, PhosphorProtocol::ScrollAxis::Horizontal);
    latch();
    QCOMPARE(m_animator->axisFor(stripA()), PhosphorProtocol::ScrollAxis::Vertical);
    QCOMPARE(m_animator->axisFor(stripB()), PhosphorProtocol::ScrollAxis::Horizontal);

    // The leg settles; the axis does not.
    tick(1000);
    QVERIFY2(!m_animator->isAnimatingOn(stripA()), "precondition: the leg has settled");
    QCOMPARE(m_animator->axisFor(stripA()), PhosphorProtocol::ScrollAxis::Vertical);

    // Disconnect drops the entry, so the next answer is the never-seen one
    // again — a hotplug landing a new output at the freed address must not
    // inherit the old one's orientation.
    m_animator->forgetOutput(fakeOutputA());
    QCOMPARE(m_animator->axisFor(stripA()), PhosphorProtocol::ScrollAxis::Horizontal);

    // reset() (daemon loss) clears every output's axis the same way.
    scroll(stripA(), fakeOutputA(), 400, PhosphorProtocol::ScrollAxis::Vertical);
    latch();
    QCOMPARE(m_animator->axisFor(stripA()), PhosphorProtocol::ScrollAxis::Vertical);
    m_animator->reset();
    QCOMPARE(m_animator->axisFor(stripA()), PhosphorProtocol::ScrollAxis::Horizontal);
}

/// An axis flip under a LIVE leg cancels it. Retargeting would carry sideways
/// momentum into a vertical slide, and the accumulated view coordinate would
/// keep measuring distance along an axis the strip no longer has.
///
/// What is pinned here is the CANCEL, and only the cancel. The flip arm also
/// resets the accumulator to zero, and no assertion below can see that: the
/// accumulator's origin is arbitrary by construction (a leg always runs from
/// the previous committed value to the new one, and every reader takes the
/// DIFFERENCE `committed - animated`), so dropping `motion.committed = 0.0`
/// leaves every number in this test byte-identical. That line is unobservable
/// through the public surface rather than untested through an oversight, which
/// is why no leg is constructed for it.
void TestStripViewAnimator::anAxisFlipCancelsRatherThanRetargets()
{
    scroll(stripA(), fakeOutputA(), 600, PhosphorProtocol::ScrollAxis::Horizontal);
    latch();
    tick(50);
    QVERIFY2(m_animator->isAnimatingOn(stripA()), "precondition: a horizontal leg is mid-flight");

    // The rotation lands. A new batch arrives on the other axis. The flip
    // arm damages the output BEFORE canceling (the offset the dying leg was
    // contributing vanishes with the cancel, and nothing else repaints the
    // stale frame away) — pinned by the repaint count, which deleting that
    // arm's request left unchanged before this.
    const int repaintsBeforeFlip = m_repaints;
    scroll(stripA(), fakeOutputA(), 300, PhosphorProtocol::ScrollAxis::Vertical);
    QVERIFY2(m_repaints > repaintsBeforeFlip, "the axis flip must damage the output it cancels");
    latch();

    // The new leg runs on the new axis, and it starts from the flip rather
    // than from wherever the canceled horizontal leg had reached: a fresh
    // 300 delta means a 300 offset, not 300 plus the old leg's remainder.
    QCOMPARE(m_animator->offsetFor(stripA()), QPointF(0.0, 300.0));
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 300.0);

    tick(1000);
    QCOMPARE(m_animator->offsetFor(stripA()), QPointF());
}

void TestStripViewAnimator::offsetStartsAtDeltaAndSettlesToZero()
{
    // The contract the paint path reads: at the instant a batch lands, the
    // offset is exactly the delta, which puts every carried window back where
    // it was rendered. It then rings out to zero, where the strip agrees with
    // its committed geometry.
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 0.0);

    scroll(stripA(), fakeOutputA(), 600);
    QVERIFY(m_animator->isAnimatingOn(stripA()));
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 600.0);
    latch();
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 600.0);

    tick(50);
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 300.0);

    tick(50);
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 0.0);
    QVERIFY(!m_animator->isAnimatingOn(stripA()));
    QVERIFY(!m_animator->hasActiveAnimations());
}

void TestStripViewAnimator::secondDeltaMidFlightAccumulatesWithoutJumping()
{
    // The held-arrow-key case, and the reason the animated value is the
    // ABSOLUTE view rather than the offset.
    //
    // Halfway through a 600px leg the strip is 300px behind its committed
    // geometry. A second 600px scroll lands: committed geometry moves another
    // 600px, so the strip is now 900px behind — the old remainder PLUS the new
    // step. What must NOT happen is the offset resetting to 600 (the new delta
    // alone), which is what animating the offset directly would give, because
    // that would teleport the strip forward by 300px mid-slide.
    scroll(stripA(), fakeOutputA(), 600);
    latch();
    tick(50);
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 300.0);

    scroll(stripA(), fakeOutputA(), 600);
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 900.0);

    // The retarget keeps the time base of the leg: its new segment starts at
    // the last tick, so the first tick after it moves the strip with no latch.
    // A held key retargets on every repeat, and a retarget that waited a tick
    // to latch lost a frame of motion on each. The new 100 ms linear segment
    // runs from the 900 offset, so 50 ms later the strip is halfway there.
    tick(50);
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 450.0);

    // And it still converges rather than accumulating forever.
    tick(500);
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 0.0);
}

void TestStripViewAnimator::outputsAreIndependent()
{
    // One spring PER STRIP: a scroll on one monitor must not offset the strip
    // on another. The paint path reads offsetFor with the window's own strip,
    // so a shared value would drag every other strip sideways.
    scroll(stripA(), fakeOutputA(), 400);
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 400.0);
    QCOMPARE(m_animator->offsetAlongAxis(stripB()), 0.0);
    QVERIFY(!m_animator->isAnimatingOn(stripB()));

    scroll(stripB(), fakeOutputB(), -200);
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 400.0);
    QCOMPARE(m_animator->offsetAlongAxis(stripB()), -200.0);

    // Dropping one output leaves the other's leg untouched.
    m_animator->forgetOutput(fakeOutputB());
    QCOMPARE(m_animator->offsetAlongAxis(stripB()), 0.0);
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 400.0);
}

void TestStripViewAnimator::disabledPlacesOutright()
{
    // With animations off a scroll must place the strip outright, which means
    // an offset of zero — never a frozen non-zero offset, which would leave
    // the whole strip permanently displaced from its committed geometry.
    m_animator->setEnabled(false);
    scroll(stripA(), fakeOutputA(), 600);
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 0.0);
    QVERIFY(!m_animator->isAnimatingOn(stripA()));

    // Disabling MID-FLIGHT must also land at zero rather than freeze.
    m_animator->setEnabled(true);
    scroll(stripA(), fakeOutputA(), 600);
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 600.0);
    m_animator->setEnabled(false);
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 0.0);
}

void TestStripViewAnimator::missingClockLeavesViewAtRest()
{
    // No clock means nothing can ever advance the leg, so starting one would
    // strand the strip at a permanent offset. Resting on the committed
    // geometry is the only safe answer.
    m_animator->setOutputClockResolver([](PhosphorCompositor::OutputId) -> PhosphorAnimation::IMotionClock* {
        return nullptr;
    });
    scroll(stripA(), fakeOutputA(), 600);
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 0.0);
    QVERIFY(!m_animator->isAnimatingOn(stripA()));

    // The clock can also go away UNDER a live leg (hotplug race): the
    // no-clock arm damages the output before canceling, because the leg's
    // dying offset would otherwise stay on the last presented frame with
    // nothing scheduled to repaint it. Pinned by the repaint count, like the
    // axis flip's twin arm.
    m_animator->setOutputClockResolver([this](PhosphorCompositor::OutputId) {
        return m_clock.get();
    });
    scroll(stripA(), fakeOutputA(), 600);
    latch();
    tick(50);
    QVERIFY2(m_animator->isAnimatingOn(stripA()), "precondition: a leg is mid-flight");
    m_animator->setOutputClockResolver([](PhosphorCompositor::OutputId) -> PhosphorAnimation::IMotionClock* {
        return nullptr;
    });
    const int repaintsBefore = m_repaints;
    scroll(stripA(), fakeOutputA(), 100);
    QVERIFY2(m_repaints > repaintsBefore, "losing the clock under a live leg must damage the output it cancels");
    QVERIFY(!m_animator->isAnimatingOn(stripA()));
}

void TestStripViewAnimator::absurdDeltaIsClamped()
{
    // The wire deliberately does not validate viewDelta — it is a motion
    // hint, and rejecting a tile request over it would drop a valid placement
    // — so this is the only thing standing between a garbled value and a
    // strip flung somewhere it takes seconds to spring back from.
    scroll(stripA(), fakeOutputA(), std::numeric_limits<int>::max());
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), static_cast<qreal>(StripViewAnimator::kMaxViewDeltaPx));

    // The rail is symmetric, and a scroll the other way is not an exotic
    // input — it is half of ordinary use. Run this half VERTICALLY and read
    // it back through offsetFor: that is what the paint path calls, and it
    // does its own axis lookup, so a clamp applied on the scalar path alone
    // would leave the point path flinging the strip off the bottom of the
    // screen while the assertion above still passed.
    scroll(stripB(), fakeOutputB(), std::numeric_limits<int>::min(), PhosphorProtocol::ScrollAxis::Vertical);
    QCOMPARE(m_animator->offsetAlongAxis(stripB()), -static_cast<qreal>(StripViewAnimator::kMaxViewDeltaPx));
    QCOMPARE(m_animator->offsetFor(stripB()), QPointF(0.0, -static_cast<qreal>(StripViewAnimator::kMaxViewDeltaPx)));
}

void TestStripViewAnimator::repaintsAreRequestedWhileInFlight()
{
    // Nothing else damages the strip: the windows' committed geometry is
    // already final, so KWin sees no reason to repaint them while only a paint
    // offset changes.
    scroll(stripA(), fakeOutputA(), 600);
    QVERIFY2(m_repaints > 0, "starting a leg must damage its output");

    latch();
    const int afterStart = m_repaints;
    tick(200);
    QVERIFY2(!m_animator->isAnimatingOn(stripA()), "the leg should have settled by now");
    QVERIFY2(m_repaints > afterStart, "the settling frame must damage its output too");
}

void TestStripViewAnimator::reapingAClockDropsOnlyItsOwnOutput()
{
    // The monitor-unplug path. The effect extracts the dying output's clock,
    // erases the map entry and reaps against the raw pointer before the
    // unique_ptr goes out of scope — an in-flight leg that kept the pointer
    // would dereference freed memory on the next prePaintScreen. A leg on a
    // surviving output must be untouched.
    auto other = std::make_unique<FakeClock>();
    m_animator->setOutputClockResolver([this, otherPtr = other.get()](PhosphorCompositor::OutputId output) {
        return output == fakeOutputB() ? otherPtr : static_cast<PhosphorAnimation::IMotionClock*>(m_clock.get());
    });

    scroll(stripA(), fakeOutputA(), 400);
    scroll(stripB(), fakeOutputB(), 400);
    latch();
    QVERIFY(m_animator->isAnimatingOn(stripA()));
    QVERIFY(m_animator->isAnimatingOn(stripB()));

    m_repaints = 0;
    const int reaped = m_animator->reapAnimationsForClock(m_clock.get());

    QCOMPARE(reaped, 1);
    QVERIFY2(!m_animator->isAnimatingOn(stripA()), "the reaped output's leg must be gone");
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 0.0);
    QVERIFY2(m_repaints > 0, "reaping must damage the output whose offset it just dropped");
    QVERIFY2(m_animator->isAnimatingOn(stripB()), "another clock's leg must keep ticking");
}

void TestStripViewAnimator::forgettingAnOutputDropsItsAccumulator()
{
    // Each strip records its OutputId. A disconnected output must not leave an
    // entry behind because the effect forgets the output on removal.
    //
    // Asserted against an IN-FLIGHT leg on purpose. Comparing offsets after a
    // settled one proves nothing — offsetFor reads committed minus animated,
    // and those are equal at rest whether or not the entry survived, so a
    // no-op forgetOutput would pass. A live leg is the state that differs.
    scroll(stripA(), fakeOutputA(), 500);
    scroll(stripB(), fakeOutputB(), 500);
    latch();
    tick(50);
    QVERIFY2(m_animator->isAnimatingOn(stripA()), "precondition: A's leg is mid-flight");
    QVERIFY(m_animator->offsetAlongAxis(stripA()) != 0.0);

    m_animator->forgetOutput(fakeOutputA());

    QVERIFY2(!m_animator->isAnimatingOn(stripA()), "the forgotten output must hold no leg");
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 0.0);
    QVERIFY2(m_animator->isAnimatingOn(stripB()), "forgetting one output must not touch another");
}

void TestStripViewAnimator::batchDeltaReportsWhetherALegStarted()
{
    // The verdict is load-bearing at the caller: tiling.cpp inserts a screen
    // into startedViewScreens only when this answers true, and that set is
    // the sole gate on the residual-origin viewDelta branch — a "true" for a
    // declined leg re-origins windows against a spring that never runs, and
    // a "false" for a live one drops the residual and the strip double-moves.
    // Pin every arm.
    QVERIFY2(!scroll(stripA(), fakeOutputA(), 0), "a zero delta moves nothing and starts nothing");
    QVERIFY2(!scroll(stripA(), PhosphorCompositor::OutputId{}, 100), "an invalid output cannot host a leg");
    QVERIFY2(!scroll(QString(), fakeOutputA(), 100), "an empty strip key cannot host a leg");
    QVERIFY2(scroll(stripA(), fakeOutputA(), 100), "a real delta with a clock starts a leg");
    QVERIFY2(scroll(stripA(), fakeOutputA(), 100), "a retarget of a live leg is still a running leg");

    // Animations off: committed placement is outright, no leg to report.
    m_animator->setEnabled(false);
    QVERIFY2(!scroll(stripA(), fakeOutputA(), 100), "disabled must decline — the apply path already placed outright");
    m_animator->setEnabled(true);

    // No clock for the output (hotplug race, headless harness): nothing can
    // drive the leg, so it must be declined rather than started frozen.
    m_animator->setOutputClockResolver([](PhosphorCompositor::OutputId) -> PhosphorAnimation::IMotionClock* {
        return nullptr;
    });
    QVERIFY2(!scroll(stripA(), fakeOutputA(), 100), "a clockless output cannot start a leg");
}

void TestStripViewAnimator::midLegClockSwapRebindsWithoutRestarting()
{
    // The per-tick clock re-resolution in advanceAnimations: an output whose
    // clock was rebuilt mid-leg (mode change, hotplug) must continue on the
    // NEW clock rather than keep stepping the dead one — deleting the rebind
    // kept the suite green before this.
    scroll(stripA(), fakeOutputA(), 600);
    latch();
    tick(50);
    QVERIFY2(m_animator->isAnimatingOn(stripA()), "precondition: a leg is mid-flight");
    const qreal midOffset = m_animator->offsetAlongAxis(stripA());
    QVERIFY(midOffset > 0.0);

    // A fresh clock takes over, aligned to the old one's timeline (the
    // shared steady epoch is what the rebind's compatibility gate reads).
    FakeClock replacement;
    replacement.advanceMs(50);
    m_animator->setOutputClockResolver([&replacement](PhosphorCompositor::OutputId) {
        return &replacement;
    });
    // One tick performs the rebind (the rebase absorbs any skew between the
    // clocks, so the offset must not jump on it)…
    m_animator->advanceAnimations();
    // …then advance ONLY the new clock: progress afterwards proves the leg
    // rebound to it rather than kept reading the old one.
    replacement.advanceMs(30);
    m_animator->advanceAnimations();
    const qreal afterSwap = m_animator->offsetAlongAxis(stripA());
    QVERIFY2(afterSwap < midOffset, "the leg must keep ringing down on the NEW clock's time");
    QVERIFY(m_animator->isAnimatingOn(stripA()));

    // And it settles on the new clock alone.
    replacement.advanceMs(1000);
    m_animator->advanceAnimations();
    QCOMPARE(m_animator->offsetFor(stripA()), QPointF());

    // Hand the resolver back to the fixture clock so the animator member
    // never holds a pointer into this frame after the slot returns.
    m_animator->setOutputClockResolver([this](PhosphorCompositor::OutputId) {
        return m_clock.get();
    });
}

/// Two virtual screens on one monitor are two strips: a scroll on one must not
/// slide the other's columns, which is what keying the spring by output did.
void TestStripViewAnimator::twoStripsOnOneOutputSpringIndependently()
{
    scroll(leftOfA(), fakeOutputA(), 600);
    scroll(rightOfA(), fakeOutputA(), -300);
    latch();
    tick(50);
    QCOMPARE(m_animator->offsetAlongAxis(leftOfA()), 300.0);
    QCOMPARE(m_animator->offsetAlongAxis(rightOfA()), -150.0);
    tick(1000);
    QCOMPARE(m_animator->offsetAlongAxis(leftOfA()), 0.0);
    QCOMPARE(m_animator->offsetAlongAxis(rightOfA()), 0.0);
}

/// The paint pass asks per output: any strip on it with a live leg keeps the
/// output repainting, and a strip at rest beside it says nothing.
void TestStripViewAnimator::anyStripAnimatingAnswersForTheOutput()
{
    scroll(rightOfA(), fakeOutputA(), 400);
    QVERIFY(m_animator->isAnimatingOnOutput(fakeOutputA()));
    QVERIFY(m_animator->isAnimatingOn(rightOfA()));
    QVERIFY(!m_animator->isAnimatingOn(leftOfA()));
    QVERIFY(!m_animator->isAnimatingOnOutput(fakeOutputB()));
    QVERIFY(!m_animator->isAnimatingOnOutput(PhosphorCompositor::OutputId{}));
}

/// A strip-context change on one virtual screen retires that strip's spring and
/// leaves the sibling's leg running.
void TestStripViewAnimator::forgettingAStripLeavesItsSibling()
{
    scroll(leftOfA(), fakeOutputA(), 500);
    scroll(rightOfA(), fakeOutputA(), 500);
    latch();
    tick(50);
    m_animator->forgetStrip(leftOfA());
    QVERIFY(m_animator->offsetFor(leftOfA()).isNull());
    QVERIFY(!m_animator->isAnimatingOn(leftOfA()));
    QVERIFY(!m_animator->offsetFor(rightOfA()).isNull());
    QVERIFY(m_animator->isAnimatingOn(rightOfA()));
}

/// A disconnect or a desktop switch drops every strip on the output, and only
/// those.
void TestStripViewAnimator::forgettingAnOutputDropsEveryStripOnIt()
{
    scroll(leftOfA(), fakeOutputA(), 500);
    scroll(rightOfA(), fakeOutputA(), 500);
    scroll(stripB(), fakeOutputB(), 500);
    latch();
    tick(50);
    m_animator->forgetOutput(fakeOutputA());
    QVERIFY(!m_animator->isAnimatingOn(leftOfA()));
    QVERIFY(!m_animator->isAnimatingOn(rightOfA()));
    QVERIFY(!m_animator->isAnimatingOnOutput(fakeOutputA()));
    QVERIFY(m_animator->isAnimatingOn(stripB()));
}

/// The repaint goes to the output the strip is drawn on, not to anything named
/// by the key.
void TestStripViewAnimator::repaintFollowsTheStripsOutput()
{
    scroll(rightOfA(), fakeOutputA(), 400);
    QVERIFY(!m_repaintedOutputs.isEmpty());
    for (PhosphorCompositor::OutputId output : std::as_const(m_repaintedOutputs)) {
        QCOMPARE(output, fakeOutputA());
    }
    m_repaintedOutputs.clear();
    latch();
    tick(1000);
    QVERIFY2(!m_repaintedOutputs.isEmpty(), "the settling frame damages the strip's output");
    for (PhosphorCompositor::OutputId output : std::as_const(m_repaintedOutputs)) {
        QCOMPARE(output, fakeOutputA());
    }
}

/// The axis stamp is per strip: two virtual screens on one monitor can run
/// different axes.
void TestStripViewAnimator::axisIsPerStrip()
{
    scroll(leftOfA(), fakeOutputA(), 300, PhosphorProtocol::ScrollAxis::Horizontal);
    scroll(rightOfA(), fakeOutputA(), 300, PhosphorProtocol::ScrollAxis::Vertical);
    latch();
    QCOMPARE(m_animator->axisFor(leftOfA()), PhosphorProtocol::ScrollAxis::Horizontal);
    QCOMPARE(m_animator->axisFor(rightOfA()), PhosphorProtocol::ScrollAxis::Vertical);
    QCOMPARE(m_animator->offsetFor(leftOfA()), QPointF(300.0, 0.0));
    QCOMPARE(m_animator->offsetFor(rightOfA()), QPointF(0.0, 300.0));
}

void TestStripViewAnimator::interactivePanTracksOffsetAndSpringsBackOnCancel()
{
    m_animator->beginInteractivePan(stripA(), fakeOutputA(), PhosphorProtocol::ScrollAxis::Horizontal);
    QVERIFY(m_animator->isInteractivePanning(stripA()));
    QVERIFY(m_animator->hasActiveAnimations());
    QVERIFY(m_animator->isAnimatingOn(stripA()));
    QVERIFY(m_animator->isAnimatingOnOutput(fakeOutputA()));
    QCOMPARE(m_animator->offsetFor(stripA()), QPointF(0.0, 0.0));

    const quint64 genBefore = m_animator->viewMotionGeneration();
    m_animator->updateInteractivePan(stripA(), 120.0);
    QCOMPARE(m_animator->viewMotionGeneration(), genBefore + 1);
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), -120.0);
    QCOMPARE(m_animator->offsetFor(stripA()), QPointF(-120.0, 0.0));
    QVERIFY(!m_repaintedOutputs.isEmpty());

    // Cancel springs smoothly back from -120 toward 0.
    m_animator->cancelInteractivePan(stripA(), m_profile);
    QVERIFY(!m_animator->isInteractivePanning(stripA()));
    QVERIFY(m_animator->isAnimatingOn(stripA()));
    latch();
    QVERIFY(qAbs(m_animator->offsetAlongAxis(stripA()) - (-120.0)) < 1.0);
    tick(1000);
    QVERIFY(!m_animator->isAnimatingOn(stripA()));
    QCOMPARE(m_animator->offsetFor(stripA()), QPointF(0.0, 0.0));
}

void TestStripViewAnimator::interactivePanHandsOffToBatchDeltaWithZeroJump()
{
    m_animator->beginInteractivePan(stripA(), fakeOutputA(), PhosphorProtocol::ScrollAxis::Horizontal);
    m_animator->updateInteractivePan(stripA(), 150.0);
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), -150.0);

    // Finger lifts: endInteractivePan seeds a live leg from rendered view (+150).
    m_animator->endInteractivePan(stripA(), m_profile);
    latch();
    QVERIFY(qAbs(m_animator->offsetAlongAxis(stripA()) - (-150.0)) < 1.0);

    // Daemon commits a +600px column advance: viewDelta=+600 puts windows back
    // where they were before the pan, minus the 150px already panned = +450px!
    QVERIFY(
        m_animator->applyBatchDelta(stripA(), fakeOutputA(), 600, PhosphorProtocol::ScrollAxis::Horizontal, m_profile));
    const qreal offsetRightAfterCommit = m_animator->offsetAlongAxis(stripA());
    QVERIFY2(qAbs(offsetRightAfterCommit - 450.0) < 2.0,
             qPrintable(QStringLiteral("Expected ~450px continuous handoff, got %1").arg(offsetRightAfterCommit)));
    tick(1000);
    QVERIFY(!m_animator->isAnimatingOn(stripA()));
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 0.0);
}

void TestStripViewAnimator::interactivePanCapturesInFlightSpringOffset()
{
    scroll(stripA(), fakeOutputA(), 400);
    latch();
    tick(50);
    const qreal midFlight = m_animator->offsetAlongAxis(stripA());
    QVERIFY(midFlight > 10.0 && midFlight < 400.0);

    // Grabbing mid-flight cancels the prior spring and preserves exact visual offset.
    m_animator->beginInteractivePan(stripA(), fakeOutputA(), PhosphorProtocol::ScrollAxis::Horizontal);
    QVERIFY(m_animator->isInteractivePanning(stripA()));
    QVERIFY(qAbs(m_animator->offsetAlongAxis(stripA()) - midFlight) < 0.01);

    // Advancing the clock while grabbed must NOT drift (proves prior spring was cancelled).
    tick(50);
    QVERIFY(qAbs(m_animator->offsetAlongAxis(stripA()) - midFlight) < 0.01);

    // Incremental pan accumulates cleanly on top of the captured offset.
    m_animator->updateInteractivePan(stripA(), 40.0);
    const qreal afterPan = m_animator->offsetAlongAxis(stripA());
    QVERIFY(qAbs(afterPan - (midFlight - 40.0)) < 0.01);

    // End + batch handoff transitions smoothly without any jump from the old spring.
    m_animator->endInteractivePan(stripA(), m_profile);
    latch();
    QVERIFY(qAbs(m_animator->offsetAlongAxis(stripA()) - afterPan) < 1.0);
    QVERIFY(
        m_animator->applyBatchDelta(stripA(), fakeOutputA(), 200, PhosphorProtocol::ScrollAxis::Horizontal, m_profile));
    QVERIFY(qAbs(m_animator->offsetAlongAxis(stripA()) - (afterPan + 200.0)) < 2.0);
    tick(1000);
    QVERIFY(!m_animator->isAnimatingOn(stripA()));
}

void TestStripViewAnimator::interactivePanWorksOnVerticalStrip()
{
    m_animator->beginInteractivePan(stripA(), fakeOutputA(), PhosphorProtocol::ScrollAxis::Vertical);
    m_animator->updateInteractivePan(stripA(), 80.0);
    QCOMPARE(m_animator->axisFor(stripA()), PhosphorProtocol::ScrollAxis::Vertical);
    QCOMPARE(m_animator->offsetFor(stripA()), QPointF(0.0, -80.0));
}

void TestStripViewAnimator::interactivePanHandlesMidPanBatchImmediateAndAxisFlip()
{
    // 1. Direct applyBatchDelta while interactivePan is still active folds residual offset cleanly.
    m_animator->beginInteractivePan(stripA(), fakeOutputA(), PhosphorProtocol::ScrollAxis::Horizontal);
    m_animator->updateInteractivePan(stripA(), 100.0);
    QVERIFY(
        m_animator->applyBatchDelta(stripA(), fakeOutputA(), 300, PhosphorProtocol::ScrollAxis::Horizontal, m_profile));
    QVERIFY(!m_animator->isInteractivePanning(stripA()));
    latch();
    QVERIFY(qAbs(m_animator->offsetAlongAxis(stripA()) - 200.0) < 2.0);
    tick(1000);

    // 2. applyImmediateDelta cancels active interactive pan and snaps offset to 0.
    m_animator->beginInteractivePan(stripA(), fakeOutputA(), PhosphorProtocol::ScrollAxis::Horizontal);
    m_animator->updateInteractivePan(stripA(), 75.0);
    m_animator->applyImmediateDelta(stripA(), fakeOutputA(), 120, PhosphorProtocol::ScrollAxis::Horizontal);
    QVERIFY(!m_animator->isInteractivePanning(stripA()));
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 0.0);

    // 3. Axis flip during interactive pan resets offset and switches axis.
    m_animator->beginInteractivePan(stripA(), fakeOutputA(), PhosphorProtocol::ScrollAxis::Horizontal);
    m_animator->updateInteractivePan(stripA(), 90.0);
    m_repaintedOutputs.clear();
    m_animator->beginInteractivePan(stripA(), fakeOutputA(), PhosphorProtocol::ScrollAxis::Vertical);
    QCOMPARE(m_animator->axisFor(stripA()), PhosphorProtocol::ScrollAxis::Vertical);
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 0.0);
    QVERIFY(!m_repaintedOutputs.isEmpty());
}

void TestStripViewAnimator::interactivePanEdgeGuardsAndDisabledClocklessRepaint()
{
    // Inactive strip / zero / non-finite deltas are no-ops.
    m_animator->updateInteractivePan(stripA(), 50.0);
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 0.0);

    m_animator->beginInteractivePan(stripA(), fakeOutputA(), PhosphorProtocol::ScrollAxis::Horizontal);
    const quint64 gen0 = m_animator->viewMotionGeneration();
    m_animator->updateInteractivePan(stripA(), 0.0);
    m_animator->updateInteractivePan(stripA(), std::numeric_limits<qreal>::quiet_NaN());
    m_animator->updateInteractivePan(stripA(), std::numeric_limits<qreal>::infinity());
    QCOMPARE(m_animator->viewMotionGeneration(), gen0);
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 0.0);

    // Clamps to ±kMaxViewDeltaPx.
    m_animator->updateInteractivePan(stripA(), 1e9);
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), -static_cast<qreal>(StripViewAnimator::kMaxViewDeltaPx));

    // setEnabled(false) while panning schedules a repaint and clears active pan.
    m_repaintedOutputs.clear();
    m_animator->setEnabled(false);
    QVERIFY(!m_animator->isInteractivePanning(stripA()));
    QVERIFY(!m_repaintedOutputs.isEmpty());

    // endInteractivePan while disabled still clears interactivePan and repaints.
    m_animator->beginInteractivePan(stripA(), fakeOutputA(), PhosphorProtocol::ScrollAxis::Horizontal);
    m_animator->updateInteractivePan(stripA(), 60.0);
    m_repaintedOutputs.clear();
    m_animator->endInteractivePan(stripA(), m_profile);
    QVERIFY(!m_animator->isInteractivePanning(stripA()));
    QCOMPARE(m_animator->offsetAlongAxis(stripA()), 0.0);
    QVERIFY(!m_repaintedOutputs.isEmpty());

    // Re-enable and verify endInteractivePan on an output without a clock clears pan and repaints.
    m_animator->setEnabled(true);
    const PhosphorCompositor::OutputId clocklessOut{999};
    m_animator->setOutputClockResolver([](PhosphorCompositor::OutputId) -> PhosphorAnimation::IMotionClock* {
        return nullptr;
    });
    m_animator->beginInteractivePan(stripB(), clocklessOut, PhosphorProtocol::ScrollAxis::Horizontal);
    m_animator->updateInteractivePan(stripB(), 40.0);
    m_repaintedOutputs.clear();
    m_animator->endInteractivePan(stripB(), m_profile);
    QVERIFY(!m_animator->isInteractivePanning(stripB()));
    QCOMPARE(m_animator->offsetAlongAxis(stripB()), 0.0);
    QVERIFY(m_repaintedOutputs.contains(clocklessOut));

    // reset() while panning schedules a repaint and clears pan.
    m_animator->beginInteractivePan(stripA(), fakeOutputA(), PhosphorProtocol::ScrollAxis::Horizontal);
    m_animator->updateInteractivePan(stripA(), 40.0);
    m_repaintedOutputs.clear();
    m_animator->reset();
    QVERIFY(!m_animator->isInteractivePanning(stripA()));
    QVERIFY(!m_repaintedOutputs.isEmpty());
}

QTEST_MAIN(TestStripViewAnimator)
#include "test_strip_view_animator.moc"
