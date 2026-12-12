// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_command_stamps.cpp
 * @brief WindowCommandStamps (plasmazoneseffect/effect_state.h): a daemon loss
 *        supersedes every deferred apply at once (F405), while a zero stamp
 *        stays current as before, and a command that sets no rect carries an
 *        owed stale-ack answer (F1115), never one already voided (F1131). A
 *        strip command holds through the strip entries that a cascade has
 *        scheduled and not applied yet, and no further (#152).
 */

#include "plasmazoneseffect/effect_state.h"
#include <QTest>

using PlasmaZones::WindowCommandStamps;

namespace {
// The stamps key on the window pointer and never dereference it.
const KWin::EffectWindow* fakeWindow(quintptr value)
{
    return reinterpret_cast<const KWin::EffectWindow*>(value);
}
} // namespace

class TestCommandStamps : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void supersedeAll_retiresEveryCapturedStamp()
    {
        WindowCommandStamps stamps;
        const auto* w1 = fakeWindow(0x10);
        const auto* w2 = fakeWindow(0x20);
        const quint64 s1 = stamps.bump(w1);
        const quint64 s2 = stamps.bump(w2);
        QVERIFY(stamps.isCurrent(w1, s1));
        QVERIFY(stamps.isCurrent(w2, s2));
        stamps.supersedeAll();
        QVERIFY(!stamps.isCurrent(w1, s1));
        QVERIFY(!stamps.isCurrent(w2, s2));
    }

    // An entry scheduled with no live window carries a zero stamp, which is
    // never superseded.
    void supersedeAll_zeroStampStaysCurrent()
    {
        WindowCommandStamps stamps;
        const auto* w1 = fakeWindow(0x10);
        stamps.bump(w1);
        stamps.supersedeAll();
        QVERIFY(stamps.isCurrent(w1, 0));
    }

    void supersedeAll_dropsStaleAcks()
    {
        WindowCommandStamps stamps;
        const auto* w1 = fakeWindow(0x10);
        stamps.staleAcks.insert(w1, WindowCommandStamps::StaleAck{QRect(0, 0, 100, 100), stamps.bump(w1)});
        stamps.supersedeAll();
        QVERIFY(stamps.staleAcks.isEmpty());
    }

    // A command that sets no rect keeps the owed answer current, at its rect
    // (F1115).
    void carryStaleAck_followsTheNewStamp()
    {
        WindowCommandStamps stamps;
        const auto* w1 = fakeWindow(0x10);
        const QRect target(0, 0, 100, 100);
        const quint64 armed = stamps.bump(w1);
        stamps.staleAcks.insert(w1, WindowCommandStamps::StaleAck{target, armed});
        stamps.bump(w1);
        stamps.carryStaleAck(w1, armed);
        QVERIFY(stamps.isCurrent(w1, stamps.staleAcks.value(w1).stamp));
        QCOMPARE(stamps.staleAcks.value(w1).target, target);
    }

    // A command between the arm and the one that sets no rect already voided
    // the owed answer, and the carry must not bring it back (F1131).
    void carryStaleAck_leavesAVoidedAckVoid()
    {
        WindowCommandStamps stamps;
        const auto* w1 = fakeWindow(0x10);
        const quint64 armed = stamps.bump(w1);
        stamps.staleAcks.insert(w1, WindowCommandStamps::StaleAck{QRect(0, 0, 100, 100), armed});
        const quint64 voiding = stamps.bump(w1);
        stamps.bump(w1);
        stamps.carryStaleAck(w1, voiding);
        QVERIFY(!stamps.isCurrent(w1, stamps.staleAcks.value(w1).stamp));
    }

    void carryStaleAck_armsNothing()
    {
        WindowCommandStamps stamps;
        const auto* w1 = fakeWindow(0x10);
        const quint64 previous = stamps.bump(w1);
        stamps.bump(w1);
        stamps.carryStaleAck(w1, previous);
        QVERIFY(stamps.staleAcks.isEmpty());
    }

    // When a shown tab closes, the batch that brings the hidden tab in bumps
    // its stamp when it arrives, and its client acks the activation, which
    // KWin clamps, before the cascade applies the entry. The park the strip
    // commanded still holds, so the counter-assert puts the clamp back (#152).
    void stripCommandHolds_throughAScheduledStripEntry()
    {
        WindowCommandStamps stamps;
        const auto* w1 = fakeWindow(0x10);
        const quint64 park = stamps.bump(w1);
        const quint64 scheduled = stamps.bumpScheduledStripEntry(w1);
        QVERIFY(!stamps.isCurrent(w1, park));
        QVERIFY(stamps.stripCommandHolds(w1, park));
        QVERIFY(stamps.stripCommandHolds(w1, scheduled));
    }

    // Two batches can arrive before the cascade of the first fires. The park
    // holds through both scheduled entries.
    void stripCommandHolds_throughARunOfScheduledEntries()
    {
        WindowCommandStamps stamps;
        const auto* w1 = fakeWindow(0x10);
        const quint64 park = stamps.bump(w1);
        stamps.bumpScheduledStripEntry(w1);
        stamps.bumpScheduledStripEntry(w1);
        QVERIFY(stamps.stripCommandHolds(w1, park));
    }

    // The apply of the scheduled entry is a command of its own: the park no
    // longer holds once it fires.
    void stripCommandHolds_endsWhenTheEntryApplies()
    {
        WindowCommandStamps stamps;
        const auto* w1 = fakeWindow(0x10);
        const quint64 park = stamps.bump(w1);
        stamps.bumpScheduledStripEntry(w1);
        stamps.bump(w1);
        QVERIFY(!stamps.stripCommandHolds(w1, park));
    }

    // A command of another kind after the scheduled entry (a snap or a float
    // before the strip's release lands) owns the window, and a strip entry
    // scheduled after that one does not bring the park back (F71).
    void stripCommandHolds_endsAtACommandOfAnotherKind()
    {
        WindowCommandStamps stamps;
        const auto* w1 = fakeWindow(0x10);
        const quint64 park = stamps.bump(w1);
        stamps.bumpScheduledStripEntry(w1);
        const quint64 snap = stamps.bump(w1);
        QVERIFY(!stamps.stripCommandHolds(w1, park));
        stamps.bumpScheduledStripEntry(w1);
        QVERIFY(!stamps.stripCommandHolds(w1, park));
        QVERIFY(stamps.stripCommandHolds(w1, snap));
    }

    // Only the command that was current when the run of scheduled entries
    // began holds, not an older one.
    void stripCommandHolds_notAnOlderCommand()
    {
        WindowCommandStamps stamps;
        const auto* w1 = fakeWindow(0x10);
        const quint64 older = stamps.bump(w1);
        stamps.bump(w1);
        stamps.bumpScheduledStripEntry(w1);
        QVERIFY(!stamps.stripCommandHolds(w1, older));
    }

    // The counter-assert of an X11 window re-applies its rect and reinstates
    // the stamp read before, which is the scheduled entry's: the hold stays.
    void stripCommandHolds_survivesAReinstate()
    {
        WindowCommandStamps stamps;
        const auto* w1 = fakeWindow(0x10);
        const quint64 park = stamps.bump(w1);
        const quint64 scheduled = stamps.bumpScheduledStripEntry(w1);
        stamps.bump(w1);
        stamps.reinstate(w1, scheduled);
        QVERIFY(stamps.stripCommandHolds(w1, park));
    }

    // Scheduled entries are per window: each window holds its own command,
    // and not the command of another window.
    void stripCommandHolds_perWindow()
    {
        WindowCommandStamps stamps;
        const auto* w1 = fakeWindow(0x10);
        const auto* w2 = fakeWindow(0x20);
        const quint64 park1 = stamps.bump(w1);
        stamps.bumpScheduledStripEntry(w1);
        const quint64 park2 = stamps.bump(w2);
        stamps.bumpScheduledStripEntry(w2);
        QVERIFY(stamps.stripCommandHolds(w1, park1));
        QVERIFY(stamps.stripCommandHolds(w2, park2));
        QVERIFY(!stamps.stripCommandHolds(w1, park2));
        QVERIFY(!stamps.stripCommandHolds(w2, park1));
    }

    // A daemon loss supersedes every command, and a scheduled entry with it.
    void supersedeAll_endsTheHold()
    {
        WindowCommandStamps stamps;
        const auto* w1 = fakeWindow(0x10);
        const quint64 park = stamps.bump(w1);
        stamps.bumpScheduledStripEntry(w1);
        stamps.supersedeAll();
        QVERIFY(!stamps.stripCommandHolds(w1, park));
        QVERIFY(stamps.scheduledStripEntries.isEmpty());
    }

    void forget_dropsTheScheduledEntry()
    {
        WindowCommandStamps stamps;
        const auto* w1 = fakeWindow(0x10);
        stamps.bump(w1);
        stamps.bumpScheduledStripEntry(w1);
        stamps.forget(w1);
        QVERIFY(stamps.scheduledStripEntries.isEmpty());
    }

    void bumpScheduledStripEntry_noWindow()
    {
        WindowCommandStamps stamps;
        QCOMPARE(stamps.bumpScheduledStripEntry(nullptr), quint64(0));
        QVERIFY(stamps.scheduledStripEntries.isEmpty());
    }
};

QTEST_MAIN(TestCommandStamps)
#include "test_command_stamps.moc"
