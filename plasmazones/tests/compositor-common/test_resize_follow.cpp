// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// ResizeFollow: the paint offsets that move the other columns of a scrolling
// strip with an interactive resize of one column, and the rules that compute
// them (compositor/resizefollowdecisions.h).
//
// The class never dereferences a KWin::EffectWindow* or a
// KWin::LogicalOutput*. It only compares them and hands the output to the
// clock and repaint callbacks, so this suite drives it with fake handles and a
// hand-driven clock, and compiles the implementation straight in.

#include "compositor/resizefollow.h"
#include "compositor/resizefollowdecisions.h"

#include <PhosphorAnimation/Easing.h>
#include <PhosphorAnimation/IMotionClock.h>

#include <QtTest>

#include <memory>

using namespace PlasmaZones;
using namespace PlasmaZones::ResizeFollowDecisions;

/// Hand-driven clock, as in test_strip_view_animator. It is not in an
/// anonymous namespace, because a member of the test class below has this type.
class FollowClock final : public PhosphorAnimation::IMotionClock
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
    }
    const void* epochIdentity() const override
    {
        return IMotionClock::steadyClockEpoch();
    }
    void advanceMs(int ms)
    {
        m_now += std::chrono::milliseconds(ms);
    }

private:
    std::chrono::nanoseconds m_now{0};
};

namespace {

KWin::LogicalOutput* outputA()
{
    return reinterpret_cast<KWin::LogicalOutput*>(0x1000);
}
KWin::LogicalOutput* outputB()
{
    return reinterpret_cast<KWin::LogicalOutput*>(0x2000);
}
KWin::EffectWindow* window(int n)
{
    return reinterpret_cast<KWin::EffectWindow*>(quintptr(0x10000 + n * 0x100));
}

} // namespace

class TestResizeFollow : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init();

    // The rules.
    void extentIsTheStripAxis();
    void sideIsReadFromTheStartFrame();
    void sideToleratesAPixelOfRounding();
    void aTileOfTheSameColumnHasNoSide();
    void oneEdgeDragMovesOnlyTheDraggedSide();
    void symmetricDragMovesBothSidesApart();
    void shrinkPullsTheColumnsIn();
    void endsWhereItBeganWithinAPixel();
    void relayoutViewTravelIsWhatTheDragDidNotShow();

    // The class.
    void trackedOffsetsFollowTheCommittedFrame();
    void verticalStripOffsetsRunDown();
    void freezeHoldsTheOffsetsAndStopsTracking();
    void freezeDropsZeroOffsets();
    void releaseDecaysToZeroOnTheProfile();
    void decayAddedToALegFromTheFrameIsTheLegFromThePaintedRect();
    void releaseOfATrackingEntryDoesNothing();
    void releaseTakesWhatTheBatchMovedOffTheDecay();
    void releaseOfAPlacementThatMovedItAllDropsTheOffset();
    void releaseWhenDisabledDropsAtOnce();
    void releaseWithNoClockDropsAtOnce();
    void disablingCancelsARunningDecay();
    void beginHandsOverTheFollowBeforeIt();
    void beginHandsOverAFollowThatStillTracks();
    void aFollowOnAnotherOutputCancelsTheDecay();
    void aNewFollowOfADecayingWindowKeepsItsDecay();
    void offsetByWindowIdAnswersForTabIndicators();
    void outputsAreIndependent();
    void forgettingAWindowDropsIt();
    void forgettingAnOutputDropsItsEntries();
    void reapingAClockDropsItsDecays();
    void repaintsFollowEveryChange();
    void droppingEntriesRepaintsTheirOutputs();

private:
    void latch()
    {
        m_follow->advanceAnimations();
    }
    void tick(int ms)
    {
        m_clock->advanceMs(ms);
        m_follow->advanceAnimations();
    }
    void useLinearProfile(int durationMs)
    {
        auto linear = std::make_shared<PhosphorAnimation::Easing>();
        linear->x1 = 0.0;
        linear->y1 = 0.0;
        linear->x2 = 1.0;
        linear->y2 = 1.0;
        m_profile.curve = std::move(linear);
        m_profile.duration = durationMs;
    }
    /// A strip of three columns 400 px wide with a 10 px gap on output A:
    /// window 1 at 0, the resized window at 410, window 3 at 820.
    void beginThreeColumns(bool vertical = false)
    {
        const QRectF start = vertical ? QRectF(0, 410, 800, 400) : QRectF(410, 0, 400, 800);
        m_follow->begin(outputA(), vertical, start,
                        {{window(1), QStringLiteral("w1"), Side::Low}, {window(3), QStringLiteral("w3"), Side::High}},
                        m_profile);
    }

    std::unique_ptr<FollowClock> m_clock;
    std::unique_ptr<ResizeFollow> m_follow;
    PhosphorAnimation::Profile m_profile;
    QList<KWin::LogicalOutput*> m_repaints;
    bool m_clockAvailable = true;
};

