// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_tiling_state.cpp
 * @brief Unit tests for WindowId utilities and TilingStateHelpers
 *
 * Tests WindowId::extractAppId, WindowId::deriveShortName, and
 * TilingStateHelpers::cleanupClosedWindowState.
 */

#include <QTest>

#include <PhosphorCompositor/TilingState.h>
#include <PhosphorIdentity/WindowId.h>

class TestTilingState : public QObject
{
    Q_OBJECT

private Q_SLOTS:

    // =================================================================
    // WindowId: extractAppId
    // =================================================================

    void testExtractAppId()
    {
        QCOMPARE(::PhosphorIdentity::WindowId::extractAppId(QStringLiteral("firefox|42")), QStringLiteral("firefox"));
        QCOMPARE(::PhosphorIdentity::WindowId::extractAppId(QStringLiteral("firefox")), QStringLiteral("firefox"));
        QCOMPARE(::PhosphorIdentity::WindowId::extractAppId(QString()), QString());
        QCOMPARE(::PhosphorIdentity::WindowId::extractAppId(QStringLiteral("org.kde.dolphin|123")),
                 QStringLiteral("org.kde.dolphin"));
    }

    // =================================================================
    // WindowId: deriveShortName
    // =================================================================

    void testDeriveShortName()
    {
        QCOMPARE(::PhosphorIdentity::WindowId::deriveShortName(QStringLiteral("org.kde.dolphin")),
                 QStringLiteral("dolphin"));
        QCOMPARE(::PhosphorIdentity::WindowId::deriveShortName(QStringLiteral("firefox")), QStringLiteral("firefox"));
        QCOMPARE(::PhosphorIdentity::WindowId::deriveShortName(QString()), QString());
        QCOMPARE(::PhosphorIdentity::WindowId::deriveShortName(QStringLiteral("com.example.app")),
                 QStringLiteral("app"));
    }

    // =================================================================
    // TilingStateHelpers: cleanupClosedWindowState
    // =================================================================

    void testCleanupClosedWindowState()
    {
        const QString windowId = QStringLiteral("testapp|42");
        const QString sibling = QStringLiteral("other|7");
        const QString screenId = QStringLiteral("screen-0");
        const QString staleScreen = QStringLiteral("screen-stale");

        // Set up TilingWindowState maps
        QSet<QString> notifiedWindows;
        notifiedWindows.insert(windowId);

        QHash<QString, QString> notifiedWindowScreens;
        notifiedWindowScreens.insert(windowId, screenId);

        QSet<QString> minimizeFloatedWindows;
        minimizeFloatedWindows.insert(windowId);

        QHash<QString, QRect> tileTargetZones;
        tileTargetZones.insert(windowId, QRect(0, 0, 800, 600));

        QHash<QString, QRect> centeredWaylandZones;
        centeredWaylandZones.insert(windowId, QRect(100, 100, 600, 400));

        QSet<QString> monocleMaximizedWindows;
        monocleMaximizedWindows.insert(windowId);

        QHash<QString, QHash<QString, QRectF>> preTileGeometries;
        preTileGeometries[screenId].insert(windowId, QRectF(0.1, 0.1, 0.5, 0.5));
        // The window crossed screens before closing: its entry in the old
        // screen's bucket goes, and a sibling entry there must survive the
        // sweep.
        preTileGeometries[staleScreen].insert(windowId, QRectF(0.2, 0.2, 0.4, 0.4));
        preTileGeometries[staleScreen].insert(sibling, QRectF(0.3, 0.3, 0.3, 0.3));

        PhosphorCompositor::TilingStateHelpers::TilingWindowState state{
            notifiedWindows,      notifiedWindowScreens,   minimizeFloatedWindows, tileTargetZones,
            centeredWaylandZones, monocleMaximizedWindows, preTileGeometries};

        // Perform cleanup
        PhosphorCompositor::TilingStateHelpers::cleanupClosedWindowState(windowId, state);

        // Verify all maps no longer contain the window
        QVERIFY(!notifiedWindows.contains(windowId));
        QVERIFY(!notifiedWindowScreens.contains(windowId));
        QVERIFY(!minimizeFloatedWindows.contains(windowId));
        QVERIFY(!tileTargetZones.contains(windowId));
        QVERIFY(!centeredWaylandZones.contains(windowId));
        QVERIFY(!monocleMaximizedWindows.contains(windowId));

        // Cross-screen sweep: the window is scrubbed from EVERY bucket, the
        // now-empty owning bucket is erased, the stale bucket survives with
        // only the sibling, and the sibling's entries are untouched.
        QVERIFY(!preTileGeometries.contains(screenId));
        QVERIFY(!preTileGeometries.value(staleScreen).contains(windowId));
        QVERIFY(preTileGeometries.value(staleScreen).contains(sibling));
    }

