// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QTest>
#include "plasmazoneseffect/placementlockdecisions.h"

using namespace PlasmaZones::PlacementLockDecisions;

/**
 * @brief The placement lock (the KeepPlacement rule action): what the effect
 *        does when a locked window leaves the rect that its engine placed it
 *        in. The same rows hold for a zone, a tile and a column.
 */
class TestPlacementLockDecisions : public QObject
{
    Q_OBJECT

private:
    static QRect target()
    {
        return QRect(960, 8, 631, 884);
    }

    // A locked, placed window that took its target and then resized itself to
    // 640x480. KWin has no request in flight: the client changed its own size.
    static State acceptedState()
    {
        State s = commanded(target(), QRect(0, 0, 640, 480));
        s.accepted = true;
        return s;
    }
    static Window drifted()
    {
        Window w;
        w.locked = true;
        w.placed = true;
        w.frame = QRect(960, 8, 640, 480);
        w.requested = QSize(640, 480);
        return w;
    }

private Q_SLOTS:
    void commanded_atTargetIsAccepted()
    {
        QVERIFY(commanded(target(), target()).accepted);
        QVERIFY(commanded(target(), target().adjusted(1, 0, 1, 1)).accepted);
        QVERIFY(!commanded(target(), QRect(0, 0, 640, 480)).accepted);
    }

    void driftAfterAccept_reasserts()
    {
        QCOMPARE(verdict(acceptedState(), drifted(), 10000), Verdict::Reassert);
    }

    // A self-move keeps the size, and the lock still puts the window back.
    void moveAfterAccept_reasserts()
    {
        Window w = drifted();
        w.frame = target().translated(40, 0);
        w.requested = w.frame.size();
        QCOMPARE(verdict(acceptedState(), w, 10000), Verdict::Reassert);
    }

    // Rounding at a fractional scale is the target.
    void withinTolerance_holds()
    {
        Window w = drifted();
        w.frame = target().adjusted(1, -1, 2, 1);
        w.requested = w.frame.size();
        QCOMPARE(verdict(acceptedState(), w, 10000), Verdict::Hold);
    }

    // The first commit at the target accepts the command.
    void firstMatch_accepts()
    {
        State s = commanded(target(), QRect(0, 0, 640, 480));
        Window w = drifted();
        w.frame = target();
        QCOMPARE(verdict(s, w, 10000), Verdict::Accept);
    }

    // A window that never took its target refuses it: the mode's own handling
    // (the nudge, the centering, the column answer) owns it, not the lock.
    void neverAccepted_holds()
    {
        const State s = commanded(target(), QRect(0, 0, 640, 480));
        QCOMPARE(verdict(s, drifted(), 10000), Verdict::Hold);
    }

    // Without the rule, or for a window that no engine holds, nothing.
    void notLockedOrNotPlaced_holds()
    {
        Window w = drifted();
        w.locked = false;
        QCOMPARE(verdict(acceptedState(), w, 10000), Verdict::Hold);
        w = drifted();
        w.placed = false;
        QCOMPARE(verdict(acceptedState(), w, 10000), Verdict::Hold);
    }

    void fullScreenMinimizedOrParked_holds()
    {
        Window w = drifted();
        w.fullScreen = true;
        QCOMPARE(verdict(acceptedState(), w, 10000), Verdict::Hold);
        w = drifted();
        w.minimized = true;
        QCOMPARE(verdict(acceptedState(), w, 10000), Verdict::Hold);
        w = drifted();
        w.parked = true;
        QCOMPARE(verdict(acceptedState(), w, 10000), Verdict::Hold);
    }

    // The user's own move or resize ends the lock until the next command.
    void userGesture_yieldsThenHolds()
    {
        Window w = drifted();
        w.userGesture = true;
        QCOMPARE(verdict(acceptedState(), w, 10000), Verdict::Yield);
        State s = acceptedState();
        s.yielded = true;
        QCOMPARE(verdict(s, drifted(), 10000), Verdict::Hold);
    }

    // A screen change or a nudge sends a placement of its own.
    void settling_waits()
    {
        Window w = drifted();
        w.settling = true;
        QCOMPARE(verdict(acceptedState(), w, 10000), Verdict::Wait);
    }

    // KWin has asked for another size and the client has not answered yet.
    void requestInFlight_waits()
    {
        Window w = drifted();
        w.requested = target().size();
        QCOMPARE(verdict(acceptedState(), w, 10000), Verdict::Wait);
    }

    // A maximize that the engine did not make is undone, also before the
    // window took its target.
    void ownMaximize_unmaximizes()
    {
        Window w = drifted();
        w.maximized = true;
        w.frame = QRect(0, 0, 1600, 900);
        QCOMPARE(verdict(acceptedState(), w, 10000), Verdict::Unmaximize);
        QCOMPARE(verdict(commanded(target(), QRect(0, 0, 640, 480)), w, 10000), Verdict::Unmaximize);
    }

    // The engine's own maximize (autotile monocle, a column maximized to the
    // edges) is the placement.
    void engineMaximize_holds()
    {
        Window w = drifted();
        w.maximized = true;
        w.engineMaximize = true;
        QCOMPARE(verdict(acceptedState(), w, 10000), Verdict::Hold);
    }

    // Two put-backs are at least MinIntervalMs apart.
    void tooSoon_waitsForTheRest()
    {
        State s = acceptedState();
        s.reasserts = 1;
        s.lastReassertMs = 10000;
        QCOMPARE(verdict(s, drifted(), 10100), Verdict::Wait);
        QCOMPARE(retryDelayMs(s, 10100), 300);
        QCOMPARE(verdict(s, drifted(), 10000 + MinIntervalMs), Verdict::Reassert);
    }

    // A client that answers each put-back with its own size again keeps it
    // after the budget, until the engine places it again.
    void budgetSpent_pauses()
    {
        State s = acceptedState();
        s.reasserts = MaxReassertsPerCommand;
        s.lastReassertMs = 1000;
        QCOMPARE(verdict(s, drifted(), 100000), Verdict::Pause);
    }

    void retryDelay_defaultsToSettle()
    {
        QCOMPARE(retryDelayMs(acceptedState(), 10000), SettleMs);
    }
};

QTEST_MAIN(TestPlacementLockDecisions)
#include "test_placement_lock_decisions.moc"