void TestResizeFollow::init()
{
    m_clock = std::make_unique<FollowClock>();
    m_follow = std::make_unique<ResizeFollow>();
    m_clockAvailable = true;
    m_follow->setOutputClockResolver([this](KWin::LogicalOutput*) -> PhosphorAnimation::IMotionClock* {
        return m_clockAvailable ? m_clock.get() : nullptr;
    });
    m_repaints.clear();
    m_follow->setRepaintRequest([this](KWin::LogicalOutput* output) {
        m_repaints.append(output);
    });
    useLinearProfile(100);
}

void TestResizeFollow::extentIsTheStripAxis()
{
    const QRectF rect(10, 20, 300, 400);
    QCOMPARE(extentAlong(rect, false).low, 10.0);
    QCOMPARE(extentAlong(rect, false).high, 310.0);
    QCOMPARE(extentAlong(rect, true).low, 20.0);
    QCOMPARE(extentAlong(rect, true).high, 420.0);
    QCOMPARE(pointAlong(5.0, false), QPointF(5, 0));
    QCOMPARE(pointAlong(5.0, true), QPointF(0, 5));
}

// A column wholly before the resized window's start extent is on the low side,
// one wholly after it on the high side, with the gap between them.
void TestResizeFollow::sideIsReadFromTheStartFrame()
{
    const Extent resized{410, 810};
    QCOMPARE(sideOf(Extent{0, 400}, resized), Side::Low);
    QCOMPARE(sideOf(Extent{820, 1220}, resized), Side::High);
    // A parked column far down the strip is still on its side.
    QCOMPARE(sideOf(Extent{-4000, -3600}, resized), Side::Low);
    QCOMPARE(sideOf(Extent{5000, 5400}, resized), Side::High);
}

// On a fractional scale the frames are rounded edge by edge, so a column with
// no gap can overlap the resized window by a pixel and still be beside it.
void TestResizeFollow::sideToleratesAPixelOfRounding()
{
    const Extent resized{410, 810};
    QCOMPARE(sideOf(Extent{0, 411}, resized), Side::Low);
    QCOMPARE(sideOf(Extent{809, 1200}, resized), Side::High);
    QCOMPARE(sideOf(Extent{0, 413}, resized), Side::None);
    QCOMPARE(sideOf(Extent{807, 1200}, resized), Side::None);
}

// A tile stacked in the resized window's own column shares its extent along
// the strip. Its size changes at the release, which an offset cannot show, so
// it is not moved.
void TestResizeFollow::aTileOfTheSameColumnHasNoSide()
{
    QCOMPARE(sideOf(Extent{410, 810}, Extent{410, 810}), Side::None);
    QCOMPARE(sideOf(Extent{500, 700}, Extent{410, 810}), Side::None);
}

void TestResizeFollow::oneEdgeDragMovesOnlyTheDraggedSide()
{
    const Extent start{410, 810};
    // The high edge dragged 120 px out.
    QCOMPARE(offsetAlong(Side::High, start, Extent{410, 930}), 120.0);
    QCOMPARE(offsetAlong(Side::Low, start, Extent{410, 930}), 0.0);
    // The low edge dragged 50 px out.
    QCOMPARE(offsetAlong(Side::Low, start, Extent{360, 810}), -50.0);
    QCOMPARE(offsetAlong(Side::High, start, Extent{360, 810}), 0.0);
    QCOMPARE(offsetAlong(Side::None, start, Extent{360, 930}), 0.0);
}

