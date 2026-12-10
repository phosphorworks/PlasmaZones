// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QTest>
#include "plasmazoneseffect/waylandnudgedecisions.h"

using PlasmaZones::WaylandNudgeDecisions::Verdict;
using PlasmaZones::WaylandNudgeDecisions::verdict;
using PlasmaZones::WaylandNudgeDecisions::Window;

/**
 * @brief The verdict of the Wayland tile-resize nudge: what the effect does
 *        with a Wayland window that did not take the size of a placement.
 */
class TestWaylandNudgeDecisions : public QObject
{
    Q_OBJECT

private:
    // A 640x480 window placed into a 631x884 tile at (960, 8), which it
    // refused: it is still 640x480, at the tile origin.
    static Window refused()
    {
        Window w;
        w.target = QSize(631, 884);
        w.targetOrigin = QPoint(960, 8);
        w.before = QSize(640, 480);
        w.committed = QSize(640, 480);
        w.committedOrigin = QPoint(960, 8);
        w.constrainedTarget = w.target;
        return w;
    }

private Q_SLOTS:
    // A client that ignores a configure without a tiled state gets the nudge.
    void refusedResizable_nudges()
    {
        QCOMPARE(verdict(refused()), Verdict::Nudge);
    }

    // The autotile centering pass centered the refusing client before the nudge
    // ran. Its frame is the refused size at the centered position, and the
    // nudge still runs: the centering pass is no reason to keep the client from
    // its tile.
    void refusedCentred_nudges()
    {
        Window w = refused();
        w.committedOrigin = QPoint(960, 210);
        QCOMPARE(verdict(w), Verdict::Nudge);
    }

    // A title bar that the placement took off changes the frame a little, and
    // the client still refused.
    void refusedWithDecorationChange_nudges()
    {
        Window w = refused();
        w.committed = QSize(640, 450);
        QCOMPARE(verdict(w), Verdict::Nudge);
    }

    // A client whose maximum size is smaller than the tile cannot take the
    // tile in any state.
    void maximumBelowTarget_noNudge()
    {
        Window w = refused();
        w.constrainedTarget = QSize(640, 480);
        QCOMPARE(verdict(w), Verdict::None);
    }

    // KWin does not tile a window that it cannot resize.
    void notResizable_noNudge()
    {
        Window w = refused();
        w.resizable = false;
        QCOMPARE(verdict(w), Verdict::None);
    }

    // A window in a KWin tile already has a tiled state.
    void kwinTileHeld_noNudge()
    {
        Window w = refused();
        w.kwinTileHeld = true;
        QCOMPARE(verdict(w), Verdict::None);
    }

    // A client that answered with a size of its own (an aspect lock) moved
    // away from its old size, which is not a refusal.
    void ownAnswer_noNudge()
    {
        Window w = refused();
        w.committed = QSize(500, 700);
        QCOMPARE(verdict(w), Verdict::None);
    }

    // The client took the target.
    void tookTarget_none()
    {
        Window w = refused();
        w.committed = w.target;
        QCOMPARE(verdict(w), Verdict::None);
    }

    // Rounding of a pixel is the target.
    void tookTargetWithinRounding_none()
    {
        Window w = refused();
        w.committed = QSize(632, 883);
        QCOMPARE(verdict(w), Verdict::None);
    }

    // The client has the target size but stayed at its old position.
    void targetSizeElsewhere_reanchors()
    {
        Window w = refused();
        w.committed = w.target;
        w.committedOrigin = QPoint(400, 100);
        QCOMPARE(verdict(w), Verdict::Reanchor);
    }

    // A position one pixel off is rounding at a fractional scale, not a
    // window at another position.
    void targetSizeOnePixelOff_none()
    {
        Window w = refused();
        w.committed = w.target;
        w.committedOrigin = QPoint(961, 7);
        QCOMPARE(verdict(w), Verdict::None);
    }

    // KWin does not tile a window that is minimized or on another desktop or
    // activity, so the nudge waits until the window shows.
    void refusedHidden_defers()
    {
        Window w = refused();
        w.shown = false;
        QCOMPARE(verdict(w), Verdict::Defer);
    }

    // A hidden window that took its target needs nothing.
    void tookTargetHidden_none()
    {
        Window w = refused();
        w.committed = w.target;
        w.shown = false;
        QCOMPARE(verdict(w), Verdict::None);
    }
};

QTEST_MAIN(TestWaylandNudgeDecisions)
#include "test_wayland_nudge_decisions.moc"
