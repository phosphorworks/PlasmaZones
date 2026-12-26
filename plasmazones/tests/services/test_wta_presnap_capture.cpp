// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_wta_presnap_capture.cpp
 * @brief The free frame a user snap leaves, recorded through
 *        SnapEngine::recordFreeFrameBeforeUserSnap before the commit puts the
 *        window in a zone: the keyboard sites, the float toggle, snap-all and
 *        the D-Bus moveWindowToZone, for a floating window and for a free one
 *        snap does not hold floating. Also what the end of a minimize does to
 *        a float of the user and to a zone. Plus the helper's own refusals and the
 *        snap intent the snap-all confirmation and a swap record.
 */

#include "wta_convenience_fixture.h"
#include "wta_float_back_fixture.h"
#include "wta_snap_nav_fixture.h"

#include <PhosphorEngine/NavigationContext.h>
#include <PhosphorSnapEngine/IZoneAdjacencyResolver.h>

namespace {
const QRect kFree(300, 200, 640, 480);

/// The entry zone a directional key gives a window in no zone: the first
/// zone for left and up, the last for right and down.
struct EdgeZoneAdjacency : PhosphorSnapEngine::IZoneAdjacencyResolver
{
    QString getAdjacentZone(const QString&, const QString&, const QString&) const override
    {
        return {};
    }
    QString getFirstZoneInDirection(const QString& direction, const QString&) const override
    {
        const bool lowEdge = direction == QLatin1String("left") || direction == QLatin1String("up");
        return lowEdge ? first : last;
    }
    QString first;
    QString last;
};

struct PresnapFixture : FloatBackFixture
{
    PresnapFixture()
    {
        adaptor = new SnapService(snap.get(), wta, &settings, &parent);
        layouts->assignLayout(kLeft, layouts->currentVirtualDesktop(), QString(), layout);
        adjacency.first = zone(0);
        adjacency.last = zone(2);
        snap->setZoneAdjacencyResolver(&adjacency);
    }
    ~PresnapFixture()
    {
        snap->setZoneAdjacencyResolver(nullptr);
        adaptor->clearEngine();
    }
    /// A window of @p appId, registered visible and unmaximized.
    QString registerApp(const QString& instance, const QString& appId)
    {
        PhosphorEngine::WindowMetadata meta;
        meta.appId = appId;
        meta.isMaximized = false;
        meta.isFullscreen = false;
        meta.isMinimized = false;
        registry.upsert(instance, meta);
        const QString windowId = appId + QLatin1Char('|') + instance;
        registry.canonicalizeWindowId(windowId);
        return windowId;
    }
    /// @p windowId snap-floated on the left output, standing at @p frame, with
    /// no float-back on record.
    void floatingAt(const QString& windowId, const QRect& frame)
    {
        snapThenFloat(windowId, kLeft);
        QVERIFY(snap->isFloating(windowId));
        setFrame(windowId, frame);
        wta->service()->clearFreeGeometry(windowId);
    }

    EdgeZoneAdjacency adjacency;
    SnapService* adaptor = nullptr; // parent-owned
};

/// Snap-all needs a QScreen for the batch, which the synthetic outputs above do
/// not carry, so its row runs on the convenience fixture: no ScreenManager, the
/// primary screen.
struct SnapAllRig : WtaConvenienceFixture
{
    SnapAllRig()
    {
        initFixture();
        m_snapEngine->setNavigationStateProvider(m_wta);
        m_layoutManager->assignLayout(m_screenId, m_layoutManager->currentVirtualDesktop(), QString(), m_testLayout);
    }
    ~SnapAllRig()
    {
        m_snapEngine->setNavigationStateProvider(nullptr);
        cleanupFixture();
    }
    using WtaConvenienceFixture::m_screenId;
    using WtaConvenienceFixture::m_snapEngine;
    using WtaConvenienceFixture::m_snapService;
    using WtaConvenienceFixture::m_wta;
    using WtaConvenienceFixture::m_zoneIds;
};
} // namespace