// The symmetric resize of a column that the strip centers moves both edges,
// so the columns on each side move apart by half the growth each.
void TestResizeFollow::symmetricDragMovesBothSidesApart()
{
    const Extent start{410, 810};
    const Extent now{360, 860};
    QCOMPARE(offsetAlong(Side::Low, start, now), -50.0);
    QCOMPARE(offsetAlong(Side::High, start, now), 50.0);
}

void TestResizeFollow::shrinkPullsTheColumnsIn()
{
    const Extent start{410, 810};
    const Extent now{460, 760};
    QCOMPARE(offsetAlong(Side::Low, start, now), 50.0);
    QCOMPARE(offsetAlong(Side::High, start, now), -50.0);
}

// Escape restores the start frame. KWin's request at the finish is then the
// start frame, give or take the rounding of a fractional scale.
void TestResizeFollow::endsWhereItBeganWithinAPixel()
{
    const QRectF start(410, 0, 400, 800);
    QVERIFY(endsWhereItBegan(start, start));
    QVERIFY(endsWhereItBegan(QRectF(410.4, 0, 399.6, 800), start));
    QVERIFY(!endsWhereItBegan(QRectF(410, 0, 420, 800), start));
    QVERIFY(!endsWhereItBegan(QRectF(), start));
}

// The relayout after a resize moves the view only as far as the resized
// window still has to go. The symmetric resize left the window at its
// centered place, so a centering of 150 px is already shown. A one-edge
// resize that the strip centers after the release keeps its whole travel.
void TestResizeFollow::relayoutViewTravelIsWhatTheDragDidNotShow()
{
    // Symmetric: the drag left the window at 400+800, where the batch puts it.
    QCOMPARE(unshownViewTravel(150, QRectF(400, 8, 800, 884), QRect(400, 8, 800, 884), false), 0);
    // Rounding of a fractional scale is no travel.
    QCOMPARE(unshownViewTravel(150, QRectF(400.4, 8, 799.6, 884), QRect(400, 8, 800, 884), false), 0);
    // A pixel between the frame of the drag and the target is no travel either.
    QCOMPARE(unshownViewTravel(150, QRectF(401, 8, 799, 884), QRect(400, 8, 800, 884), false), 0);
    QCOMPARE(unshownViewTravel(150, QRectF(399, 8, 801, 884), QRect(400, 8, 800, 884), false), 0);
    QCOMPARE(unshownViewTravel(150, QRectF(402, 8, 798, 884), QRect(400, 8, 800, 884), false), 2);
    // One edge: the window is at 550+650, and centering puts it at 475.
    QCOMPARE(unshownViewTravel(75, QRectF(550, 8, 650, 884), QRect(475, 8, 650, 884), false), 75);
    // Part shown: the client kept 20 px less than the symmetric size.
    QCOMPARE(unshownViewTravel(150, QRectF(400, 8, 780, 884), QRect(410, 8, 780, 884), false), -10);
    // A vertical strip reads the y axis.
    QCOMPARE(unshownViewTravel(60, QRectF(8, 300, 800, 400), QRect(8, 240, 800, 400), true), 60);
    QCOMPARE(unshownViewTravel(60, QRectF(8, 240, 800, 400), QRect(8, 240, 800, 400), true), 0);
    // No view travel stays none, whatever the window does.
    QCOMPARE(unshownViewTravel(0, QRectF(550, 8, 650, 884), QRect(475, 8, 650, 884), false), 0);
}

void TestResizeFollow::trackedOffsetsFollowTheCommittedFrame()
{
    beginThreeColumns();
    QVERIFY(m_follow->isTracking());
    QCOMPARE(m_follow->offsetFor(window(1)), QPointF());
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF());
    // The client commits a frame 100 px wider on each side.
    m_follow->track(QRectF(310, 0, 600, 800));
    QCOMPARE(m_follow->offsetFor(window(1)), QPointF(-100, 0));
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF(100, 0));
    // A client that keeps a smaller size than it was asked for commits that
    // size, and the columns follow what it committed.
    m_follow->track(QRectF(340, 0, 540, 800));
    QCOMPARE(m_follow->offsetFor(window(1)), QPointF(-70, 0));
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF(70, 0));
    QCOMPARE(m_follow->offsetFor(window(2)), QPointF());
    QVERIFY(m_follow->isActive());
    QVERIFY(m_follow->isActiveOnOutput(outputA()));
    QVERIFY(!m_follow->isActiveOnOutput(outputB()));
}

