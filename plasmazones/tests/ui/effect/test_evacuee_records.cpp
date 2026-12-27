// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QTest>
#include "handlers/evacueerecords.h"

using namespace PlasmaZones::EvacueeRecords;

/**
 * @brief The state of a window that the effect sends with the departure of its
 *        output. The daemon compares it to find out if the user touched the
 *        window while the output was away.
 */
class TestEvacueeRecords : public QObject
{
    Q_OBJECT

    static void settle(Records& records)
    {
        noteReported(records);
        classify(records);
    }

    static WindowSnapshot moved(int count, const QString& uuid = QStringLiteral("a"))
    {
        return {.outputUuid = uuid,
                .screenId = QStringLiteral("screen"),
                .frame = QRect(count, 0, 800, 600),
                .moveResizeCount = count};
    }

private Q_SLOTS:
    /// The output comes back and the window stays elsewhere. The user moves it back, and the output goes away again.
    void secondDepartureSetsTheState()
    {
        const QString uuid = QStringLiteral("a");
        Records records;
        recordDeparture(records, moved(0));
        QVERIFY(!records.value(uuid).classified);
        records[uuid].sentAsS0 = true;
        settle(records);
        noteOutputAdded(records, uuid);
        settle(records);
        recordDeparture(records, moved(1));
        QCOMPARE(records.value(uuid).state, moved(1));
        QVERIFY(!records.value(uuid).classified);
        // The daemon knows the uuid from the first report.
        QVERIFY(records.value(uuid).sentAsS0);
    }

    /// KWin adds the output and drops it again before a settle.
    void departureBeforeTheSettleKeepsTheState()
    {
        Records records;
        recordDeparture(records, moved(0));
        settle(records);
        noteOutputAdded(records, QStringLiteral("a"));
        recordDeparture(records, moved(1));
        QCOMPARE(records.value(QStringLiteral("a")).state, moved(0));
    }

    /// The output goes away, comes back and goes away again before the reply to an older report.
    void lateReplyKeepsTheState()
    {
        Records records;
        noteReported(records);
        recordDeparture(records, moved(0));
        noteOutputAdded(records, QStringLiteral("a"));
        classify(records);
        recordDeparture(records, moved(1));
        QCOMPARE(records.value(QStringLiteral("a")).state, moved(0));
    }

    /// The window waits for two outputs. A row has the state for the one that it just left, also when the window is now
    /// on the other one.
    void rowHasTheOutputThatTheWindowLeft()
    {
        const QString a = QStringLiteral("a");
        const QString c = QStringLiteral("c");
        const QString other = QStringLiteral("other");
        Records records;
        recordDeparture(records, moved(0, c));
        settle(records);
        QCOMPARE(recordForRow(records, {}, other)->state, moved(0, c));
        recordDeparture(records, moved(1, a));
        QCOMPARE(recordForRow(records, {}, other)->state, moved(1, a));
        QCOMPARE(recordForRow(records, {}, c)->state, moved(0, c));
        QCOMPARE(recordForRow(records, a, c)->state, moved(1, a));
        QCOMPARE(recordForRow({}, a, c), nullptr);
    }
};

QTEST_GUILESS_MAIN(TestEvacueeRecords)
#include "test_evacuee_records.moc"