    // Boundary: cleaning up a window absent from every map must be a pure
    // no-op — a regression that erased whole buckets on a miss would pass
    // the positive-path test above unnoticed.
    void testCleanupUnknownWindow_isNoOp()
    {
        const QString a = QStringLiteral("app|a");
        const QString b = QStringLiteral("app|b");
        QSet<QString> notifiedWindows{a, b};
        QHash<QString, QString> notifiedWindowScreens{{a, QStringLiteral("s1")}, {b, QStringLiteral("s2")}};
        // Every map seeded, so an erase-whole-bucket-on-miss regression is
        // detectable in all seven, not just the two id maps.
        QSet<QString> minimizeFloatedWindows{a};
        QHash<QString, QRect> tileTargetZones{{a, QRect(0, 0, 10, 10)}};
        QHash<QString, QRect> centeredWaylandZones{{b, QRect(1, 1, 5, 5)}};
        QSet<QString> monocleMaximizedWindows{b};
        QHash<QString, QHash<QString, QRectF>> preTileGeometries;
        preTileGeometries[QStringLiteral("s1")].insert(a, QRectF(0.1, 0.1, 0.4, 0.4));
        PhosphorCompositor::TilingStateHelpers::TilingWindowState state{
            notifiedWindows,      notifiedWindowScreens,   minimizeFloatedWindows, tileTargetZones,
            centeredWaylandZones, monocleMaximizedWindows, preTileGeometries};

        PhosphorCompositor::TilingStateHelpers::cleanupClosedWindowState(QStringLiteral("app|unknown"), state);

        QCOMPARE(notifiedWindows.size(), 2);
        QCOMPARE(notifiedWindowScreens.size(), 2);
        QVERIFY(minimizeFloatedWindows.contains(a));
        QVERIFY(tileTargetZones.contains(a));
        QVERIFY(centeredWaylandZones.contains(b));
        QVERIFY(monocleMaximizedWindows.contains(b));
        QVERIFY(preTileGeometries.value(QStringLiteral("s1")).contains(a));
    }

    // =================================================================
    // WindowId: extractAppId leading separator edge case
    // =================================================================

    void testExtractAppIdLeadingSeparator()
    {
        // Leading separator: empty appId prefix, mirroring extractInstanceId's semantics.
        QCOMPARE(::PhosphorIdentity::WindowId::extractAppId(QStringLiteral("|instance")), QString());
    }

    // =================================================================
    // WindowId: deriveShortName trailing dot edge case
    // =================================================================

    void testDeriveShortNameTrailingDot()
    {
        // Trailing dots are stripped before segment extraction so a typo'd
        // reverse-DNS like "org.kde." normalizes to the same short name as
        // "org.kde". A string of nothing-but-dots collapses to empty.
        QCOMPARE(::PhosphorIdentity::WindowId::deriveShortName(QStringLiteral("org.kde.")), QStringLiteral("kde"));
        QCOMPARE(::PhosphorIdentity::WindowId::deriveShortName(QStringLiteral("org.kde...")), QStringLiteral("kde"));
        QCOMPARE(::PhosphorIdentity::WindowId::deriveShortName(QStringLiteral("...")), QString());
    }
};

QTEST_GUILESS_MAIN(TestTilingState)
#include "test_tiling_state.moc"
