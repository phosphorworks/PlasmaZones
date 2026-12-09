// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// The selection half of TilingHandler::retireStripScopedState
// (kwin-effect/tilinghandler/stripretire.h, phosphor-works-archive/workspace#26): the
// recorded screen answers first, tiled membership only for a window with no
// recorded screen, and the full-repaint fallback.

#include <QTest>

#include "tilinghandler/stripretire.h"

using namespace PlasmaZones;

namespace {

/// Stands in for ScrollVisualPlacement: the selection never reads the value.
struct Placement
{
    int x = 0;
};

/// Stand in for ScrollCommandedRect and ScrollOfferedColumn.
struct Commanded
{
    int w = 0;
};
struct Offered
{
    int w = 0;
};

const QString Screen = QStringLiteral("DP-1");
const QString Other = QStringLiteral("DP-2");

void tile(PlacementRecord& record, const QString& windowId, const QString& screenId)
{
    record.write({windowId, PlacementMode::Tiled, PlacementEdges::Write::Mark, screenId});
}

} // namespace

class TestStripRetire : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void recordedScreenMatchingIsRetired()
    {
        QHash<QString, Placement> delta{{QStringLiteral("a"), {1}}, {QStringLiteral("b"), {2}}};
        const QHash<QString, QString> recorded{{QStringLiteral("a"), Screen}, {QStringLiteral("b"), Other}};
        PlacementRecord placement;
        QVERIFY(StripRetire::retireRelocations(delta, recorded, placement, Screen));
        QVERIFY(!delta.contains(QStringLiteral("a")));
        QVERIFY(delta.contains(QStringLiteral("b")));
    }

    // The fallback is NOT ORed in: a window recorded on another screen keeps
    // its relocation even when a stale placement record still names this screen.
    void recordedScreenWinsOverAStaleRecord()
    {
        QHash<QString, Placement> delta{{QStringLiteral("a"), {1}}};
        const QHash<QString, QString> recorded{{QStringLiteral("a"), Other}};
        PlacementRecord placement;
        tile(placement, QStringLiteral("a"), Screen);
        QVERIFY(!StripRetire::retireRelocations(delta, recorded, placement, Screen));
        QVERIFY(delta.contains(QStringLiteral("a")));
    }

    // A window with no recorded screen is decided by tiled membership, the
    // demoted or rolled-back window the second term exists for.
    void noRecordedScreenFallsBackToTiledMembership()
    {
        QHash<QString, Placement> delta{{QStringLiteral("a"), {1}}, {QStringLiteral("b"), {2}}};
        PlacementRecord placement;
        tile(placement, QStringLiteral("a"), Screen);
        tile(placement, QStringLiteral("b"), Other);
        QVERIFY(StripRetire::retireRelocations(delta, {}, placement, Screen));
        QVERIFY(!delta.contains(QStringLiteral("a")));
        QVERIFY(delta.contains(QStringLiteral("b")));
    }

    // A strip change retires paint state and keeps the client negotiation.
    // Retiring the commanded rect disarms the counter-assert against a client
    // that refuses its geometry, and retiring the offered column re-offers a
    // size the client already answered, which is resize churn on each switch.
    void stripChangeKeepsTheClientNegotiation()
    {
        QHash<QString, Placement> delta{{QStringLiteral("a"), {1}}, {QStringLiteral("b"), {2}}};
        QHash<QString, Commanded> commanded{{QStringLiteral("a"), {10}}, {QStringLiteral("b"), {20}}};
        QHash<QString, Offered> offered{{QStringLiteral("a"), {100}}, {QStringLiteral("b"), {200}}};
        const QHash<QString, QString> recorded{{QStringLiteral("a"), Screen}, {QStringLiteral("b"), Other}};
        PlacementRecord placement;

        QVERIFY(StripRetire::retireForStripChange(
            StripRetire::WindowStripMaps<Placement, Commanded, Offered>{delta, commanded, offered}, recorded, placement,
            Screen));
        QVERIFY(!delta.contains(QStringLiteral("a")));
        QVERIFY(delta.contains(QStringLiteral("b")));
        QCOMPARE(commanded.value(QStringLiteral("a")).w, 10);
        QCOMPARE(commanded.value(QStringLiteral("b")).w, 20);
        QCOMPARE(offered.value(QStringLiteral("a")).w, 100);
        QCOMPARE(offered.value(QStringLiteral("b")).w, 200);
    }

    void nothingToRetireAnswersFalse()
    {
        QHash<QString, Placement> delta;
        PlacementRecord placement;
        QVERIFY(!StripRetire::retireRelocations(delta, {}, placement, Screen));
    }

    // A full repaint only when relocations went and no strip motion did: the
    // motion's own drop repaints its output.
    void fullRepaintTable()
    {
        QVERIFY(StripRetire::needsFullRepaint(/*stripMotionDropped=*/false, /*relocationDropped=*/true));
        QVERIFY(!StripRetire::needsFullRepaint(true, true));
        QVERIFY(!StripRetire::needsFullRepaint(false, false));
        QVERIFY(!StripRetire::needsFullRepaint(true, false));
    }
};

QTEST_GUILESS_MAIN(TestStripRetire)
#include "test_strip_retire.moc"
