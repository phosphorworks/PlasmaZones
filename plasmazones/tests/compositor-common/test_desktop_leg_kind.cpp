// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pure half of the desktop legs (transitions/desktoplegkind.h):
// - peekLegResumes: which new peek leg resumes the live leg of an output. A
//   resumed leg continues the visible motion, so it takes the progress and the
//   iLegSeed of the leg that it displaces. Every other leg restarts.
// - SwitchSeedMemo: the outputs of one desktop switch share one iLegSeed.
// - switchLegRetargets and displacedLegsToDrop: a switch during a switch
//   continues from the live leg, which stays under the new one until its own
//   lifetime ends, and at most kMaxDisplacedSwitchLegs legs stay.
// - desktopPassCullsWindow: an outgoing window that the pass keeps visible for
//   its client is drawn only by the pass.

#include <QTest>

#include "transitions/desktoplegkind.h"

#include <cstdint>
#include <vector>

using PlasmaZones::DesktopLegKind;
using PlasmaZones::desktopPassCullsWindow;
using PlasmaZones::displacedLegsToDrop;
using PlasmaZones::kMaxDisplacedSwitchLegs;
using PlasmaZones::peekLegResumes;
using PlasmaZones::switchLegRetargets;
using PlasmaZones::SwitchSeedMemo;

namespace {
struct Leg
{
    std::int64_t startTimeMs = 0;
    int durationMs = 0;
};
} // namespace

