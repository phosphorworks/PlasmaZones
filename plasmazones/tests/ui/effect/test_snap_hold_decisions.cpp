// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_snap_hold_decisions.cpp
 * @brief The snap hold (plasmazoneseffect/snapholddecisions.h): when the
 *        client of a window in a zone resizes itself, the effect puts the
 *        window back in the zone, once per size the client gives itself. The
 *        hold respects the answers of the client, its minimum and a bound.
 *
 * Each case walks the frames of one window as the effect sees them: the
 * size KWin last asked of the client, and the frame size it has now.
 */

#include "plasmazoneseffect/snapholddecisions.h"

#include <QTest>

using namespace PlasmaZones::SnapHoldDecisions;

namespace {
// The zone at the right edge of a 1920x1080 screen that the capture snapped
// a terminal into, and the size the terminal grew to after it took the zone.
const QRect kZone(1444, 8, 468, 1064);
const QSizeF kGrown(924, 650);
const QSizeF kNoMinimum(0, 0);

Hold armed()
{
    Hold hold;
    hold.zone = kZone;
    return hold;
}
} // namespace

class TestSnapHoldDecisions : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // The client takes the zone, then grows by itself. The zone goes back
    // once. The step that puts it back is where the effect records the grown
    // size as the free size. The answer to that re-assert is an answer, not
    // another resize of the client's own.
    void clientThatGrowsAfterTheSnapStaysInTheZone()
    {
        Hold hold = armed();
        // The zone configure is in flight: the frame still has the open size.
        QCOMPARE(advance(hold, kZone.size(), QSizeF(924, 590), kNoMinimum, false), Step::Wait);
        // The client answers with the zone.
        QCOMPARE(advance(hold, kZone.size(), kZone.size(), kNoMinimum, false), Step::Keep);
        QVERIFY(hold.answered);
        // Seconds later it grows by itself. KWin takes the size it committed
        // as the asked size, so the two agree.
        QCOMPARE(advance(hold, kGrown, kGrown, kNoMinimum, false), Step::Reassert);
        QCOMPARE(hold.reasserts, 1);
        QVERIFY(!hold.answered);
        // The re-assert's configure, then its answer.
        QCOMPARE(advance(hold, kZone.size(), kGrown, kNoMinimum, false), Step::Wait);
        QCOMPARE(advance(hold, kZone.size(), kZone.size(), kNoMinimum, false), Step::Keep);
        QVERIFY(hold.answered);
    }

    // The first frame after a command answers it. A client can answer the
    // zone with a size of its own, such as the cell steps of a terminal or a
    // smaller maximum. The hold does not fight that answer. It never reads
    // the answer as a resize of the client's own, so it never records it.
    void answerWithAnotherSizeIsReleased()
    {
        Hold hold = armed();
        QCOMPARE(advance(hold, QSizeF(460, 1050), QSizeF(460, 1050), kNoMinimum, false), Step::Release);
        QCOMPARE(hold.reasserts, 0);
    }

    // A client whose minimum is larger than the zone keeps its minimum,
    // whether it refuses the zone or grows to a minimum it raised later.
    void minimumLargerThanTheZoneIsKept()
    {
        const QSizeF minimum(600, 400);
        Hold refusing = armed();
        QCOMPARE(advance(refusing, QSizeF(600, 1064), QSizeF(600, 1064), minimum, false), Step::YieldToMinSize);

        Hold raised = armed();
        QCOMPARE(advance(raised, kZone.size(), kZone.size(), kNoMinimum, false), Step::Keep);
        QCOMPARE(advance(raised, QSizeF(600, 1064), QSizeF(600, 1064), minimum, false), Step::YieldToMinSize);
        QCOMPARE(raised.reasserts, 0);

        // A minimum that fits the zone does not excuse a resize.
        QVERIFY(!minimumExceedsZone(kZone, QSizeF(400, 300)));
        QVERIFY(minimumExceedsZone(kZone, QSizeF(0, 1100)));
    }

    // A client that keeps growing out of the zone after each re-assert gets
    // MaxReasserts of them. Then the hold gives up, so no configure storm
    // starts.
    void clientThatFightsTheZoneStopsAfterTheBound()
    {
        Hold hold = armed();
        QCOMPARE(advance(hold, kZone.size(), kZone.size(), kNoMinimum, false), Step::Keep);
        int reasserts = 0;
        Step last = Step::Keep;
        for (int frame = 0; frame < 20; ++frame) {
            last = advance(hold, kGrown, kGrown, kNoMinimum, false);
            if (last != Step::Reassert) {
                break;
            }
            ++reasserts;
            QCOMPARE(advance(hold, kZone.size(), kZone.size(), kNoMinimum, false), Step::Keep);
        }
        QCOMPARE(reasserts, MaxReasserts);
        QCOMPARE(last, Step::GiveUp);
    }

    // A command to another rect makes the held zone stale. Examples are a
    // resnap after a resolution change and a float restore. A hold that
    // stayed would read the answer to the new rect as a resize of the
    // client's own. It would then put the window back in the old zone. The
    // apply ends the hold, and a snap arms it again after its apply.
    void applyOfAnotherRectEndsTheHold()
    {
        Hold hold = armed();
        QCOMPARE(advance(hold, kZone.size(), kZone.size(), kNoMinimum, false), Step::Keep);
        QVERIFY(survivesApply(hold, kZone));
        const QRect resnapped(1284, 8, 628, 1064);
        QVERIFY(!survivesApply(hold, resnapped));
        // What the stale hold would do with the answer to the new rect.
        QCOMPARE(step(hold, resnapped.size(), resnapped.size(), kNoMinimum, false), Step::Reassert);
    }

    // A title-bar hide or a raw apply of the zone is a command too. The
    // commit that answers it is not a resize of the client's own. A client
    // that rounds its size to its cells answers the new configure a few
    // pixels off the zone. The hold respects that answer, as it respects the
    // answer to the snap, and reports no free size. A command to another
    // rect ends the hold.
    void commandWaitsForItsAnswerAgain()
    {
        Hold hold = armed();
        QCOMPARE(advance(hold, kZone.size(), kZone.size(), kNoMinimum, false), Step::Keep);
        QVERIFY(hold.answered);
        const QSizeF rounded(kZone.width(), kZone.height() - 7);
        // KWin reconciles the asked size to the answer, so both are the
        // rounded size on the commit that answers.
        QCOMPARE(step(hold, rounded, rounded, kNoMinimum, false), Step::Reassert);
        QVERIFY(noteCommand(hold, kZone, true));
        QVERIFY(!hold.answered);
        QCOMPARE(advance(hold, rounded, rounded, kNoMinimum, false), Step::Release);

        // A command that changed nothing (a forced border, a raw apply of
        // the frame that KWin asks already) gets no answer. The hold keeps
        // its answered state, so the next resize of the client's own is put
        // back in the zone.
        Hold unchanged = armed();
        QCOMPARE(advance(unchanged, kZone.size(), kZone.size(), kNoMinimum, false), Step::Keep);
        // A move alone sends no configure, so no answer is due.
        QVERIFY(!answerDueFor(kZone, kZone.translated(40, 0)));
        QVERIFY(answerDueFor(kZone, kZone.adjusted(0, 0, 0, -7)));
        QVERIFY(noteCommand(unchanged, kZone, answerDueFor(kZone, kZone.translated(40, 0))));
        QVERIFY(unchanged.answered);
        QCOMPARE(step(unchanged, rounded, rounded, kNoMinimum, false), Step::Reassert);

        Hold moved = armed();
        QVERIFY(!noteCommand(moved, QRect(1284, 8, 628, 1064), true));
    }

    // A rule that hides the title bar of a snapped window takes the
    // decoration away in the zone only. The client that grows there gives a
    // frame without a title bar. The free frame puts the title bar back
    // around the same client. Without it, the window leaves the zone a title
    // bar shorter than the client asked.
    void hiddenTitleBarIsAddedToTheFreeSize()
    {
        const QMargins titleBar(0, 28, 0, 0);
        QCOMPARE(freeFrameSize(QSizeF(924, 622), titleBar, false), QSizeF(924, 650));
        QCOMPARE(freeFrameSize(kGrown, QMargins(), false), kGrown);
        QCOMPARE(freeFrameSize(QSizeF(900, 600), QMargins(4, 30, 4, 4), false), QSizeF(908, 634));
    }

    // A rule that hides the title bar everywhere keeps it hidden out of the
    // zone too. The free frame is then the frame the client gave itself.
    // Adding the title bar would make the window 28 px too tall.
    void alwaysHiddenTitleBarIsNotAdded()
    {
        const QMargins titleBar(0, 28, 0, 0);
        QCOMPARE(freeFrameSize(QSizeF(924, 622), titleBar, true), QSizeF(924, 622));
        QCOMPARE(freeFrameSize(kGrown, QMargins(), true), kGrown);
    }

    // The user owns the frame for a move or a resize.
    void userGestureDropsTheHold()
    {
        Hold hold = armed();
        hold.answered = true;
        QCOMPARE(advance(hold, kGrown, kGrown, kNoMinimum, true), Step::Drop);
    }
};

QTEST_GUILESS_MAIN(TestSnapHoldDecisions)
#include "test_snap_hold_decisions.moc"