class TestWtaPresnapCapture : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // A daemon-driven snap of a floating window records its live frame and the
    // snap intent before the commit (F91's intent half). Once in a zone, another
    // snap records nothing, even after the window reported the zone it now
    // occupies (F90).
    void moveWindowToZoneRecordsTheFreeFrameOfAFloatingWindow()
    {
        PresnapFixture f;
        const QString w = f.registerWindow(QStringLiteral("free-1"));
        f.floatingAt(w, kFree);

        f.adaptor->moveWindowToZoneOnScreen(w, f.zone(1), kLeft);

        QCOMPARE(f.floatBack(w, kLeft), kFree);
        QVERIFY(f.wta->service()->userSnappedClasses().contains(QStringLiteral("app")));

        f.setFrame(w, f.zoneRect(1, kLeft));
        f.adaptor->moveWindowToZoneOnScreen(w, f.zone(2), kLeft);
        QCOMPARE(f.floatBack(w, kLeft), kFree);
    }

    // The live frame replaces an older float-back on that screen: the snap's
    // sample is the window's newest free spot (F808).
    void aDaemonSnapReplacesAnOlderFloatBack()
    {
        PresnapFixture f;
        const QString w = f.registerWindow(QStringLiteral("f808"));
        f.floatingAt(w, kFree);
        const QRect older(500, 400, 640, 480);
        f.wta->service()->recordFreeGeometry(w, kLeft, older, /*overwrite=*/true);
        QCOMPARE(f.floatBack(w, kLeft), older);

        f.adaptor->moveWindowToZoneOnScreen(w, f.zone(1), kLeft);

        QCOMPARE(f.floatBack(w, kLeft), kFree);
    }

    // Every user unfloat records the frame it leaves, from the calls of the
    // tools as much as from Meta+F, so the next float returns there (F52).
    void userUnfloatsRecordTheFreeFrame_data()
    {
        QTest::addColumn<int>("call");
        QTest::newRow("Snap.toggleFloatForWindow") << 0;
        QTest::newRow("Snap.setWindowFloat") << 1;
        // A tool gives its name, as plasmazonesctl does. The compositor gives none and ends a minimize with this call.
        QTest::newRow("WindowTracking.setWindowFloatingForScreen") << 2;
        QTest::newRow("the engine's setWindowFloat") << 3;
        QTest::newRow("placement.setFloating") << 4;
    }
    void userUnfloatsRecordTheFreeFrame()
    {
        QFETCH(int, call);
        PresnapFixture f;
        const QString w = f.registerWindow(QStringLiteral("unfloat-1"));
        f.floatingAt(w, kFree);
        if (call == 0) {
            f.adaptor->toggleFloatForWindow(w, kLeft);
        } else if (call == 1) {
            f.adaptor->setWindowFloat(w, false);
        } else if (call == 2) {
            f.wta->setWindowFloatingForScreen(w, kLeft, false, QStringLiteral("a tool"));
        } else if (call == 3) {
            f.snap->setWindowFloat(w, false, kLeft);
        } else {
            f.wta->setWindowFloating(w, false, QStringLiteral("a tool"));
        }
        QCOMPARE(f.snap->zoneForWindow(w), f.zone(0));
        QCOMPARE(f.floatBack(w, kLeft), kFree);
    }

    // The window has a zone on desktop 1, and the user floats it on desktop 2.
    // It is minimized on desktop 1 and restored on desktop 2, where the float
    // stays. The effect finds it in the list of floats then, and forgets its
    // record of the minimize.
    void theEndOfAMinimizeKeepsTheFloatOfTheUser()
    {
        SnapNavFixture f;
        const QString w = f.registerWindow(QStringLiteral("minimize-1"));
        f.report(QStringLiteral("minimize-1"), {1, 2}, false);
        f.snap->commitSnap(w, f.zone(1), kLeft);
        f.showDesktop(kLeft, 2);
        f.snapOn(w, {f.zone(0)}, kLeft, 2);
        f.snap->setWindowFloat(w, true, kLeft);
        f.showDesktop(kLeft, 1);
        QCOMPARE(f.snap->zoneForWindow(w), f.zone(1));

        f.report(QStringLiteral("minimize-1"), {1, 2}, true);
        f.wta->setWindowFloatingForScreen(w, kLeft, true);
        QVERIFY(f.wta->isWindowFloating(w));
        QVERIFY(!f.wta->getFloatingWindows().contains(w));

        f.showDesktop(kLeft, 2);
        f.report(QStringLiteral("minimize-1"), {1, 2}, false);
        f.wta->setWindowFloatingForScreen(w, kLeft, false);
        QVERIFY(f.wta->isWindowFloating(w));
        QVERIFY(f.snap->zoneForWindow(w).isEmpty());
        QVERIFY(f.wta->getFloatingWindows().contains(w));

        f.showDesktop(kLeft, 1);
        QCOMPARE(f.snap->zoneForWindow(w), f.zone(1));
    }

    // The calls of the effect for a snapped window that is minimized, goes to
    // desktop 2 with another layout, and is restored there. It takes the zone
    // with the same number in that layout.
    void aWindowThatChangesDesktopWhileMinimizedKeepsItsZone_data()
    {
        QTest::addColumn<bool>("isShownFirst");
        QTest::newRow("moved to the desktop in view") << true;
        QTest::newRow("moved to a hidden desktop") << false;
    }
    void aWindowThatChangesDesktopWhileMinimizedKeepsItsZone()
    {
        QFETCH(bool, isShownFirst);
        SnapNavFixture f;
        PhosphorZones::Layout* const other = createTestLayout(3, f.layouts);
        f.layouts->addLayout(other);
        f.layouts->assignLayout(kLeft, 1, QString(), f.layout);
        f.layouts->assignLayout(kLeft, 2, QString(), other);
        const QString w = f.registerWindow(QStringLiteral("carry-1"));
        f.report(QStringLiteral("carry-1"), {1}, false);
        f.snap->commitSnap(w, f.zone(1), kLeft);
        QCOMPARE(f.snap->zoneForWindow(w), f.zone(1));

        f.report(QStringLiteral("carry-1"), {1}, true);
        f.wta->setWindowFloatingForScreen(w, kLeft, true);
        QVERIFY(f.snap->isFloating(w));
        QVERIFY(!f.wta->getFloatingWindows().contains(w));

        if (isShownFirst) {
            f.showDesktop(kLeft, 2);
        }
        f.report(QStringLiteral("carry-1"), {2}, true);
        PhosphorEngine::DesktopSpan span;
        span.known = true;
        span.desktops = {2};
        f.snap->reconcileWindowMemberships(w, [&span](const QString&) {
            return span;
        });
        f.showDesktop(kLeft, 2);
        f.report(QStringLiteral("carry-1"), {2}, false);
        f.wta->setWindowFloatingForScreen(w, kLeft, false);

        QVERIFY(!f.snap->isFloating(w));
        QCOMPARE(f.snap->zoneForWindow(w), other->zones().at(1)->id().toString());
        QVERIFY(!f.wta->service()->isSuspensionFloat(w));
    }

    // A window in no zone that snap does not hold floating (a screen change
    // unsnapped it) stands on a free frame too (F78).
    void aFreeWindowThatIsNotFloatingRecordsItsFrame()
    {
        PresnapFixture f;
        const QString w = f.registerWindow(QStringLiteral("f78"));
        f.snap->commitSnap(w, f.zone(0), kLeft);
        f.wta->service()->unassignWindow(w);
        QVERIFY(f.snap->zoneForWindow(w).isEmpty());
        QVERIFY(!f.snap->isFloating(w));
        f.setFrame(w, kFree);

        f.adaptor->moveWindowToZoneOnScreen(w, f.zone(1), kLeft);

        QCOMPARE(f.floatBack(w, kLeft), kFree);
    }

    // A window snap does not track at all records its frame under the screen
    // the snap lands on (F91).
    void moveWindowToZoneOfAnUntrackedWindowRecordsItsFrame()
    {
        PresnapFixture f;
        const QString w = f.registerWindow(QStringLiteral("f91"));
        QVERIFY(f.snap->screenForTrackedWindow(w).isEmpty());
        f.setFrame(w, kFree);

        f.adaptor->moveWindowToZone(w, f.zone(1));

        QCOMPARE(f.snap->zoneForWindow(w), f.zone(1));
        QCOMPARE(f.floatBack(w, kLeft), kFree);
    }

    // Snap-all records each candidate's frame while the shadow still holds it:
    // the effect applies the zones only after the reply (F238).
    void snapAllRecordsEachCandidatesFreeFrame()
    {
        SnapAllRig rig;
        const QString w = QStringLiteral("app|f238");
        rig.m_snapEngine->commitSnap(w, rig.m_zoneIds[0], rig.m_screenId);
        rig.m_snapEngine->setWindowFloat(w, true);
        QVERIFY(rig.m_snapEngine->isFloating(w));
        rig.m_wta->service()->clearFreeGeometry(w);
        rig.m_wta->setFrameGeometry(w, kFree.x(), kFree.y(), kFree.width(), kFree.height());

        const PhosphorProtocol::SnapAllResultList results =
            rig.m_snapService->calculateSnapAllWindows({w}, rig.m_screenId);

        QCOMPARE(results.size(), 1);
        const auto rec = rig.m_wta->service()->placementStore().peekExact(w);
        QVERIFY(rec.has_value());
        QCOMPARE(rec->freeGeometryByScreen.value(rig.m_screenId), kFree);
    }

    // The snap-all confirmation and a swap are user snaps, so they record the
    // snap intent like every shortcut does (F197).
    void snapAllAndSwapRecordTheSnapIntent()
    {
        PresnapFixture f;
        const QString batched = f.registerApp(QStringLiteral("f197-batch"), QStringLiteral("batchapp"));
        PhosphorProtocol::SnapConfirmationEntry entry;
        entry.windowId = batched;
        entry.zoneId = f.zone(1);
        entry.screenId = kLeft;
        entry.isRestore = false;
        f.adaptor->windowsSnappedBatch({entry});
        QCOMPARE(f.snap->zoneForWindow(batched), f.zone(1));
        QVERIFY(f.wta->service()->userSnappedClasses().contains(QStringLiteral("batchapp")));

        const QString first = f.registerApp(QStringLiteral("f197-a"), QStringLiteral("firstapp"));
        const QString second = f.registerApp(QStringLiteral("f197-b"), QStringLiteral("secondapp"));
        f.snap->commitSnap(first, f.zone(0), kLeft);
        f.snap->commitSnap(second, f.zone(2), kLeft);
        QVERIFY(!f.wta->service()->userSnappedClasses().contains(QStringLiteral("firstapp")));

        f.adaptor->swapWindowsById(first, second);

        QCOMPARE(f.snap->zoneForWindow(first), f.zone(2));
        QVERIFY(f.wta->service()->userSnappedClasses().contains(QStringLiteral("firstapp")));
        QVERIFY(f.wta->service()->userSnappedClasses().contains(QStringLiteral("secondapp")));
    }

    // The float toggle samples through the helper: a second toggle that lands
    // before the floated window's frame report (the shadow still on its zone)
    // keeps the float-back it floated to (F178).
    void secondFloatToggleInsideTheFlushKeepsTheFloatBack()
    {
        PresnapFixture f;
        const QString w = f.registerWindow(QStringLiteral("f178"));
        f.floatingAt(w, kFree);
        f.adaptor->moveWindowToZoneOnScreen(w, f.zone(1), kLeft);
        f.setFrame(w, f.zoneRect(1, kLeft));
        QCOMPARE(f.floatBack(w, kLeft), kFree);
        const PhosphorEngine::NavigationContext ctx{w, kLeft};

        f.snap->toggleFocusedFloat(ctx);
        QVERIFY(f.snap->isFloating(w));
        f.snap->toggleFocusedFloat(ctx);

        QVERIFY(!f.snap->isFloating(w));
        QCOMPARE(f.floatBack(w, kLeft), kFree);
    }

    // The helper's sampling refusals (F45): a maximized window's frame is the
    // output, and a frame on another output is not a spot on this one.
    void helperRefusesAMaximizedWindow()
    {
        PresnapFixture f;
        const QString w = f.registerWindow(QStringLiteral("f45-max"));
        f.floatingAt(w, kFree);
        f.registerWindow(QStringLiteral("f45-max"), true);

        f.snap->recordFreeFrameBeforeUserSnap(w, kLeft);

        QVERIFY(!f.floatBack(w, kLeft).isValid());
    }

    // The frame is filed under the screen it is on, whatever screen the caller
    // passes (F23); a frame from another monitor is never filed under this one.
    void helperFilesTheFrameUnderTheScreenItIsOn()
    {
        PresnapFixture f;
        const QString w = f.registerWindow(QStringLiteral("f45-off"));
        const QRect onRight = kFree.translated(kRightRect.x(), 0);
        f.floatingAt(w, onRight);

        f.snap->recordFreeFrameBeforeUserSnap(w, kLeft);

        QCOMPARE(f.floatBack(w, kRight), onRight);
        QVERIFY(!f.floatBack(w, kLeft).isValid());
    }

    // A bus snap of a window that moved to another monitor with no screen
    // report (snap still tracks it on the first) records the frame it leaves
    // under the monitor it is on (F23).
    void aCrossScreenBusSnapRecordsTheFrameItLeaves()
    {
        PresnapFixture f;
        const QString w = f.registerWindow(QStringLiteral("f23-cross"));
        const QRect onRight = kFree.translated(kRightRect.x(), 0);
        f.floatingAt(w, onRight);
        QCOMPARE(f.snap->screenForTrackedWindow(w), kLeft);

        f.adaptor->moveWindowToZoneOnScreen(w, f.zone(1), kLeft);

        QCOMPARE(f.floatBack(w, kRight), onRight);
    }

    // Each keyboard snap records the free frame it leaves (F45).
    void keyboardSnapsRecordTheFreeFrame_data()
    {
        QTest::addColumn<QString>("site");
        QTest::newRow("move") << QStringLiteral("move");
        QTest::newRow("span") << QStringLiteral("span");
        QTest::newRow("position") << QStringLiteral("position");
        QTest::newRow("push") << QStringLiteral("push");
    }
    void keyboardSnapsRecordTheFreeFrame()
    {
        QFETCH(QString, site);
        PresnapFixture f;
        const QString w = f.registerWindow(QStringLiteral("f45-key"));
        f.floatingAt(w, kFree);
        const PhosphorEngine::NavigationContext ctx{w, kLeft};

        if (site == QLatin1String("move")) {
            f.snap->moveFocusedInDirection(QStringLiteral("left"), ctx);
        } else if (site == QLatin1String("span")) {
            f.snap->spanFocusedInDirection(QStringLiteral("right"), ctx);
        } else if (site == QLatin1String("position")) {
            f.snap->moveFocusedToPosition(2, ctx);
        } else {
            f.snap->pushFocusedToEmptyZone(ctx);
        }

        QVERIFY2(!f.snap->zoneForWindow(w).isEmpty(), "the snap must land, or the row proves nothing");
        QCOMPARE(f.floatBack(w, kLeft), kFree);
    }
};

QTEST_MAIN(TestWtaPresnapCapture)
#include "test_wta_presnap_capture.moc"