class TestDesktopLegKind : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void onlyTheOppositePeekLegResumes_data()
    {
        QTest::addColumn<int>("live");
        QTest::addColumn<int>("desired");
        QTest::addColumn<bool>("resumes");
        QTest::newRow("hide then show") << int(DesktopLegKind::PeekHide) << int(DesktopLegKind::PeekShow) << true;
        QTest::newRow("show then hide") << int(DesktopLegKind::PeekShow) << int(DesktopLegKind::PeekHide) << true;
        QTest::newRow("hide then hide") << int(DesktopLegKind::PeekHide) << int(DesktopLegKind::PeekHide) << false;
        QTest::newRow("show then show") << int(DesktopLegKind::PeekShow) << int(DesktopLegKind::PeekShow) << false;
        QTest::newRow("switch then hide") << int(DesktopLegKind::Switch) << int(DesktopLegKind::PeekHide) << false;
        QTest::newRow("switch then show") << int(DesktopLegKind::Switch) << int(DesktopLegKind::PeekShow) << false;
        QTest::newRow("hide then switch") << int(DesktopLegKind::PeekHide) << int(DesktopLegKind::Switch) << false;
    }

    void onlyTheOppositePeekLegResumes()
    {
        QFETCH(int, live);
        QFETCH(int, desired);
        QFETCH(bool, resumes);
        QCOMPARE(peekLegResumes(DesktopLegKind(live), DesktopLegKind(desired)), resumes);
    }

    // KWin reports one global switch as one begin() per output in one turn.
    // Every output of it takes the first output's seed.
    void switchSeedMemoSharesOneSeedPerSwitch()
    {
        int d1 = 0;
        int d2 = 0;
        int d3 = 0;
        SwitchSeedMemo memo;
        QCOMPARE(memo.seedFor(&d1, &d2, 0.25f), 0.25f);
        QCOMPARE(memo.seedFor(&d1, &d2, 0.75f), 0.25f);
        QCOMPARE(memo.seedFor(&d1, &d2, 0.5f), 0.25f);
        // Another switch in the same turn is another leg.
        QCOMPARE(memo.seedFor(&d2, &d3, 0.5f), 0.5f);
        QCOMPARE(memo.seedFor(&d2, &d3, 0.125f), 0.5f);
    }

    // The end of the turn ends the switch: the next switch draws a new seed,
    // also with the same endpoints.
    void switchSeedMemoClearsAtTheEndOfTheTurn()
    {
        int d1 = 0;
        int d2 = 0;
        SwitchSeedMemo memo;
        QCOMPARE(memo.seedFor(&d1, &d2, 0.25f), 0.25f);
        memo.clear();
        QCOMPARE(memo.seedFor(&d1, &d2, 0.75f), 0.75f);
    }

    // Only a live Switch leg in its lifetime continues. A peek leg, or a
    // switch leg that already ended, gives way to a new leg.
    void onlyALiveSwitchLegRetargets()
    {
        QVERIFY(switchLegRetargets(DesktopLegKind::Switch, 0, 400));
        QVERIFY(switchLegRetargets(DesktopLegKind::Switch, 399, 400));
        QVERIFY(!switchLegRetargets(DesktopLegKind::Switch, 400, 400));
        QVERIFY(!switchLegRetargets(DesktopLegKind::Switch, 900, 400));
        QVERIFY(!switchLegRetargets(DesktopLegKind::PeekHide, 100, 400));
        QVERIFY(!switchLegRetargets(DesktopLegKind::PeekShow, 100, 400));
    }

    // Legs in their lifetime stay. An expired leg shows its incoming desktop
    // alone, so it goes with every leg under it, even a leg under it that is
    // still in its own lifetime.
    void expiredDisplacedLegsDropWithTheLegsUnderThem()
    {
        QCOMPARE(displacedLegsToDrop(std::vector<Leg>{}, 1000), std::size_t(0));
        const std::vector<Leg> live{{900, 400}, {950, 400}};
        QCOMPARE(displacedLegsToDrop(live, 1000), std::size_t(0));
        const std::vector<Leg> oldestDone{{500, 400}, {950, 400}};
        QCOMPARE(displacedLegsToDrop(oldestDone, 1000), std::size_t(1));
        // A leg at the exact end of its lifetime has ended.
        const std::vector<Leg> oldestAtEnd{{600, 400}, {950, 400}};
        QCOMPARE(displacedLegsToDrop(oldestAtEnd, 1000), std::size_t(1));
        // The second leg ran out before the first one (a shorter lifetime):
        // both go.
        const std::vector<Leg> middleDone{{700, 2000}, {800, 100}, {950, 400}};
        QCOMPARE(displacedLegsToDrop(middleDone, 1000), std::size_t(2));
        const std::vector<Leg> allDone{{100, 400}, {200, 400}};
        QCOMPARE(displacedLegsToDrop(allDone, 1000), std::size_t(2));
    }

    // Over the cap the oldest legs go, whatever their lifetimes.
    void displacedLegsKeepTheCap()
    {
        std::vector<Leg> legs;
        for (std::size_t i = 0; i < kMaxDisplacedSwitchLegs + 2; ++i) {
            legs.push_back({std::int64_t(900 + i), 2000});
        }
        QCOMPARE(displacedLegsToDrop(legs, 1000), std::size_t(2));
        // Over the cap, an expired leg above the cap's cut still drops the
        // legs under it.
        legs[kMaxDisplacedSwitchLegs].durationMs = 50;
        QCOMPARE(displacedLegsToDrop(legs, 1000), kMaxDisplacedSwitchLegs + 1);
        legs.resize(kMaxDisplacedSwitchLegs);
        QCOMPARE(displacedLegsToDrop(legs, 1000), std::size_t(0));
    }

    void onlyAReferencedOffDesktopWindowIsCulled_data()
    {
        QTest::addColumn<bool>("refHeld");
        QTest::addColumn<bool>("onCurrentDesktop");
        QTest::addColumn<bool>("directDrive");
        QTest::addColumn<bool>("culled");
        QTest::newRow("outgoing window, scene walk") << true << false << false << true;
        QTest::newRow("outgoing window, the pass draws it") << true << false << true << false;
        QTest::newRow("moved onto the current desktop") << true << true << false << false;
        QTest::newRow("no reference") << false << false << false << false;
    }

    void onlyAReferencedOffDesktopWindowIsCulled()
    {
        QFETCH(bool, refHeld);
        QFETCH(bool, onCurrentDesktop);
        QFETCH(bool, directDrive);
        QFETCH(bool, culled);
        QCOMPARE(desktopPassCullsWindow(refHeld, onCurrentDesktop, directDrive), culled);
    }
};

QTEST_GUILESS_MAIN(TestDesktopLegKind)
#include "test_desktop_leg_kind.moc"
