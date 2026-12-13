// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// ChordButtonHold (kwin-effect/plasmazoneseffect/chordbuttonhold.h): a mouse
// button a wheel chord uses as its modifier is held back from the window under
// the pointer, swallowed when a chord used it, and replayed as a click when
// none did (#1334).

#include <QTest>

#include "plasmazoneseffect/chordbuttonhold.h"

using namespace PlasmaZones;
using Release = ChordButtonHold::Release;

class TestChordButtonHold : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // The reported case: Back held, the wheel scrolls the strip, Back
    // released. The browser sees neither half.
    void usedAsModifier_isSwallowed()
    {
        ChordButtonHold hold;
        QVERIFY(hold.press(Qt::BackButton, /*chordable=*/true));
        hold.chordFired(Qt::BackButton);
        QCOMPARE(hold.release(Qt::BackButton), Release::Swallow);
        QCOMPARE(hold.held(), Qt::MouseButtons());
    }

    // Back clicked with no wheel: the browser still goes back, from a replay.
    void clickWithNoChord_isReplayed()
    {
        ChordButtonHold hold;
        QVERIFY(hold.press(Qt::BackButton, true));
        QCOMPARE(hold.release(Qt::BackButton), Release::Replay);
    }

    // A button no chord uses goes through untouched both ways.
    void notChordable_passesThrough()
    {
        ChordButtonHold hold;
        QVERIFY(!hold.press(Qt::LeftButton, /*chordable=*/false));
        QCOMPARE(hold.release(Qt::LeftButton), Release::PassThrough);
    }

    // A chord that fired with another button held does not mark this one.
    void chordWithAnotherButton_stillReplaysThisOne()
    {
        ChordButtonHold hold;
        QVERIFY(hold.press(Qt::BackButton, true));
        hold.chordFired(Qt::ForwardButton);
        QCOMPARE(hold.release(Qt::BackButton), Release::Replay);
    }

    // Two chord buttons held at once are tracked apart.
    void twoButtons_areTrackedApart()
    {
        ChordButtonHold hold;
        QVERIFY(hold.press(Qt::BackButton, true));
        QVERIFY(hold.press(Qt::ForwardButton, true));
        hold.chordFired(Qt::BackButton | Qt::ForwardButton);
        QCOMPARE(hold.release(Qt::BackButton), Release::Swallow);
        QCOMPARE(hold.held(), Qt::MouseButtons(Qt::ForwardButton));
        QCOMPARE(hold.release(Qt::ForwardButton), Release::Swallow);
    }

    // A release that a filter ahead of ours consumed must not leave the
    // button held: the next press starts a fresh cycle.
    void freshPress_endsALostCycle()
    {
        ChordButtonHold hold;
        QVERIFY(hold.press(Qt::BackButton, true));
        hold.chordFired(Qt::BackButton);
        // (the release never reaches us)
        QVERIFY(!hold.press(Qt::BackButton, /*chordable=*/false));
        QCOMPARE(hold.held(), Qt::MouseButtons());
        QCOMPARE(hold.release(Qt::BackButton), Release::PassThrough);
    }

    // A chord after the release does not reach back to a finished cycle.
    void chordAfterRelease_marksNothing()
    {
        ChordButtonHold hold;
        QVERIFY(hold.press(Qt::BackButton, true));
        QCOMPARE(hold.release(Qt::BackButton), Release::Replay);
        hold.chordFired(Qt::BackButton);
        QVERIFY(hold.press(Qt::BackButton, true));
        QCOMPARE(hold.release(Qt::BackButton), Release::Replay);
    }

    // A held button that travels with no chord is a drag: the motion hands
    // it back, and its release then passes through.
    void travelWithNoChord_isADrag()
    {
        ChordButtonHold hold;
        QVERIFY(hold.press(Qt::LeftButton, true, QPointF(100, 100), 0x110));
        QCOMPARE(hold.motion(QPointF(103, 102), 8.0), Qt::MouseButtons());
        QCOMPARE(hold.motion(QPointF(110, 100), 8.0), Qt::MouseButtons(Qt::LeftButton));
        QCOMPARE(hold.nativeButton(Qt::LeftButton), quint32(0x110));
        QCOMPARE(hold.held(), Qt::MouseButtons());
        QCOMPARE(hold.release(Qt::LeftButton), Release::PassThrough);
    }

    // A button a chord used stays held however far the pointer goes: the
    // hand moves while it turns the wheel.
    void travelAfterAChord_staysHeld()
    {
        ChordButtonHold hold;
        QVERIFY(hold.press(Qt::BackButton, true, QPointF(0, 0)));
        hold.chordFired(Qt::BackButton);
        QCOMPARE(hold.motion(QPointF(300, 0), 8.0), Qt::MouseButtons());
        QCOMPARE(hold.release(Qt::BackButton), Release::Swallow);
    }

    // Each button measures from its own press.
    void travel_isPerButton()
    {
        ChordButtonHold hold;
        QVERIFY(hold.press(Qt::BackButton, true, QPointF(0, 0)));
        QVERIFY(hold.press(Qt::ForwardButton, true, QPointF(20, 0)));
        QCOMPARE(hold.motion(QPointF(20, 0), 8.0), Qt::MouseButtons(Qt::BackButton));
        QCOMPARE(hold.held(), Qt::MouseButtons(Qt::ForwardButton));
    }

    // A filter ahead of the hold consumed the release (an effect's mouse
    // interception, a window move). The next pointer event shows the button
    // up, so it leaves the hold, and a later travel replays no press: a
    // replayed press of a button that is up stays pressed in the compositor,
    // and the wheel then scrolls the strip with no button held.
    void lostRelease_thenTravel_replaysNoPress()
    {
        ChordButtonHold hold;
        QVERIFY(hold.press(Qt::BackButton, true, QPointF(0, 0)));
        // (the release never reaches us)
        hold.sync(Qt::NoButton);
        QCOMPARE(hold.held(), Qt::MouseButtons());
        QCOMPARE(hold.motion(QPointF(100, 0), 8.0), Qt::MouseButtons());
        QCOMPARE(hold.release(Qt::BackButton), Release::PassThrough);
    }

    // Only the buttons that are up leave the hold. One still down keeps its
    // state and its chord mark.
    void sync_keepsTheButtonsThatAreDown()
    {
        ChordButtonHold hold;
        QVERIFY(hold.press(Qt::BackButton, true));
        QVERIFY(hold.press(Qt::ForwardButton, true));
        hold.chordFired(Qt::ForwardButton);
        hold.sync(Qt::ForwardButton | Qt::LeftButton);
        QCOMPARE(hold.held(), Qt::MouseButtons(Qt::ForwardButton));
        QCOMPARE(hold.release(Qt::ForwardButton), Release::Swallow);
    }
};

QTEST_GUILESS_MAIN(TestChordButtonHold)
#include "test_chord_button_hold.moc"