void TestResizeFollow::verticalStripOffsetsRunDown()
{
    beginThreeColumns(/*vertical=*/true);
    m_follow->track(QRectF(0, 410, 800, 460));
    QCOMPARE(m_follow->offsetFor(window(1)), QPointF());
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF(0, 60));
}

void TestResizeFollow::freezeHoldsTheOffsetsAndStopsTracking()
{
    beginThreeColumns();
    m_follow->track(QRectF(410, 0, 520, 800));
    m_follow->freeze();
    QVERIFY(!m_follow->isTracking());
    QVERIFY(m_follow->holds(window(3)));
    // The batch moves the resized window. That is not the resize, and the
    // held offsets stay where the resize left them.
    m_follow->track(QRectF(0, 0, 520, 800));
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF(120, 0));
}

void TestResizeFollow::freezeDropsZeroOffsets()
{
    beginThreeColumns();
    m_follow->track(QRectF(410, 0, 520, 800));
    m_follow->freeze();
    // Window 1 is on the edge that did not move: nothing to hand over.
    QVERIFY(!m_follow->holds(window(1)));
    QVERIFY(m_follow->holds(window(3)));
}

void TestResizeFollow::releaseDecaysToZeroOnTheProfile()
{
    beginThreeColumns();
    m_follow->track(QRectF(410, 0, 520, 800));
    m_follow->freeze();
    m_follow->release(window(3), m_profile);
    QVERIFY(!m_follow->holds(window(3)));
    latch();
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF(120, 0));
    tick(50);
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF(60, 0));
    tick(50);
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF());
    QVERIFY(!m_follow->isActive());
}

// The hand-over: the batch's leg of a neighbor departs from its committed
// frame, and the paint adds the decaying offset. With the leg's own profile
// the sum is, at every frame, the leg from the painted rect to the target.
void TestResizeFollow::decayAddedToALegFromTheFrameIsTheLegFromThePaintedRect()
{
    // An ease-out curve, so that a decay on any other curve than the leg's
    // breaks the sum.
    auto easeOut = std::make_shared<PhosphorAnimation::Easing>();
    easeOut->x1 = 0.0;
    easeOut->y1 = 0.0;
    easeOut->x2 = 0.58;
    easeOut->y2 = 1.0;
    m_profile.curve = easeOut;
    beginThreeColumns();
    m_follow->track(QRectF(410, 0, 520, 800));
    m_follow->freeze();
    const qreal frameX = 820;
    const qreal targetX = 1000;
    const qreal paintedX = frameX + 120;
    m_follow->release(window(3), m_profile);
    latch();
    for (int t = 0; t <= 100; t += 10) {
        const qreal p = easeOut->evaluate(t / 100.0);
        const qreal legFromFrame = frameX + (targetX - frameX) * p;
        const qreal legFromPainted = paintedX + (targetX - paintedX) * p;
        const qreal painted = legFromFrame + m_follow->offsetFor(window(3)).x();
        QVERIFY2(qAbs(painted - legFromPainted) < 1e-6,
                 qPrintable(QStringLiteral("at %1 ms: %2, want %3").arg(t).arg(painted).arg(legFromPainted)));
        tick(10);
    }
}

void TestResizeFollow::releaseOfATrackingEntryDoesNothing()
{
    beginThreeColumns();
    m_follow->track(QRectF(410, 0, 520, 800));
    // A batch while the user still drags (a window opened, say) must not take
    // the offset: the drag is still going.
    m_follow->release(window(3), m_profile);
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF(120, 0));
    m_follow->track(QRectF(410, 0, 540, 800));
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF(140, 0));
}

// The batch placed the window so that its paint moved by itself (a park
// relocation, an arrival from an edge). The decay covers only the rest, so
// the window is painted where it was at the hand-over.
void TestResizeFollow::releaseTakesWhatTheBatchMovedOffTheDecay()
{
    beginThreeColumns(true);
    m_follow->track(QRectF(0, 410, 800, 520));
    m_follow->freeze();
    // A vertical strip reads the y of the move only.
    m_follow->release(window(3), m_profile, QPointF(500, 80));
    latch();
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF(0, 40));
    tick(50);
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF(0, 20));
}

