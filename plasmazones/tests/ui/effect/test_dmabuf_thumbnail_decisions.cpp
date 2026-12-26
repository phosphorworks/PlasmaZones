// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_dmabuf_thumbnail_decisions.cpp
 * @brief The answers of the daemon to a dma-buf thumbnail
 *        (compositor/dmabufthumbnaildecisions.h), and the run of failures
 *        that switches the session to raw pixels. A daemon that does not know
 *        its device yet answers notReady, and that answer never counts.
 */

#include "compositor/dmabufthumbnaildecisions.h"

#include <QTest>

using namespace PlasmaZones::DmabufThumbnailDecisions;

class TestDmabufThumbnailDecisions : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// The second answer, notReady, tells a daemon that does not know its
    /// device yet apart from one that cannot import. An older daemon sends
    /// one answer only, so its refusal is a refusal.
    void repliesAreReadInFull()
    {
        QCOMPARE(classifyDmabufReply(false, false, false, false), DmabufReply::Failed);
        QCOMPARE(classifyDmabufReply(true, true, true, false), DmabufReply::Accepted);
        QCOMPARE(classifyDmabufReply(true, true, false, false), DmabufReply::Accepted);
        QCOMPARE(classifyDmabufReply(true, false, true, false), DmabufReply::Refused);
        QCOMPARE(classifyDmabufReply(true, false, false, false), DmabufReply::Refused);
        QCOMPARE(classifyDmabufReply(true, false, true, true), DmabufReply::NotReady);
    }

    /// Two refusals in a row switch the session to raw pixels. Any number of
    /// notReady answers, as many as the windows of a Snap Assist before the
    /// daemon knows its device, does not, and does not break a run either.
    void onlyRefusalsCount()
    {
        int failures = 0;
        for (int i = 0; i < 5; ++i) {
            QVERIFY(!countDmabufReply(failures, DmabufReply::NotReady));
        }
        QCOMPARE(failures, 0);

        QVERIFY(!countDmabufReply(failures, DmabufReply::Refused));
        QVERIFY(!countDmabufReply(failures, DmabufReply::NotReady));
        QVERIFY(!countDmabufReply(failures, DmabufReply::Failed));
        QCOMPARE(failures, 1);
        QVERIFY(countDmabufReply(failures, DmabufReply::Refused));
        QCOMPARE(failures, DmabufFailureThreshold);

        failures = 1;
        QVERIFY(!countDmabufReply(failures, DmabufReply::Accepted));
        QCOMPARE(failures, 0);
        QVERIFY(!countDmabufReply(failures, DmabufReply::Refused));
    }

    /// A daemon that never learns its device answers notReady for good. A
    /// run of DmabufNotReadyThreshold Snap Assist shows with such answers
    /// switches the session to raw pixels. A show counts once. An accepted
    /// buffer or a refusal ends the run, and a failed call leaves it.
    void aLongRunOfNotReadyEndsDmabuf()
    {
        NotReadyRun run;
        // One show with more windows than the threshold counts once, so it
        // cannot end dma-buf before its overlay window renders.
        for (int i = 0; i < 2 * DmabufNotReadyThreshold; ++i) {
            QVERIFY(!countNotReadyReply(run, DmabufReply::NotReady, 1));
        }
        QCOMPARE(run.shows, 1);
        // A late answer of an older show does not count again.
        QVERIFY(!countNotReadyReply(run, DmabufReply::NotReady, 0));
        QCOMPARE(run.shows, 1);
        for (int show = 2; show < DmabufNotReadyThreshold; ++show) {
            QVERIFY(!countNotReadyReply(run, DmabufReply::NotReady, show));
        }
        QVERIFY(!countNotReadyReply(run, DmabufReply::Failed, DmabufNotReadyThreshold));
        QCOMPARE(run.shows, DmabufNotReadyThreshold - 1);
        QVERIFY(countNotReadyReply(run, DmabufReply::NotReady, DmabufNotReadyThreshold));

        run = NotReadyRun{DmabufNotReadyThreshold - 1, 7};
        QVERIFY(!countNotReadyReply(run, DmabufReply::Accepted, 8));
        QCOMPARE(run.shows, 0);
        run = NotReadyRun{DmabufNotReadyThreshold - 1, 7};
        QVERIFY(!countNotReadyReply(run, DmabufReply::Refused, 8));
        QCOMPARE(run.shows, 0);
        // After a reset, a reply of the show that was counted counts again.
        QVERIFY(!countNotReadyReply(run, DmabufReply::NotReady, 7));
        QCOMPARE(run.shows, 1);
        QVERIFY(DmabufNotReadyThreshold > DmabufFailureThreshold);
    }

    /// A failed descriptor side-channel transfer arrives as InvalidArgs.
    /// The capture falls back to raw pixels for that candidate without counting
    /// toward the session-wide dma-buf disable threshold. Other transport
    /// failures (daemon restart / timeout) do not re-enqueue raw pixels.
    void invalidArgsFailureTriggersPixelFallbackWithoutDisablingDmabuf()
    {
        QVERIFY(shouldFallbackToPixelsOnFailure(QStringLiteral("org.freedesktop.DBus.Error.InvalidArgs")));
        QVERIFY(!shouldFallbackToPixelsOnFailure(QStringLiteral("org.freedesktop.DBus.Error.ServiceUnknown")));
        QVERIFY(!shouldFallbackToPixelsOnFailure(QStringLiteral("org.freedesktop.DBus.Error.NoReply")));
        QVERIFY(!shouldFallbackToPixelsOnFailure(QStringLiteral("org.freedesktop.DBus.Error.Failed")));
        QVERIFY(!shouldFallbackToPixelsOnFailure(QString()));

        int failures = 0;
        NotReadyRun run;
        const DmabufReply answer = classifyDmabufReply(false, false, false, false);
        QCOMPARE(answer, DmabufReply::Failed);
        QVERIFY(!countDmabufReply(failures, answer));
        QVERIFY(!countNotReadyReply(run, answer, 1));
        QCOMPARE(failures, 0);
        QCOMPARE(run.shows, 0);
    }
};

QTEST_GUILESS_MAIN(TestDmabufThumbnailDecisions)
#include "test_dmabuf_thumbnail_decisions.moc"
