// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_retained_scroll_screens.cpp
 * @brief Unit tests for RetainedScrollScreens (kwin-effect/tilinghandler/retainedscrollscreens.h).
 */

#include "tilinghandler/retainedscrollscreens.h"

#include <QHash>
#include <QPair>
#include <QRect>
#include <QSet>
#include <QString>
#include <QTest>

#include <optional>

using PlasmaZones::RetainedScrollScreens;

class TestRetainedScrollScreens : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void keepsUnmovedScrolledColumnPastEdge()
    {
        RetainedScrollScreens retained;
        const QString win = QStringLiteral("app|uuid-1");
        const QString screenA = QStringLiteral("Acme:Left:1001");
        const QRect pastEdgeFrame(1600, 40, 900, 1000); // center x=2050, over monitor B [1920..3840)
        const QSet<QString> connected{screenA, QStringLiteral("Acme:Right:1002")};

        QVERIFY(retained.capture(win, screenA, pastEdgeFrame, /*fillsOutput=*/false));
        QCOMPARE(retained.resolve(win, pastEdgeFrame, /*currentlyFillsOutput=*/false, connected), screenA);
    }

    void keepsMaximizedAndFullscreenScrolledColumnsWhileUnchanged()
    {
        RetainedScrollScreens retained;
        const QString maxWin = QStringLiteral("app|max-1");
        const QString fsWin = QStringLiteral("app|fs-1");
        const QString vsLeft = QStringLiteral("Acme:Ultra:1001/vs:0");
        const QString phys = QStringLiteral("Acme:Ultra:1001");
        const QRect outputRect(0, 0, 3840, 1080);
        const QSet<QString> connected{phys};
        const QHash<QString, QSet<QString>> virtuals{{phys, {vsLeft, QStringLiteral("Acme:Ultra:1001/vs:1")}}};

        QVERIFY(retained.capture(maxWin, vsLeft, outputRect, /*fillsOutput=*/true));
        QVERIFY(retained.capture(fsWin, vsLeft, outputRect, /*fillsOutput=*/true));

        QCOMPARE(retained.resolve(maxWin, outputRect, /*currentlyFillsOutput=*/true, connected, virtuals,
                                  /*validateVirtualScreens=*/true),
                 vsLeft);
        QCOMPARE(retained.resolve(fsWin, outputRect, /*currentlyFillsOutput=*/true, connected, virtuals,
                                  /*validateVirtualScreens=*/true),
                 vsLeft);

        // Exiting maximize/fullscreen drops the retained screen immediately.
        QVERIFY(
            retained.resolve(maxWin, outputRect, /*currentlyFillsOutput=*/false, connected, virtuals, true).isEmpty());
        QVERIFY(retained.onFillsOutputChanged(maxWin, /*currentlyFillsOutput=*/false));
        QVERIFY(!retained.contains(maxWin));
        QVERIFY(retained.contains(fsWin));
    }

    void survivesRepeatedDisconnectsWhileUnmovedAndPrunesMoved()
    {
        RetainedScrollScreens retained;
        const QString keptWin = QStringLiteral("app|kept");
        const QString movedWin = QStringLiteral("app|moved");
        const QString closedWin = QStringLiteral("app|closed");
        const QString screenA = QStringLiteral("Acme:Left:1001");
        const QRect frame1(1600, 50, 900, 1000);
        const QRect frame2(1650, 50, 900, 1000);
        const QRect frame3(1700, 50, 900, 1000);
        const QSet<QString> connected{screenA};

        QVERIFY(retained.capture(keptWin, screenA, frame1, false));
        QVERIFY(retained.capture(movedWin, screenA, frame2, false));
        QVERIFY(retained.capture(closedWin, screenA, frame3, false));

        // Second teardown before the daemon re-tiled: keptWin is unchanged,
        // movedWin shifted, closedWin is gone.
        const QStringList pruned =
            retained.pruneAgainstLiveState(connected, [&](const QString& id) -> std::optional<QPair<QRect, bool>> {
                if (id == keptWin) {
                    return QPair<QRect, bool>{frame1, false};
                }
                if (id == movedWin) {
                    return QPair<QRect, bool>{QRect(2100, 100, 900, 1000), false};
                }
                return std::nullopt;
            });

        QCOMPARE(pruned.size(), 2);
        QVERIFY(pruned.contains(movedWin));
        QVERIFY(pruned.contains(closedWin));
        QCOMPARE(retained.resolve(keptWin, frame1, false, connected), screenA);
        QVERIFY(!retained.contains(movedWin));
        QVERIFY(!retained.contains(closedWin));
    }

    void absorbsSingleDecorationRestoreAckThenLocksToNewFrame()
    {
        RetainedScrollScreens retained;
        const QString win = QStringLiteral("app|borderless-1");
        const QString screenA = QStringLiteral("Acme:Left:1001");
        const QRect borderlessFrame(1600, 50, 900, 1000);
        const QRect decoratedFrame(1600, 50, 900, 1032); // +32px title bar at same top-left
        const QSet<QString> connected{screenA};

        QVERIFY(retained.capture(win, screenA, borderlessFrame, /*fillsOutput=*/false,
                                 /*pendingDecorationAck=*/true));

        // First non-user size-only ack re-anchors without dropping.
        QVERIFY(!retained.onFrameGeometryChanged(win, decoratedFrame, /*currentlyFillsOutput=*/false,
                                                 /*isUserGesture=*/false, /*inGeometryApply=*/false));
        QCOMPARE(retained.resolve(win, decoratedFrame, false, connected), screenA);

        // A second resize is NOT a decoration ack and must drop the entry.
        const QRect resizedFrame(1600, 50, 1000, 1032);
        QVERIFY(retained.onFrameGeometryChanged(win, resizedFrame, /*currentlyFillsOutput=*/false,
                                                /*isUserGesture=*/false, /*inGeometryApply=*/false));
        QVERIFY(!retained.contains(win));
    }

    void synchronousDecorationRestoreDoesNotArmPendingAck()
    {
        RetainedScrollScreens retained;
        const QString win = QStringLiteral("app|sync-deco-1");
        const QString screenA = QStringLiteral("Acme:Left:1001");
        const QRect preRestoreFrame(1600, 50, 900, 1000);
        const QRect postRestoreFrame(1600, 50, 900, 1032); // restoreAll() grew frame synchronously
        const QSet<QString> connected{screenA};

        // Unchanged frame after restoreAll() needs a pending ack; changed frame does not.
        QVERIFY(RetainedScrollScreens::needsPendingDecorationAck(/*decorationRestored=*/true, preRestoreFrame,
                                                                 preRestoreFrame));
        QVERIFY(!RetainedScrollScreens::needsPendingDecorationAck(/*decorationRestored=*/true, preRestoreFrame,
                                                                  postRestoreFrame));
        QVERIFY(!RetainedScrollScreens::needsPendingDecorationAck(/*decorationRestored=*/false, preRestoreFrame,
                                                                  preRestoreFrame));

        const bool pendingAck =
            RetainedScrollScreens::needsPendingDecorationAck(true, preRestoreFrame, postRestoreFrame);
        QVERIFY(!pendingAck);
        QVERIFY(retained.capture(win, screenA, postRestoreFrame, /*fillsOutput=*/false, pendingAck));
        QCOMPARE(retained.resolve(win, postRestoreFrame, false, connected), screenA);

        // Because pendingDecorationAck was not armed, the very first subsequent
        // size-only resize must drop the entry rather than being absorbed.
        const QRect laterResize(1600, 50, 900, 1064);
        QVERIFY(retained.onFrameGeometryChanged(win, laterResize, /*currentlyFillsOutput=*/false,
                                                /*isUserGesture=*/false, /*inGeometryApply=*/false));
        QVERIFY(!retained.contains(win));
    }

    void absorbsSingleAsyncTeardownUnparkAndOutputCommitThenFailsClosed()
    {
        RetainedScrollScreens retained;
        const QString screenA = QStringLiteral("Acme:Left:1001");
        const QSet<QString> connected{screenA};
        const QRect parkedFrame(1600, 1400, 900, 1000);
        const QRect unparkRect(1020, 40, 900, 1000);

        // 1. Expected Wayland unpark frame commit + companion outputChanged are
        //    accepted once, re-anchoring to unparkRect; any later change drops.
        const QString wUnpark = QStringLiteral("app|unpark-1");
        QVERIFY(retained.capture(wUnpark, screenA, parkedFrame, /*fillsOutput=*/false, /*pendingDecorationAck=*/false,
                                 unparkRect));
        // Before the async commit lands, resolve still works at the parked frame.
        QCOMPARE(retained.resolve(wUnpark, parkedFrame, false, connected), screenA);
        // Wayland client commits the requested unpark rect and KWin updates output.
        QVERIFY(!retained.onFrameGeometryChanged(wUnpark, unparkRect, /*currentlyFillsOutput=*/false,
                                                 /*isUserGesture=*/false, /*inGeometryApply=*/false));
        QVERIFY(!retained.onOutputChanged(wUnpark, unparkRect));
        QCOMPARE(retained.resolve(wUnpark, unparkRect, false, connected), screenA);
        // Old parked frame no longer resolves after re-anchoring.
        QVERIFY(retained.resolve(wUnpark, parkedFrame, false, connected).isEmpty());
        // A second outputChanged or any subsequent move/resize must drop.
        QVERIFY(retained.onOutputChanged(wUnpark, unparkRect));
        QVERIFY(!retained.contains(wUnpark));

        // 2. A subsequent move after unpark commit drops immediately.
        const QString wMovedAfter = QStringLiteral("app|unpark-2");
        QVERIFY(retained.capture(wMovedAfter, screenA, parkedFrame, false, false, unparkRect));
        QVERIFY(!retained.onFrameGeometryChanged(wMovedAfter, unparkRect, false, false, false));
        QVERIFY(retained.onFrameGeometryChanged(wMovedAfter, QRect(2100, 40, 900, 1000), false, false, false));
        QVERIFY(!retained.contains(wMovedAfter));

        // 3. A different frame arriving instead of the expected unpark rect drops immediately.
        const QString wWrongFrame = QStringLiteral("app|unpark-wrong");
        QVERIFY(retained.capture(wWrongFrame, screenA, parkedFrame, false, false, unparkRect));
        QVERIFY(retained.onFrameGeometryChanged(wWrongFrame, QRect(2200, 80, 900, 1000), false, false, false));
        QVERIFY(!retained.contains(wWrongFrame));

        // 4. Async windowed-fullscreen release commit: requested fullscreen is already
        //    false at capture (fillsOutput=false) while frameGeometry commits asynchronously.
        const QString wWinFs = QStringLiteral("app|winfs-1");
        const QRect fsFrame(0, 0, 1920, 1080);
        const QRect restoredColFrame(100, 40, 900, 1000);
        QVERIFY(retained.capture(wWinFs, screenA, fsFrame, /*fillsOutput=*/false, /*pendingDecorationAck=*/false,
                                 restoredColFrame));
        QVERIFY(!retained.onFillsOutputChanged(wWinFs, /*currentlyFillsOutput=*/false));
        QVERIFY(!retained.onFrameGeometryChanged(wWinFs, restoredColFrame, false, false, false));
        QCOMPARE(retained.resolve(wWinFs, restoredColFrame, false, connected), screenA);
        QVERIFY(retained.onFrameGeometryChanged(wWinFs, QRect(120, 40, 900, 1000), false, false, false));
        QVERIFY(!retained.contains(wWinFs));

        // 5. Coalesced unpark + pending title-bar restore in one commit consumes both acks.
        const QString wCoalesced = QStringLiteral("app|unpark-deco");
        const QRect unparkWithDeco(1020, 40, 900, 1032);
        QVERIFY(retained.capture(wCoalesced, screenA, parkedFrame, false, /*pendingDecorationAck=*/true, unparkRect));
        QVERIFY(!retained.onFrameGeometryChanged(wCoalesced, unparkWithDeco, false, false, false));
        QCOMPARE(retained.resolve(wCoalesced, unparkWithDeco, false, connected), screenA);
        // Both pendingTeardownFrame and pendingDecorationAck are now spent.
        QVERIFY(retained.onFrameGeometryChanged(wCoalesced, QRect(1020, 40, 900, 1064), false, false, false));
        QVERIFY(!retained.contains(wCoalesced));

        // 6. pruneAgainstLiveState accepts an entry whose pending teardown frame just landed.
        const QString wLanded = QStringLiteral("app|unpark-landed");
        QVERIFY(retained.capture(wLanded, screenA, parkedFrame, false, false, unparkRect));
        const QStringList pruned =
            retained.pruneAgainstLiveState(connected, [&](const QString&) -> std::optional<QPair<QRect, bool>> {
                return QPair<QRect, bool>{unparkRect, false};
            });
        QVERIFY(pruned.isEmpty());
        QCOMPARE(retained.resolve(wLanded, unparkRect, false, connected), screenA);
        QVERIFY(retained.resolve(wLanded, parkedFrame, false, connected).isEmpty());
    }

    void releaseOnScreenDropsOnlyMatchingRetainedScreen()
    {
        RetainedScrollScreens retained;
        const QString win = QStringLiteral("app|release-screen");
        const QString screenA = QStringLiteral("Acme:Left:1001");
        const QString screenB = QStringLiteral("Acme:Right:1002");
        const QRect frame(1600, 50, 900, 1000);

        QVERIFY(retained.capture(win, screenA, frame, false));
        QVERIFY(!retained.onWindowReleasedOnScreen(win, screenB));
        QVERIFY(retained.contains(win));
        QVERIFY(retained.onWindowReleasedOnScreen(win, screenA));
        QVERIFY(!retained.contains(win));
        QVERIFY(!retained.onWindowReleasedOnScreen(win, screenA));
    }

    void realMoveOrResizeDropsRetainedScreen()
    {
        RetainedScrollScreens retained;
        const QString screenA = QStringLiteral("Acme:Left:1001");
        const QRect frame(1600, 50, 900, 1000);
        const QSet<QString> connected{screenA};

        // 1. Frame moves away (e.g. shortcut or script move).
        const QString w1 = QStringLiteral("app|move-1");
        QVERIFY(retained.capture(w1, screenA, frame, false));
        QVERIFY(retained.onFrameGeometryChanged(w1, QRect(2200, 80, 900, 1000), false, false, false));
        QVERIFY(!retained.contains(w1));

        // 2. Interactive user drag/resize starts (even before frame changes).
        const QString w2 = QStringLiteral("app|drag-2");
        QVERIFY(retained.capture(w2, screenA, frame, false));
        QVERIFY(retained.onUserMoveResizeStarted(w2));
        QVERIFY(!retained.contains(w2));

        // 3. Interactive resize frame event even with pendingDecorationAck set.
        const QString w3 = QStringLiteral("app|resize-3");
        QVERIFY(retained.capture(w3, screenA, frame, false, /*pendingDecorationAck=*/true));
        QVERIFY(retained.onFrameGeometryChanged(w3, QRect(1600, 50, 950, 1000), false, /*isUserGesture=*/true, false));
        QVERIFY(!retained.contains(w3));

        // 4. KWin outputChanged drops immediately.
        const QString w4 = QStringLiteral("app|output-4");
        QVERIFY(retained.capture(w4, screenA, frame, false));
        QVERIFY(retained.onOutputChanged(w4));
        QVERIFY(!retained.contains(w4));

        // 5. Resolution itself fails closed if caller passes a shifted frame.
        const QString w5 = QStringLiteral("app|stale-resolve-5");
        QVERIFY(retained.capture(w5, screenA, frame, false));
        QVERIFY(retained.resolve(w5, QRect(2000, 50, 900, 1000), false, connected).isEmpty());
    }

    void closeAndExplicitPlacementOrReleaseDropEntry()
    {
        RetainedScrollScreens retained;
        const QString screenA = QStringLiteral("Acme:Left:1001");
        const QRect frame(1600, 50, 900, 1000);

        const QString wClose = QStringLiteral("app|close");
        const QString wPlace = QStringLiteral("app|placed");
        QVERIFY(retained.capture(wClose, screenA, frame, false));
        QVERIFY(retained.capture(wPlace, screenA, frame, false));

        QVERIFY(retained.onWindowClosed(wClose));
        QVERIFY(!retained.contains(wClose));
        QVERIFY(!retained.onWindowClosed(wClose)); // idempotent

        QVERIFY(retained.onWindowPlacedOrReleased(wPlace));
        QVERIFY(!retained.contains(wPlace));
        QVERIFY(!retained.onWindowPlacedOrReleased(wPlace));
        QVERIFY(retained.isEmpty());
    }

    void disconnectedRenamedOrResplitScreensDropEntries()
    {
        RetainedScrollScreens retained;
        const QString screenA = QStringLiteral("Acme:Left:1001");
        const QString screenB = QStringLiteral("Acme:Right:1002");
        const QString screenBvs0 = QStringLiteral("Acme:Right:1002/vs:0");
        const QRect frame(1600, 50, 900, 1000);

        const QString wPhys = QStringLiteral("app|phys");
        const QString wVirt = QStringLiteral("app|virt");
        QVERIFY(retained.capture(wPhys, screenA, frame, false));
        QVERIFY(retained.capture(wVirt, screenBvs0, frame, false));

        // Unplug or rename screenA (e.g. twin added -> screenA/DP-1).
        const QStringList disconnectedDropped =
            retained.pruneForDisconnectedScreens({QStringLiteral("Acme:Left:1001/DP-1"), screenB});
        QCOMPARE(disconnectedDropped, QStringList{wPhys});
        QVERIFY(!retained.contains(wPhys));
        QVERIFY(retained.contains(wVirt));

        // Unsplit screenB: screenBvs0 no longer exists in virtualScreenIdsByPhysical.
        const QStringList unsplitDropped = retained.pruneForVirtualScreens({screenB}, {});
        QCOMPARE(unsplitDropped, QStringList{wVirt});
        QVERIFY(retained.isEmpty());

        // Split a previously unsplit physical screen: physical entry must drop.
        QVERIFY(retained.capture(wPhys, screenA, frame, false));
        const QHash<QString, QSet<QString>> splitA{
            {screenA, {screenA + QStringLiteral("/vs:0"), screenA + QStringLiteral("/vs:1")}}};
        QVERIFY(retained.resolve(wPhys, frame, false, {screenA}, splitA, /*validateVirtualScreens=*/true).isEmpty());
        const QStringList splitDropped = retained.pruneForVirtualScreens({screenA}, splitA);
        QCOMPARE(splitDropped, QStringList{wPhys});
        QVERIFY(retained.isEmpty());
    }

    void teardownOutputAckDisarmsAfterSameOutputCommitOrPrune()
    {
        RetainedScrollScreens retained;
        const QString win = QStringLiteral("app|same-output");
        const QString screenA = QStringLiteral("Acme:Left:1001");
        const QRect parkedFrame(-1800, 0, 1200, 1080);
        const QRect unparkedFrame(0, 0, 1200, 1080);

        // Case 1: Before the teardown frame lands, clearPendingTeardownOutputAck
        // must be a no-op so the synchronous companion outputChanged still lands.
        QVERIFY(retained.capture(win, screenA, parkedFrame, false, false, unparkedFrame));
        QVERIFY(retained.hasPendingTeardownFrame(win));
        retained.clearPendingTeardownOutputAck(win);
        QVERIFY(!retained.onFrameGeometryChanged(win, unparkedFrame, false, false, false));
        QVERIFY(!retained.hasPendingTeardownFrame(win));
        QVERIFY(!retained.onOutputChanged(win, unparkedFrame));
        QVERIFY(retained.contains(win));

        // Case 2: Same-output unpark lands -> clearPendingTeardownOutputAck disarms
        // the latch, so a later unrelated outputChanged fails closed.
        QVERIFY(retained.capture(win, screenA, parkedFrame, false, false, unparkedFrame));
        QVERIFY(!retained.onFrameGeometryChanged(win, unparkedFrame, false, false, false));
        QVERIFY(!retained.hasPendingTeardownFrame(win));
        retained.clearPendingTeardownOutputAck(win);
        QVERIFY(retained.onOutputChanged(win, unparkedFrame));
        QVERIFY(!retained.contains(win));

        // Case 3: pruneAgainstLiveState absorbing a landed teardown also disarms
        // pendingTeardownOutputAck so a subsequent unrelated outputChanged drops.
        QVERIFY(retained.capture(win, screenA, parkedFrame, false, false, unparkedFrame));
        const QStringList dropped =
            retained.pruneAgainstLiveState({screenA}, [&](const QString&) -> std::optional<QPair<QRect, bool>> {
                return qMakePair(unparkedFrame, false);
            });
        QVERIFY(dropped.isEmpty());
        QVERIFY(!retained.hasPendingTeardownFrame(win));
        QVERIFY(retained.onOutputChanged(win, unparkedFrame));
        QVERIFY(!retained.contains(win));
    }

    void rejectsInvalidInputsAndLeavesNonScrollWindowsUnaffected()
    {
        RetainedScrollScreens retained;
        const QRect validFrame(100, 100, 800, 600);
        const QString screenA = QStringLiteral("Acme:Left:1001");

        QVERIFY(!retained.capture(QString(), screenA, validFrame, false));
        QVERIFY(!retained.capture(QStringLiteral("app|1"), QString(), validFrame, false));
        QVERIFY(!retained.capture(QStringLiteral("app|1"), screenA, QRect(), false));
        QVERIFY(!retained.capture(QStringLiteral("app|1"), screenA, QRect(0, 0, 0, 600), false));
        QVERIFY(retained.isEmpty());
        QVERIFY(retained.resolve(QStringLiteral("app|non-scroll"), validFrame, false, {screenA}).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestRetainedScrollScreens)
#include "test_retained_scroll_screens.moc"