void TestResizeFollow::releaseOfAPlacementThatMovedItAllDropsTheOffset()
{
    beginThreeColumns();
    m_follow->track(QRectF(410, 0, 520, 800));
    m_follow->freeze();
    m_repaints.clear();
    m_follow->release(window(3), m_profile, QPointF(120, 0));
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF());
    QVERIFY(!m_follow->isActive());
    QCOMPARE(m_repaints, QList<KWin::LogicalOutput*>{outputA()});
}

void TestResizeFollow::releaseWhenDisabledDropsAtOnce()
{
    beginThreeColumns();
    m_follow->track(QRectF(410, 0, 520, 800));
    m_follow->freeze();
    m_follow->setEnabled(false);
    m_repaints.clear();
    m_follow->release(window(3), m_profile);
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF());
    QVERIFY(!m_follow->isActive());
    QCOMPARE(m_repaints, QList<KWin::LogicalOutput*>{outputA()});
}

void TestResizeFollow::releaseWithNoClockDropsAtOnce()
{
    beginThreeColumns();
    m_follow->track(QRectF(410, 0, 520, 800));
    m_follow->freeze();
    m_clockAvailable = false;
    m_follow->release(window(3), m_profile);
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF());
    QVERIFY(!m_follow->isActive());
}

void TestResizeFollow::disablingCancelsARunningDecay()
{
    beginThreeColumns();
    m_follow->track(QRectF(410, 0, 520, 800));
    m_follow->freeze();
    m_follow->release(window(3), m_profile);
    latch();
    tick(50);
    m_repaints.clear();
    m_follow->setEnabled(false);
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF());
    QVERIFY(!m_follow->isActive());
    QCOMPARE(m_repaints, QList<KWin::LogicalOutput*>{outputA()});
}

// A new resize that starts before the batch of the last one arrived hands the
// old offsets over, so they decay instead of jumping.
void TestResizeFollow::beginHandsOverTheFollowBeforeIt()
{
    beginThreeColumns();
    m_follow->track(QRectF(410, 0, 520, 800));
    m_follow->freeze();
    m_follow->begin(outputB(), false, QRectF(0, 0, 400, 800), {{window(7), QStringLiteral("w7"), Side::High}},
                    m_profile);
    latch();
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF(120, 0));
    QVERIFY(!m_follow->holds(window(3)));
    tick(100);
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF());
    QVERIFY(m_follow->isTracking());
}

// A resize that starts while the last one still tracks (its finish never
// came) hands those offsets over too.
void TestResizeFollow::beginHandsOverAFollowThatStillTracks()
{
    beginThreeColumns();
    m_follow->track(QRectF(410, 0, 520, 800));
    m_follow->begin(outputB(), false, QRectF(0, 0, 400, 800), {{window(7), QStringLiteral("w7"), Side::High}},
                    m_profile);
    latch();
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF(120, 0));
    // The new follow tracks only its own members.
    m_follow->track(QRectF(0, 0, 450, 800));
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF(120, 0));
    QCOMPARE(m_follow->offsetFor(window(7)), QPointF(50, 0));
    tick(100);
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF());
}

// A decay belongs to one output and one axis. A window that follows a resize
// on another output starts from the new offset alone.
void TestResizeFollow::aFollowOnAnotherOutputCancelsTheDecay()
{
    beginThreeColumns();
    m_follow->track(QRectF(410, 0, 520, 800));
    m_follow->freeze();
    m_follow->release(window(3), m_profile);
    latch();
    tick(50);
    m_follow->begin(outputB(), false, QRectF(0, 0, 400, 800), {{window(3), QStringLiteral("w3"), Side::High}},
                    m_profile);
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF());
    m_follow->track(QRectF(0, 0, 430, 800));
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF(30, 0));
    QVERIFY(!m_follow->isActiveOnOutput(outputA()));
}

// A window still decaying from one resize that follows the next keeps its
// decay, and the new offset adds to it, so it does not jump.
void TestResizeFollow::aNewFollowOfADecayingWindowKeepsItsDecay()
{
    beginThreeColumns();
    m_follow->track(QRectF(410, 0, 520, 800));
    m_follow->freeze();
    m_follow->release(window(3), m_profile);
    latch();
    tick(50);
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF(60, 0));
    beginThreeColumns();
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF(60, 0));
    m_follow->track(QRectF(410, 0, 410, 800));
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF(70, 0));
    tick(50);
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF(10, 0));
}

void TestResizeFollow::offsetByWindowIdAnswersForTabIndicators()
{
    beginThreeColumns();
    m_follow->track(QRectF(410, 0, 520, 800));
    QCOMPARE(m_follow->offsetForWindowId(QStringLiteral("w3")), QPointF(120, 0));
    QCOMPARE(m_follow->offsetForWindowId(QStringLiteral("w1")), QPointF());
    QCOMPARE(m_follow->offsetForWindowId(QStringLiteral("nope")), QPointF());
}

void TestResizeFollow::outputsAreIndependent()
{
    beginThreeColumns();
    m_follow->track(QRectF(410, 0, 520, 800));
    m_follow->freeze();
    m_follow->begin(outputB(), false, QRectF(0, 0, 400, 800), {{window(7), QStringLiteral("w7"), Side::High}},
                    m_profile);
    m_follow->track(QRectF(0, 0, 450, 800));
    QCOMPARE(m_follow->offsetFor(window(7)), QPointF(50, 0));
    QVERIFY(m_follow->isActiveOnOutput(outputA()));
    QVERIFY(m_follow->isActiveOnOutput(outputB()));
}

void TestResizeFollow::forgettingAWindowDropsIt()
{
    beginThreeColumns();
    m_follow->track(QRectF(410, 0, 520, 800));
    m_follow->forget(window(3));
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF());
    // The tracking goes on for the others.
    m_follow->track(QRectF(400, 0, 530, 800));
    QCOMPARE(m_follow->offsetFor(window(1)), QPointF(-10, 0));
}

void TestResizeFollow::forgettingAnOutputDropsItsEntries()
{
    beginThreeColumns();
    m_follow->track(QRectF(400, 0, 530, 800));
    m_follow->forgetOutput(outputA());
    QVERIFY(!m_follow->isActive());
    QVERIFY(!m_follow->isTracking());
    QCOMPARE(m_follow->offsetFor(window(1)), QPointF());
}

void TestResizeFollow::reapingAClockDropsItsDecays()
{
    beginThreeColumns();
    m_follow->track(QRectF(410, 0, 520, 800));
    m_follow->freeze();
    m_follow->release(window(3), m_profile);
    latch();
    QCOMPARE(m_follow->reapAnimationsForClock(m_clock.get()), 1);
    QCOMPARE(m_follow->offsetFor(window(3)), QPointF());
    QVERIFY(!m_follow->isActive());
}

void TestResizeFollow::repaintsFollowEveryChange()
{
    beginThreeColumns();
    m_repaints.clear();
    m_follow->track(QRectF(410, 0, 520, 800));
    QCOMPARE(m_repaints.size(), 1);
    // The same frame again changes nothing.
    m_follow->track(QRectF(410, 0, 520, 800));
    QCOMPARE(m_repaints.size(), 1);
    m_follow->freeze();
    m_follow->release(window(3), m_profile);
    latch();
    m_repaints.clear();
    tick(100);
    // The settling frame repaints, because the last frame drawn still carries
    // an offset.
    QVERIFY(!m_repaints.isEmpty());
    m_repaints.clear();
    m_follow->reset();
    QVERIFY(m_repaints.isEmpty());
}

// Each way of dropping an entry that carries an offset repaints its output, or
// the last frame drawn keeps the offset.
void TestResizeFollow::droppingEntriesRepaintsTheirOutputs()
{
    beginThreeColumns();
    m_follow->track(QRectF(410, 0, 520, 800));
    m_repaints.clear();
    m_follow->forget(window(3));
    QCOMPARE(m_repaints, QList<KWin::LogicalOutput*>{outputA()});

    beginThreeColumns();
    m_follow->track(QRectF(410, 0, 520, 800));
    m_repaints.clear();
    m_follow->forgetOutput(outputA());
    QCOMPARE(m_repaints, QList<KWin::LogicalOutput*>{outputA()});

    beginThreeColumns();
    m_follow->track(QRectF(410, 0, 520, 800));
    m_repaints.clear();
    m_follow->reset();
    QCOMPARE(m_repaints, QList<KWin::LogicalOutput*>{outputA()});
    QVERIFY(!m_follow->isActive());
}

QTEST_GUILESS_MAIN(TestResizeFollow)
#include "test_resize_follow.moc"
