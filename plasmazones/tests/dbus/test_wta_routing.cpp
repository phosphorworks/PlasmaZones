// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_wta_routing.cpp
 * @brief Unit tests for the WindowTracker open routing
 *        (RouteToWorkspace, RouteToScreen and RouteToDesktop, routed once per
 *        open), the workspace move verb, the per-output desktops report,
 *        guardedHandoff refusal recovery, cross-mode move gating and the
 *        snap-to-empty-zone hoist. Split from test_wta_convenience.cpp (shared
 *        fixture: wta_convenience_fixture.h).
 */

#include "wta_convenience_fixture.h"
#include "helpers/AutotileTestHelpers.h"
#include "helpers/StubPlacementEngine.h"
#include <PhosphorEngineRules/ActionParams.h>
#include <PhosphorEngineRules/ActionSlots.h>
#include <PhosphorEngineRules/ActionTypes.h>
#include <PhosphorEngineRuntime/TilingService.h>
#include <PhosphorEngineRuntime/WindowLifecycleRelay.h>

#include <PhosphorEngine/DesktopRemap.h>
#include <PhosphorEngine/EngineTypes.h>
#include <PhosphorEngine/OwnWorkspaceHoldLookup.h>
#include <PhosphorPlacement/SnapStateResolver.h>
#include <PhosphorSnapEngine/IZoneAdjacencyResolver.h>
#include <PhosphorProtocol/WindowTypes.h>
#include <PhosphorScrollEngine/ScrollEngine.h>
#include <PhosphorTileEngine/AutotileEngine.h>
#include <PhosphorWorkspaces/VirtualDesktopManager.h>

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QScopeGuard>

namespace {
/// The snap open path the pending-sweep slots drive: two monitors side by
/// side, a local adaptor with a real SnapEngine and SnapService, a window of
/// "sweepapp" on DP-1 at a known frame, and a bare RouteToScreen rule (no
/// SnapToZone) sending that app to DP-2. Members are destroyed in reverse
/// declaration order, after the destructor body detaches what the adaptor
/// borrows.
struct RouteToDp2Rig
{
    RouteToDp2Rig(PhosphorZones::LayoutRegistry* layouts, StubZoneDetectorConvenience* detector,
                  StubSettingsConvenience* settings, const QString& instance)
        : windowId(QStringLiteral("sweepapp|") + instance)
    {
        fake.addScreen(QStringLiteral("DP-1"), QRect(0, 0, 1920, 1080), QStringLiteral("DP-1"));
        fake.addScreen(QStringLiteral("DP-2"), QRect(1920, 0, 1920, 1080), QStringLiteral("DP-2"));
        screenMgr = std::make_unique<PhosphorScreens::ScreenManager>(
            PhosphorScreens::ScreenManagerConfig{.physicalScreenSource = &fake, .useGeometrySensors = false});
        screenMgr->start();
        wta = new WindowTracker(layouts, detector, screenMgr.get(), settings, nullptr, nullptr, &parent);
        snap = std::make_unique<SnapEngine>(layouts, wta->service(), detector, nullptr, nullptr);
        snap->setEngineSettings(settings);
        wta->service()->setSnapState(snap->snapState());
        wta->service()->setSnapEngine(snap.get());
        wta->setEngines(snap.get(), nullptr, nullptr);
        snapAdaptor = new SnapService(snap.get(), wta, settings, &parent);
        wta->setWindowRegistry(&registry);
        wta->setWindowMetadata(instance, QStringLiteral("sweepapp"), QString(), QString(), QString(), 0, 0, QString(),
                               0, QVariantMap());

        using namespace PhosphorRules;
        using namespace PhosphorEngineRules;
        Rule rule;
        rule.id = QUuid::createUuid();
        rule.enabled = true;
        rule.match = MatchExpression::makeLeaf(Field::AppId, Operator::AppIdMatches, QStringLiteral("sweepapp"));
        RuleAction route;
        route.type = QString(ActionType::RouteToScreen);
        route.params.insert(QString(ActionParam::TargetScreenId), QStringLiteral("DP-2"));
        rule.actions = {route};
        store = std::make_unique<PhosphorRules::RuleStore>(ConfigDefaults::rulesFilePath(), nullptr);
        ruleAdded = store->addRule(rule);
        wta->setRuleStore(store.get());

        wta->setFrameGeometry(windowId, 100, 100, 800, 600);
        geomSpy = std::make_unique<QSignalSpy>(wta, &WindowTracker::applyGeometryRequested);
    }
    ~RouteToDp2Rig()
    {
        snapAdaptor->clearEngine();
        wta->setRuleStore(nullptr);
        wta->setWindowRegistry(nullptr);
        wta->setEngines(nullptr, nullptr, nullptr);
        wta->service()->setSnapEngine(nullptr);
        wta->service()->setSnapState(nullptr);
    }

    /// The effect's resolveWindowRestore for the window on DP-1, for @p reason.
    void resolve(PhosphorEngine::RestoreReason reason)
    {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
        bool shouldSnap = false;
        snapAdaptor->resolveWindowRestore(windowId, QStringLiteral("DP-1"), false, static_cast<int>(reason), x, y,
                                          width, height, shouldSnap);
    }
    /// How many placements so far sent the window to DP-2.
    qsizetype routedToDp2() const
    {
        return std::count_if(geomSpy->cbegin(), geomSpy->cend(), [](const QList<QVariant>& call) {
            return call.at(6).toString() == QStringLiteral("DP-2");
        });
    }

    const QString windowId;
    PhosphorScreens::FakePhysicalScreenSource fake;
    std::unique_ptr<PhosphorScreens::ScreenManager> screenMgr;
    PhosphorEngine::WindowRegistry registry;
    std::unique_ptr<PhosphorRules::RuleStore> store;
    QObject parent;
    WindowTracker* wta = nullptr; // parent-owned
    std::unique_ptr<SnapEngine> snap;
    SnapService* snapAdaptor = nullptr; // parent-owned
    std::unique_ptr<QSignalSpy> geomSpy;
    bool ruleAdded = false;
};
} // namespace

class TestWtaRouting : public QObject, protected WtaConvenienceFixture
{
    Q_OBJECT

private Q_SLOTS:
    void init()
    {
        initFixture();
    }
    void cleanup()
    {
        cleanupFixture();
    }

    // ── Focus relay: windowActivated arms the snap layer-focus memory ──
    void testWindowActivated_armsSnapLayerFocusMemory()
    {
        // windowActivated is the PRODUCTION entry point for
        // SnapEngine::windowFocused (snap is deliberately not in the
        // TilingService lifecycle vector), so this pins the wiring the
        // engine-level switch suites bypass by calling windowFocused
        // directly — the layer-switch candidate memories are dead in a live
        // session if this relay is dropped.
        const QString windowId = QStringLiteral("app|w1");
        const QString screen = QStringLiteral("DP-1");
        SnapState* state = m_snapEngine->stateForWindowOnScreen(windowId, screen);
        state->assignWindowToZone(windowId, QStringLiteral("zone-1"), screen, 1);
        QVERIFY(state->lastSnappedFocus().isEmpty());

        m_wta->windowActivated(windowId, screen);
        QCOMPARE(state->lastSnappedFocus(), windowId);
    }

    // ── Open routing: RouteToScreen / RouteToDesktop rules (RouteToWorkspace below) ──
    void testApplyOpenRoutingForTiling_routesToAutotileScreenAndDesktop()
    {
        // DP-2 is an AUTOTILE screen; DP-1 (the spawn screen) stays snapping (the
        // registry default).
        PhosphorZones::AssignmentEntry autotile;
        autotile.mode = PhosphorZones::AssignmentEntry::Autotile;
        autotile.tilingAlgorithm = QStringLiteral("dwindle");
        m_layoutManager->setAssignmentEntryDirect(QStringLiteral("DP-2"), 0, QString(), autotile);

        // Register the opening window's metadata so the rule query resolves its appId.
        auto* registry = new PhosphorEngine::WindowRegistry(m_parent);
        m_wta->setWindowRegistry(registry);
        m_wta->setWindowMetadata(QStringLiteral("inst1"), QStringLiteral("routeapp"), QString(), QString(), QString(),
                                 0, 0, QString(), 0, QVariantMap());

        // Rule: route "routeapp" onto DP-2 and onto virtual desktop 2.
        using namespace PhosphorRules;
        using namespace PhosphorEngineRules;
        Rule rule;
        rule.id = QUuid::createUuid();
        rule.enabled = true;
        rule.match = MatchExpression::makeLeaf(Field::AppId, Operator::AppIdMatches, QStringLiteral("routeapp"));
        RuleAction route;
        route.type = QString(ActionType::RouteToScreen);
        route.params.insert(QString(ActionParam::TargetScreenId), QStringLiteral("DP-2"));
        RuleAction desk;
        desk.type = QString(ActionType::RouteToDesktop);
        desk.params.insert(QString(ActionParam::TargetDesktop), 2);
        rule.actions = {route, desk};

        RuleStore store(ConfigDefaults::rulesFilePath(), nullptr); // stack object: no QObject parent
        QVERIFY(store.addRule(rule));
        m_wta->setRuleStore(&store);
        // Detach on every exit, including a mid-test QVERIFY abort: the stack
        // store is destroyed before the adaptor that borrows it.
        const auto teardown = qScopeGuard([this] {
            m_wta->setRuleStore(nullptr);
            m_wta->setWindowRegistry(nullptr);
        });

        QSignalSpy outputSpy(m_wta, &WindowTracker::windowOutputMoveExpected);
        QSignalSpy desktopSpy(m_wta, &WindowTracker::windowWorkspaceMoveRequested);

        const QString routed =
            m_wta->applyOpenRoutingForTiling(QStringLiteral("routeapp|inst1"), QStringLiteral("DP-1"));

        // Redirected to the autotile target, with both the output- and desktop-move
        // signals emitted for the compositor to act on.
        QCOMPARE(routed, QStringLiteral("DP-2"));
        QCOMPARE(outputSpy.count(), 1);
        QCOMPARE(outputSpy.at(0).at(1).toString(), QStringLiteral("DP-2"));
        QCOMPARE(desktopSpy.count(), 1);
        QCOMPARE(desktopSpy.at(0).at(2).toInt(), 2);
    }

    void testRestorePolicy_scopedExclusionDoesNotCancelLowerPriorityRule()
    {
        // Consumer-level guard for the WTA evaluator's terminal-action scope
        // ({Exclude, ExcludePlacement}, set in ensureRuleEvaluator): a
        // higher-priority decoration-only opt-out must NOT stop the walk
        // before a lower-priority RestorePosition rule resolves. Deleting the
        // setTerminalActionScope call from ensureRuleEvaluator leaves every
        // primitive-level scope test green while this one fails — the
        // exclusion would terminate the walk and the global default (forced
        // FALSE below) would come back instead of the rule's TRUE.
        auto* registry = new PhosphorEngine::WindowRegistry(m_parent);
        m_wta->setWindowRegistry(registry);
        m_wta->setWindowMetadata(QStringLiteral("inst9"), QStringLiteral("deskflow"), QString(), QString(), QString(),
                                 0, 0, QString(), 0, QVariantMap());
        m_settings->setSnappingRestoreFloatedWindowsOnLogin(false);

        using namespace PhosphorRules;
        using namespace PhosphorEngineRules;
        Rule decoRule;
        decoRule.id = QUuid::createUuid();
        decoRule.enabled = true;
        decoRule.priority = 500;
        decoRule.match = MatchExpression::makeLeaf(Field::AppId, Operator::AppIdMatches, QStringLiteral("deskflow"));
        RuleAction decoAction;
        decoAction.type = QString(ActionType::ExcludeDecorations);
        decoRule.actions = {decoAction};

        Rule restoreRule;
        restoreRule.id = QUuid::createUuid();
        restoreRule.enabled = true;
        restoreRule.priority = 100;
        restoreRule.match = MatchExpression::makeLeaf(Field::AppId, Operator::AppIdMatches, QStringLiteral("deskflow"));
        RuleAction restoreAction;
        restoreAction.type = QString(ActionType::RestorePosition);
        restoreAction.params.insert(QString(ActionParam::Value), true);
        restoreRule.actions = {restoreAction};

        RuleStore store(ConfigDefaults::rulesFilePath(), nullptr); // stack object: no QObject parent
        QVERIFY(store.addRule(decoRule));
        QVERIFY(store.addRule(restoreRule));
        m_wta->setRuleStore(&store);
        // Detach on every exit, including a mid-test QVERIFY abort: the stack
        // store is destroyed before the adaptor that borrows it.
        const auto teardown = qScopeGuard([this] {
            m_wta->setRuleStore(nullptr);
            m_wta->setWindowRegistry(nullptr);
            m_settings->setSnappingRestoreFloatedWindowsOnLogin(true);
        });

        QVERIFY(m_wta->shouldRestoreFloatedPosition(QStringLiteral("deskflow|inst9"),
                                                    PhosphorZones::AssignmentEntry::Mode::Snapping));
    }

    // ── Size restore: the reopen size arm follows the position gate ──
    void testSizeRestoreRelay_respectsTheRestorePositionGate()
    {
        // The size arm of the reopen restore is gated by the same policy as
        // the float MOVE. With the per-engine setting off and no
        // RestorePosition rule matching, the engine's sizeRestoreRequested
        // must not reach the effect; a closed window otherwise reopens resized
        // to its remembered size while the setting the user turned off looks
        // like it does nothing.
        QSignalSpy geomSpy(m_wta, &WindowTracker::applyGeometryRequested);
        m_settings->setSnappingRestoreFloatedWindowsOnLogin(false);
        const auto restore = qScopeGuard([this] {
            m_settings->setSnappingRestoreFloatedWindowsOnLogin(true);
        });

        Q_EMIT m_snapEngine->sizeRestoreRequested(QStringLiteral("sizegate|w1"), QSize(880, 640), m_screenId);
        QCOMPARE(geomSpy.count(), 0);

        // With it back on, the same emit lands as a size-only apply.
        m_settings->setSnappingRestoreFloatedWindowsOnLogin(true);
        Q_EMIT m_snapEngine->sizeRestoreRequested(QStringLiteral("sizegate|w2"), QSize(880, 640), m_screenId);
        QCOMPARE(geomSpy.count(), 1);
        const auto args = geomSpy.takeFirst();
        QCOMPARE(args.at(0).toString(), QStringLiteral("sizegate|w2"));
        QVERIFY(args.at(7).toBool());
        QCOMPARE(QSize(args.at(3).toInt(), args.at(4).toInt()), QSize(880, 640));
    }

    void testApplyOpenRoutingForTiling_acceptsScrollingTarget()
    {
        // DP-2 is a SCROLLING screen: org.phosphor_works.Placement.Tiling serves both
        // tiling-family engines, so a RouteToScreen rule targeting a
        // scrolling monitor must redirect exactly like an autotile target.
        PhosphorZones::AssignmentEntry scrolling;
        scrolling.mode = PhosphorZones::AssignmentEntry::Scrolling;
        m_layoutManager->setAssignmentEntryDirect(QStringLiteral("DP-2"), 0, QString(), scrolling);

        auto* registry = new PhosphorEngine::WindowRegistry(m_parent);
        m_wta->setWindowRegistry(registry);
        m_wta->setWindowMetadata(QStringLiteral("inst3"), QStringLiteral("scrollroute"), QString(), QString(),
                                 QString(), 0, 0, QString(), 0, QVariantMap());

        using namespace PhosphorRules;
        using namespace PhosphorEngineRules;
        Rule rule;
        rule.id = QUuid::createUuid();
        rule.enabled = true;
        rule.match = MatchExpression::makeLeaf(Field::AppId, Operator::AppIdMatches, QStringLiteral("scrollroute"));
        RuleAction route;
        route.type = QString(ActionType::RouteToScreen);
        route.params.insert(QString(ActionParam::TargetScreenId), QStringLiteral("DP-2"));
        rule.actions = {route};

        RuleStore store(ConfigDefaults::rulesFilePath(), nullptr); // stack object: no QObject parent
        QVERIFY(store.addRule(rule));
        m_wta->setRuleStore(&store);
        // Detach on every exit, including a mid-test QVERIFY abort: the stack
        // store is destroyed before the adaptor that borrows it.
        const auto teardown = qScopeGuard([this] {
            m_wta->setRuleStore(nullptr);
            m_wta->setWindowRegistry(nullptr);
        });

        QSignalSpy outputSpy(m_wta, &WindowTracker::windowOutputMoveExpected);

        const QString routed =
            m_wta->applyOpenRoutingForTiling(QStringLiteral("scrollroute|inst3"), QStringLiteral("DP-1"));

        QCOMPARE(routed, QStringLiteral("DP-2"));
        QCOMPARE(outputSpy.count(), 1);
        QCOMPARE(outputSpy.at(0).at(1).toString(), QStringLiteral("DP-2"));
    }

    void testApplyOpenRoutingForTiling_declinesSnapModeTarget()
    {
        // DP-2 stays SNAPPING (registry default): autotile must NOT redirect onto a
        // snap-mode monitor (the snap placement path owns those), but RouteToDesktop
        // is engine-neutral and still fires.
        auto* registry = new PhosphorEngine::WindowRegistry(m_parent);
        m_wta->setWindowRegistry(registry);
        m_wta->setWindowMetadata(QStringLiteral("inst2"), QStringLiteral("snaproute"), QString(), QString(), QString(),
                                 0, 0, QString(), 0, QVariantMap());

        using namespace PhosphorRules;
        using namespace PhosphorEngineRules;
        Rule rule;
        rule.id = QUuid::createUuid();
        rule.enabled = true;
        rule.match = MatchExpression::makeLeaf(Field::AppId, Operator::AppIdMatches, QStringLiteral("snaproute"));
        RuleAction route;
        route.type = QString(ActionType::RouteToScreen);
        route.params.insert(QString(ActionParam::TargetScreenId), QStringLiteral("DP-2"));
        RuleAction desk;
        desk.type = QString(ActionType::RouteToDesktop);
        desk.params.insert(QString(ActionParam::TargetDesktop), 3);
        rule.actions = {route, desk};

        RuleStore store(ConfigDefaults::rulesFilePath(), nullptr); // stack object: no QObject parent
        QVERIFY(store.addRule(rule));
        m_wta->setRuleStore(&store);
        // Detach on every exit, including a mid-test QVERIFY abort: the stack
        // store is destroyed before the adaptor that borrows it.
        const auto teardown = qScopeGuard([this] {
            m_wta->setRuleStore(nullptr);
            m_wta->setWindowRegistry(nullptr);
        });

        QSignalSpy outputSpy(m_wta, &WindowTracker::windowOutputMoveExpected);
        QSignalSpy desktopSpy(m_wta, &WindowTracker::windowWorkspaceMoveRequested);

        const QString routed =
            m_wta->applyOpenRoutingForTiling(QStringLiteral("snaproute|inst2"), QStringLiteral("DP-1"));

        QVERIFY2(routed.isEmpty(), "a snap-mode RouteToScreen target must not be an autotile redirect");
        QCOMPARE(outputSpy.count(), 0);
        QCOMPARE(desktopSpy.count(), 1); // desktop routing is engine-neutral
        QCOMPARE(desktopSpy.at(0).at(2).toInt(), 3);
    }

    // The snap open path's RouteToDesktop emit (applyOpenDesktopRouting, called from
    // SnapService::resolveWindowRestore) emits windowWorkspaceMoveRequested when a
    // matched rule pins a desktop, and stays silent otherwise.
    void testApplyOpenDesktopRouting_emitsDesktopMoveForMatch()
    {
        auto* registry = new PhosphorEngine::WindowRegistry(m_parent);
        m_wta->setWindowRegistry(registry);
        m_wta->setWindowMetadata(QStringLiteral("inst3"), QStringLiteral("deskapp"), QString(), QString(), QString(), 0,
                                 0, QString(), 0, QVariantMap());

        using namespace PhosphorRules;
        using namespace PhosphorEngineRules;
        Rule rule;
        rule.id = QUuid::createUuid();
        rule.enabled = true;
        rule.match = MatchExpression::makeLeaf(Field::AppId, Operator::AppIdMatches, QStringLiteral("deskapp"));
        RuleAction desk;
        desk.type = QString(ActionType::RouteToDesktop);
        desk.params.insert(QString(ActionParam::TargetDesktop), 4);
        rule.actions = {desk};

        RuleStore store(ConfigDefaults::rulesFilePath(), nullptr); // stack object: no QObject parent
        QVERIFY(store.addRule(rule));
        m_wta->setRuleStore(&store);
        // Detach on every exit, including a mid-test QVERIFY abort: the stack
        // store is destroyed before the adaptor that borrows it.
        const auto teardown = qScopeGuard([this] {
            m_wta->setRuleStore(nullptr);
            m_wta->setWindowRegistry(nullptr);
        });

        QSignalSpy desktopSpy(m_wta, &WindowTracker::windowWorkspaceMoveRequested);
        // The RETURN is asserted as well as the signal. No production caller
        // reads it today, so these tests are what holds the "reports a match"
        // half of the contract; asserting only the spy would leave it untested.
        QVERIFY2(m_wta->applyOpenDesktopRouting(QStringLiteral("deskapp|inst3"), QStringLiteral("DP-1")),
                 "a matched RouteToDesktop must report the match to its caller");
        QCOMPARE(desktopSpy.count(), 1);
        QCOMPARE(desktopSpy.at(0).at(2).toInt(), 4);

        // A window with no matching rule emits nothing and reports no match.
        m_wta->setWindowMetadata(QStringLiteral("inst4"), QStringLiteral("nomatch"), QString(), QString(), QString(), 0,
                                 0, QString(), 0, QVariantMap());
        QSignalSpy quietSpy(m_wta, &WindowTracker::windowWorkspaceMoveRequested);
        QVERIFY(!m_wta->applyOpenDesktopRouting(QStringLiteral("nomatch|inst4"), QStringLiteral("DP-1")));
        QCOMPARE(quietSpy.count(), 0);
    }

    // The snap open path runs RouteToDesktop for a FIRST placement only. An
    // Open and a PendingSweep (a window that opened before the daemon was
    // ready) route; the unminimize re-drive, the daemon-restart sweep, the
    // desktop-arrival continuation and the desktop re-apply act on a window
    // that is already where it belongs, and re-routing it would yank it back
    // on every re-announce. Each reason drives its OWN window: routing runs
    // once per open, so a second reason on the same window would read zero
    // whether or not the first-placement gate held.
    void testResolveWindowRestore_routesToDesktopOnFirstPlacementOnly()
    {
        auto* registry = new PhosphorEngine::WindowRegistry(m_parent);
        m_wta->setWindowRegistry(registry);

        using namespace PhosphorRules;
        using namespace PhosphorEngineRules;
        Rule rule;
        rule.id = QUuid::createUuid();
        rule.enabled = true;
        rule.match = MatchExpression::makeLeaf(Field::AppId, Operator::AppIdMatches, QStringLiteral("deskapp"));
        RuleAction desk;
        desk.type = QString(ActionType::RouteToDesktop);
        desk.params.insert(QString(ActionParam::TargetDesktop), 3);
        rule.actions = {desk};

        RuleStore store(ConfigDefaults::rulesFilePath(), nullptr);
        QVERIFY(store.addRule(rule));
        m_wta->setRuleStore(&store);
        const auto teardown = qScopeGuard([this] {
            m_wta->setRuleStore(nullptr);
            m_wta->setWindowRegistry(nullptr);
        });

        using PhosphorEngine::RestoreReason;
        const auto drive = [this](RestoreReason reason, const QString& instance) {
            m_wta->setWindowMetadata(instance, QStringLiteral("deskapp"), QString(), QString(), QString(), 0, 0,
                                     QString(), 0, QVariantMap());
            QSignalSpy desktopSpy(m_wta, &WindowTracker::windowWorkspaceMoveRequested);
            int x = 0;
            int y = 0;
            int w = 0;
            int h = 0;
            bool shouldSnap = false;
            m_snapService->resolveWindowRestore(QStringLiteral("deskapp|") + instance, QStringLiteral("DP-1"), false,
                                                static_cast<int>(reason), x, y, w, h, shouldSnap);
            return desktopSpy.count();
        };
        QCOMPARE(drive(RestoreReason::Open, QStringLiteral("open")), 1);
        QCOMPARE(drive(RestoreReason::PendingSweep, QStringLiteral("sweep")), 1);
        QCOMPARE(drive(RestoreReason::Unminimize, QStringLiteral("unminimize")), 0);
        // A daemon-ready sweep of a window that no engine placed is that
        // window's first placement: it opened before the daemon was ready
        // (#1315).
        QCOMPARE(drive(RestoreReason::DaemonRestartSweep, QStringLiteral("restart")), 1);
        QCOMPARE(drive(RestoreReason::DesktopArrival, QStringLiteral("arrival")), 0);
        QCOMPARE(drive(RestoreReason::DesktopReapply, QStringLiteral("reapply")), 0);

        // The latch: the same window's pending sweep after its open is the
        // same open, so it moves nothing. Closing the window drops the latch,
        // and a reused window id routes again on its next open.
        QCOMPARE(drive(RestoreReason::PendingSweep, QStringLiteral("open")), 0);
        m_wta->windowClosed(QStringLiteral("deskapp|open"), QStringLiteral("DP-1"));
        QCOMPARE(drive(RestoreReason::Open, QStringLiteral("open")), 1);

        // A real daemon restart: the window was placed before, so its record
        // carries an engine slot, and the sweep does not route it again.
        PhosphorEngine::WindowPlacement placed;
        placed.windowId = QStringLiteral("deskapp|placed");
        placed.appId = QStringLiteral("deskapp");
        placed.screenId = QStringLiteral("DP-1");
        PhosphorEngine::EngineSlot floatingSlot;
        floatingSlot.state = QString(PhosphorEngine::WindowPlacement::stateFloating());
        placed.engines.insert(QString(PhosphorEngine::WindowPlacement::snapEngineId()), floatingSlot);
        QVERIFY(m_wta->service()->placementStore().record(placed));
        QCOMPARE(drive(RestoreReason::DaemonRestartSweep, QStringLiteral("placed")), 0);

        // The geometry-only record that every open writes carries no engine
        // slot, and does not count as a placement.
        PhosphorEngine::WindowPlacement stub;
        stub.windowId = QStringLiteral("deskapp|stub");
        stub.appId = QStringLiteral("deskapp");
        stub.screenId = QStringLiteral("DP-1");
        stub.freeGeometryByScreen.insert(QStringLiteral("DP-1"), QRect(100, 100, 800, 600));
        QVERIFY(m_wta->service()->placementStore().record(stub));
        QCOMPARE(drive(RestoreReason::DaemonRestartSweep, QStringLiteral("stub")), 1);
    }

    // The reopen contract on the snap channel: a record that tiles the app on
    // ANOTHER output is not a reason to move the opening window, nor to hand
    // it to that output's tiling engine. The window opens on its own snap
    // screen, falls to the snap float default there, and still inherits the
    // free size of a closed sibling recorded on that screen (#1106). Every
    // record in the bucket is left as it was.
    void testRecordTiledOnAnotherOutput_doesNotMoveTheOpeningWindow()
    {
        using PhosphorEngine::WindowPlacement;
        const QString appId = QStringLiteral("reopenapp");
        const QString opener = QStringLiteral("reopenapp|second");

        auto* registry = new PhosphorEngine::WindowRegistry(m_parent);
        m_wta->setWindowRegistry(registry);
        m_wta->setWindowMetadata(QStringLiteral("second"), appId, QString(), QString(), QString(), 0, 0, QString(), 0,
                                 QVariantMap());
        int routedOpens = 0;
        m_wta->setRoutedOpenDispatcher([&routedOpens](const PhosphorProtocol::WindowOpenedEntry&) {
            ++routedOpens;
        });
        const auto teardown = qScopeGuard([this] {
            m_wta->setRoutedOpenDispatcher({});
            m_wta->setWindowRegistry(nullptr);
        });

        PhosphorZones::AssignmentEntry autotile;
        autotile.mode = PhosphorZones::AssignmentEntry::Autotile;
        autotile.tilingAlgorithm = QStringLiteral("dwindle");
        m_layoutManager->setAssignmentEntryDirect(QStringLiteral("DP-2"), 0, QString(), autotile);

        PhosphorEngine::WindowPlacementStore& store = m_wta->service()->placementStore();
        WindowPlacement tiledElsewhere;
        tiledElsewhere.windowId = QStringLiteral("reopenapp|old");
        tiledElsewhere.appId = appId;
        tiledElsewhere.screenId = QStringLiteral("DP-2");
        PhosphorEngine::EngineSlot tiledSlot;
        tiledSlot.state = QString(WindowPlacement::stateTiled());
        tiledElsewhere.engines.insert(QString(WindowPlacement::autotileEngineId()), tiledSlot);
        QVERIFY(store.record(tiledElsewhere));
        const QRect siblingFree(80, 60, 910, 620);
        WindowPlacement closedSibling;
        closedSibling.windowId = QStringLiteral("reopenapp|closed");
        closedSibling.appId = appId;
        closedSibling.screenId = m_screenId;
        closedSibling.freeGeometryByScreen.insert(m_screenId, siblingFree);
        QVERIFY(store.record(closedSibling));
        WindowPlacement snappedElsewhere;
        snappedElsewhere.windowId = QStringLiteral("reopenapp|snapped");
        snappedElsewhere.appId = appId;
        snappedElsewhere.screenId = QStringLiteral("DP-2");
        PhosphorEngine::EngineSlot snapSlot;
        snapSlot.state = QString(WindowPlacement::stateSnapped());
        snapSlot.zoneIds = {m_zoneIds[0]};
        snappedElsewhere.engines.insert(QString(WindowPlacement::snapEngineId()), snapSlot);
        QVERIFY(store.record(snappedElsewhere));
        const WindowPlacement tiledBefore = *store.peekExact(tiledElsewhere.windowId);
        const WindowPlacement snappedBefore = *store.peekExact(snappedElsewhere.windowId);

        QSignalSpy sizeSpy(m_snapEngine, &PhosphorEngine::PlacementEngineBase::sizeRestoreRequested);
        QSignalSpy geomSpy(m_wta, &WindowTracker::applyGeometryRequested);
        QSignalSpy outputMoveSpy(m_wta, &WindowTracker::windowOutputMoveExpected);
        int x = 0;
        int y = 0;
        int w = 0;
        int h = 0;
        bool shouldSnap = false;
        m_snapService->resolveWindowRestore(
            opener, m_screenId, false, static_cast<int>(PhosphorEngine::RestoreReason::Open), x, y, w, h, shouldSnap);

        QVERIFY(!shouldSnap);
        QVERIFY2(m_snapEngine->isFloating(opener), "the opening screen's snap float default places the window");
        QCOMPARE(sizeSpy.count(), 1);
        const QList<QVariant> args = sizeSpy.takeFirst();
        QCOMPARE(args.at(0).toString(), opener);
        QCOMPARE(args.at(1).toSize(), siblingFree.size());
        for (const QList<QVariant>& call : std::as_const(geomSpy)) {
            QVERIFY2(call.at(6).toString() != QStringLiteral("DP-2"),
                     "the window must not be sent to the other output");
        }
        QCOMPARE(outputMoveSpy.count(), 0);
        QCOMPARE(routedOpens, 0);
        const auto tiledAfter = store.peekExact(tiledElsewhere.windowId);
        const auto snappedAfter = store.peekExact(snappedElsewhere.windowId);
        QVERIFY(tiledAfter.has_value());
        QVERIFY(snappedAfter.has_value());
        QVERIFY2(tiledAfter->sameContentAs(tiledBefore), "the tiled record is left as it was");
        QVERIFY2(snappedAfter->sameContentAs(snappedBefore), "the snapped record is left as it was");
    }

    void testEmitOpenRouting_matchedButUnusableDesktopStillReportsAMatch()
    {
        // A matched RouteToDesktop owns this window's desktop whether or not its
        // target is usable, so both open channels must suppress the remembered
        // desktop either way. Reporting no-match here would let the rule and the
        // recorded desktop fight over one window on one open.
        //
        // Stored rules cannot produce such a target — the descriptor validator
        // rejects it on both routes into the store — so the slot is filled
        // DIRECTLY here. That is the in-process producer the guard exists for,
        // and it is why this branch is testable even though it is unreachable
        // from a rules.json.
        PhosphorRules::RuleAction desk;
        desk.type = QString(PhosphorEngineRules::ActionType::RouteToDesktop);
        desk.params.insert(QString(PhosphorEngineRules::ActionParam::TargetDesktop), 0);

        PhosphorRules::ResolvedActions resolved;
        QVERIFY(resolved.fillSlot(QString(PhosphorEngineRules::ActionSlot::RouteDesktop), desk));

        QSignalSpy desktopSpy(m_wta, &WindowTracker::windowWorkspaceMoveRequested);
        QVERIFY2(m_wta->emitOpenRoutingIfMatched(resolved, QStringLiteral("deskapp|inst")),
                 "a matched rule with an unusable target still owns this window's desktop");
        QCOMPARE(desktopSpy.count(), 0);
    }

    void testEmitOpenRouting_noRouteSlotReportsNoMatch()
    {
        // The complementary half: an empty verdict must report no match, or
        // every window would have its remembered desktop suppressed.
        PhosphorRules::ResolvedActions resolved;
        QSignalSpy desktopSpy(m_wta, &WindowTracker::windowWorkspaceMoveRequested);
        QVERIFY(!m_wta->emitOpenRoutingIfMatched(resolved, QStringLiteral("deskapp|inst")));
        QCOMPARE(desktopSpy.count(), 0);
    }

    void testApplyOpenDesktopRouting_reportsNoMatchWithoutARuleStore()
    {
        // The defensive guard. false is the "no rule named a desktop" answer, so
        // an inverted sense would have every window look rule-routed.
        auto* registry = new PhosphorEngine::WindowRegistry(m_parent);
        m_wta->setWindowRegistry(registry);
        m_wta->setWindowMetadata(QStringLiteral("inst10"), QStringLiteral("deskapp"), QString(), QString(), QString(),
                                 0, 0, QString(), 0, QVariantMap());
        const auto teardown = qScopeGuard([this] {
            m_wta->setWindowRegistry(nullptr);
        });

        QSignalSpy desktopSpy(m_wta, &WindowTracker::windowWorkspaceMoveRequested);
        QVERIFY(!m_wta->applyOpenDesktopRouting(QStringLiteral("deskapp|inst10"), QStringLiteral("DP-1")));
        QCOMPARE(desktopSpy.count(), 0);
    }

    // The wire clamp, asserted directly. Its consumers are the reason gates in
    // SnapService::resolveWindowRestore (sibling borrowing and placement
    // rules), so a garbled value reading as anything but Open
    // would silently skip a genuine restore. Every named reason must survive the
    // round trip, and everything else must land on Open rather than on whichever
    // enumerator happens to sit at that ordinal.
    void testClampRestoreReasonFromWire_unknownValuesReadAsOpen()
    {
        using PhosphorEngine::RestoreReason;
        QCOMPARE(PhosphorEngine::clampRestoreReasonFromWire(static_cast<int>(RestoreReason::Open)),
                 RestoreReason::Open);
        QCOMPARE(PhosphorEngine::clampRestoreReasonFromWire(static_cast<int>(RestoreReason::Unminimize)),
                 RestoreReason::Unminimize);
        QCOMPARE(PhosphorEngine::clampRestoreReasonFromWire(static_cast<int>(RestoreReason::PendingSweep)),
                 RestoreReason::PendingSweep);
        QCOMPARE(PhosphorEngine::clampRestoreReasonFromWire(static_cast<int>(RestoreReason::DesktopArrival)),
                 RestoreReason::DesktopArrival);
        QCOMPARE(PhosphorEngine::clampRestoreReasonFromWire(static_cast<int>(RestoreReason::DaemonRestartSweep)),
                 RestoreReason::DaemonRestartSweep);
        QCOMPARE(PhosphorEngine::clampRestoreReasonFromWire(static_cast<int>(RestoreReason::DesktopReapply)),
                 RestoreReason::DesktopReapply);

        QCOMPARE(PhosphorEngine::clampRestoreReasonFromWire(9999), RestoreReason::Open);
        QCOMPARE(PhosphorEngine::clampRestoreReasonFromWire(-1), RestoreReason::Open);
    }

    // A BARE RouteToScreen rule (no SnapToZone) must move the opening window to the
    // target monitor on the snap open path: applyOpenScreenRouting translates the
    // window's frame onto the target screen's available area and emits the
    // output-move marker plus a FREE applyGeometryRequested (empty zone id). A local
    // WTA wired to a deterministic two-screen ScreenManager is used because the
    // shared fixture has a null ScreenManager.
    void testApplyOpenScreenRouting_movesBareRouteToTargetMonitor()
    {
        PhosphorScreens::FakePhysicalScreenSource fake;
        fake.addScreen(QStringLiteral("DP-1"), QRect(0, 0, 1920, 1080), QStringLiteral("DP-1"));
        fake.addScreen(QStringLiteral("DP-2"), QRect(1920, 0, 1920, 1080), QStringLiteral("DP-2"));
        PhosphorScreens::ScreenManager screenMgr(
            PhosphorScreens::ScreenManagerConfig{.physicalScreenSource = &fake, .useGeometrySensors = false});
        screenMgr.start();

        QObject parent;
        auto* wta =
            new WindowTracker(m_layoutManager, m_zoneDetector, &screenMgr, m_settings, nullptr, nullptr, &parent);
        // Owned here and declared after the parent, so it goes before the
        // adaptor whose service it was built on, as in cleanupFixture.
        const auto snap =
            std::make_unique<SnapEngine>(m_layoutManager, wta->service(), m_zoneDetector, nullptr, nullptr);
        wta->service()->setSnapState(snap->snapState());
        wta->service()->setSnapEngine(snap.get());
        wta->setEngines(snap.get(), nullptr, nullptr);

        auto* registry = new PhosphorEngine::WindowRegistry(&parent);
        wta->setWindowRegistry(registry);
        wta->setWindowMetadata(QStringLiteral("inst1"), QStringLiteral("routeapp"), QString(), QString(), QString(), 0,
                               0, QString(), 0, QVariantMap());

        using namespace PhosphorRules;
        using namespace PhosphorEngineRules;
        Rule rule;
        rule.id = QUuid::createUuid();
        rule.enabled = true;
        rule.match = MatchExpression::makeLeaf(Field::AppId, Operator::AppIdMatches, QStringLiteral("routeapp"));
        RuleAction route;
        route.type = QString(ActionType::RouteToScreen);
        route.params.insert(QString(ActionParam::TargetScreenId), QStringLiteral("DP-2"));
        rule.actions = {route}; // bare RouteToScreen, NO SnapToZone
        RuleStore store(ConfigDefaults::rulesFilePath(), &parent);
        QVERIFY(store.addRule(rule));
        wta->setRuleStore(&store);
        // Detach on every exit, including a mid-test QVERIFY abort: the stack
        // store is destroyed before the adaptor that borrows it.
        const auto teardown = qScopeGuard([wta] {
            wta->setRuleStore(nullptr);
            wta->setWindowRegistry(nullptr);
            wta->service()->setSnapEngine(nullptr);
            wta->service()->setSnapState(nullptr);
        });

        // Window opened on DP-1 at a known frame.
        const QString w = QStringLiteral("routeapp|inst1");
        wta->setFrameGeometry(w, 100, 100, 800, 600);

        QSignalSpy outputSpy(wta, &WindowTracker::windowOutputMoveExpected);
        QSignalSpy geomSpy(wta, &WindowTracker::applyGeometryRequested);

        QVERIFY2(wta->applyOpenScreenRouting(w, QStringLiteral("DP-1")),
                 "a matched bare route must report the directive as matched");

        // Output-move marker for DP-2.
        QCOMPARE(outputSpy.count(), 1);
        QCOMPARE(outputSpy.at(0).at(1).toString(), QStringLiteral("DP-2"));
        // Free placement on DP-2: applyGeometryRequested(windowId, x, y, w, h, zoneId, screenId, sizeOnly).
        QCOMPARE(geomSpy.count(), 1);
        const auto args = geomSpy.at(0);
        QCOMPARE(args.at(0).toString(), w);
        QVERIFY2(args.at(5).toString().isEmpty(), "a bare route must be a free placement (empty zone id)");
        QCOMPARE(args.at(6).toString(), QStringLiteral("DP-2"));
        const int x = args.at(1).toInt();
        QVERIFY2(x >= 1920 && x < 3840, "the window must land within DP-2's geometry");
    }

    // A pending sweep that re-drives a window whose open was already routed
    // is not its first placement (C31). The open took the bare RouteToScreen
    // to DP-2; the window is still reported on DP-1 (the move was refused or
    // the user put it back), and the sweep must not send it to DP-2 again.
    void testPendingSweepAfterARoutedOpenRoutesNothing()
    {
        RouteToDp2Rig rig(m_layoutManager, m_zoneDetector, m_settings, QStringLiteral("sweep1"));
        // The snap open path refuses until the panel geometry is in.
        QTRY_VERIFY(rig.screenMgr->isPanelGeometryReady());
        QVERIFY(rig.ruleAdded);

        rig.resolve(PhosphorEngine::RestoreReason::Open);
        QCOMPARE(rig.routedToDp2(), 1);
        QVERIFY(rig.wta->hasSnapOpenPlacement(rig.windowId));

        rig.resolve(PhosphorEngine::RestoreReason::PendingSweep);
        QCOMPARE(rig.routedToDp2(), 1);
    }

    // The tiling channel latches the open's routing verdict too, and an open
    // queued before the daemon was ready can reach it first (the panel-ready
    // flush) while the snap channel's open resolve was refused by the
    // readiness gate. The pending sweep that follows is then still the
    // window's first snap placement, and it alone applies a RouteToScreen
    // onto a snapping monitor: the tiling channel leaves that target to the
    // snap path (C60).
    void testPendingSweepAfterATilingLatchedOpenStillRoutes()
    {
        RouteToDp2Rig rig(m_layoutManager, m_zoneDetector, m_settings, QStringLiteral("sweep2"));
        QTRY_VERIFY(rig.screenMgr->isPanelGeometryReady());
        QVERIFY(rig.ruleAdded);

        // The tiling channel's routing pass runs first and latches the
        // verdict. DP-2 runs snapping, so it redirects nothing and moves
        // nothing.
        QVERIFY(rig.wta->applyOpenRoutingForTiling(rig.windowId, QStringLiteral("DP-1")).isEmpty());
        QCOMPARE(rig.routedToDp2(), 0);
        QVERIFY(!rig.wta->hasSnapOpenPlacement(rig.windowId));

        rig.resolve(PhosphorEngine::RestoreReason::PendingSweep);
        QCOMPARE(rig.routedToDp2(), 1);
        QVERIFY(rig.wta->hasSnapOpenPlacement(rig.windowId));
    }

    // A screen unplugged since the last announce stamped it decides nothing
    // when the desktop list is renumbered (C64). Its stamp named a desktop
    // the removal below takes away, which reads as a screen owed an announce
    // for the desktop it was showing; no output shows anything there, and
    // the announce would void every live output's in-flight applies.
    void testRenumberIgnoresTheStampOfAnUnpluggedScreen()
    {
        PhosphorScreens::FakePhysicalScreenSource fake;
        fake.addScreen(QStringLiteral("DP-1"), QRect(0, 0, 1920, 1080), QStringLiteral("DP-1"));
        fake.addScreen(QStringLiteral("DP-2"), QRect(1920, 0, 1920, 1080), QStringLiteral("DP-2"));
        PhosphorScreens::ScreenManager screenMgr(
            PhosphorScreens::ScreenManagerConfig{.physicalScreenSource = &fake, .useGeometrySensors = false});
        screenMgr.start();
        PhosphorWorkspaces::VirtualDesktopManager vdm{nullptr};
        vdm.updateScreenDesktop(QStringLiteral("DP-1"), 3);
        vdm.updateScreenDesktop(QStringLiteral("DP-2"), 2);

        QObject parent;
        auto* wta = new WindowTracker(m_layoutManager, m_zoneDetector, &screenMgr, m_settings, &vdm, nullptr, &parent);
        auto* scroll = new PhosphorScrollEngine::ScrollEngine(nullptr, nullptr, &parent);
        auto* tiling = new TilingService(&screenMgr, &parent);
        tiling->setLifecycleEngines(QVector<PhosphorEngine::IPlacementEngine*>{scroll});
        tiling->setWindowTrackingAdaptor(wta);
        const auto teardown = qScopeGuard([tiling] {
            tiling->clearEngine();
            tiling->setWindowTrackingAdaptor(nullptr);
        });
        QSignalSpy spy(tiling, &TilingService::managedScreensChanged);

        // A set change stamps both screens, so only a removed desktop a
        // screen was showing can owe the effect anything after it.
        tiling->notifyEngineScreensChanged(false);
        QCoreApplication::processEvents();
        QCOMPARE(spy.count(), 1);
        const QVariantMap stamps = spy.at(0).at(2).toMap();
        QCOMPARE(stamps.value(QStringLiteral("DP-1")).toInt(), 3);
        QCOMPARE(stamps.value(QStringLiteral("DP-2")).toInt(), 2);

        fake.removeScreen(QStringLiteral("DP-2"));
        QVERIFY(!screenMgr.effectiveScreenIds().contains(QStringLiteral("DP-2")));

        // Desktop 2 of four goes: DP-2's stamp is the only one it removes.
        tiling->reannounceAfterRenumber(PhosphorEngine::DesktopRemap::removal(2, 4));
        QCoreApplication::processEvents();
        QCOMPARE(spy.count(), 1);
    }

    // The open path may have asked the effect for a free SIZE moments ago,
    // inside this very resolve, and the frame shadow cannot know yet. The
    // route must translate the RESTORED size onto the target monitor.
    //
    // The case that matters is shadow-EMPTY: the snap handler seeds the
    // shadow only on an Open, so a pending sweep or a desktop arrival reaches
    // the route with nothing there, the registry metadata supplies the rect,
    // and that metadata still carries the un-restored managed size. Applying
    // the pending size only when the shadow was already populated left those
    // drivers routing the very size the restore had just replaced.
    void testApplyOpenScreenRouting_pendingFreeSizeWinsOverMetadata()
    {
        PhosphorScreens::FakePhysicalScreenSource fake;
        fake.addScreen(QStringLiteral("DP-1"), QRect(0, 0, 1920, 1080), QStringLiteral("DP-1"));
        fake.addScreen(QStringLiteral("DP-2"), QRect(1920, 0, 1920, 1080), QStringLiteral("DP-2"));
        PhosphorScreens::ScreenManager screenMgr(
            PhosphorScreens::ScreenManagerConfig{.physicalScreenSource = &fake, .useGeometrySensors = false});
        screenMgr.start();

        QObject parent;
        auto* wta =
            new WindowTracker(m_layoutManager, m_zoneDetector, &screenMgr, m_settings, nullptr, nullptr, &parent);
        // Owned here and declared after the parent, so it goes before the
        // adaptor whose service it was built on, as in cleanupFixture.
        const auto snap =
            std::make_unique<SnapEngine>(m_layoutManager, wta->service(), m_zoneDetector, nullptr, nullptr);
        wta->service()->setSnapState(snap->snapState());
        wta->service()->setSnapEngine(snap.get());
        wta->setEngines(snap.get(), nullptr, nullptr);

        auto* registry = new PhosphorEngine::WindowRegistry(&parent);
        wta->setWindowRegistry(registry);
        // Metadata carries the ZONE-sized frame the app opened at — the size
        // the free-size restore exists to undo. It reaches the registry
        // through the extended map, the same way the effect pushes it.
        namespace MetaKey = PhosphorProtocol::Service::WindowMetadataKey;
        QVariantMap frame;
        frame.insert(QString(MetaKey::PositionX), 100);
        frame.insert(QString(MetaKey::PositionY), 100);
        frame.insert(QString(MetaKey::Width), 960);
        frame.insert(QString(MetaKey::Height), 1040);
        wta->setWindowMetadata(QStringLiteral("inst7"), QStringLiteral("sizeapp"), QString(), QString(), QString(), 0,
                               0, QString(), 0, frame);

        using namespace PhosphorRules;
        using namespace PhosphorEngineRules;
        Rule rule;
        rule.id = QUuid::createUuid();
        rule.enabled = true;
        rule.match = MatchExpression::makeLeaf(Field::AppId, Operator::AppIdMatches, QStringLiteral("sizeapp"));
        RuleAction route;
        route.type = QString(ActionType::RouteToScreen);
        route.params.insert(QString(ActionParam::TargetScreenId), QStringLiteral("DP-2"));
        rule.actions = {route};
        RuleStore store(ConfigDefaults::rulesFilePath(), &parent);
        QVERIFY(store.addRule(rule));
        wta->setRuleStore(&store);
        const auto teardown = qScopeGuard([wta] {
            wta->setRuleStore(nullptr);
            wta->setWindowRegistry(nullptr);
            wta->service()->setSnapEngine(nullptr);
            wta->service()->setSnapState(nullptr);
        });

        // No setFrameGeometry: this is the driver that pushes no seed. The
        // engine's size restore lands through the ordinary relay first.
        const QString w = QStringLiteral("sizeapp|inst7");
        const QSize restored(880, 640);
        Q_EMIT snap->sizeRestoreRequested(w, restored, QStringLiteral("DP-1"));

        QSignalSpy geomSpy(wta, &WindowTracker::applyGeometryRequested);
        QVERIFY(wta->applyOpenScreenRouting(w, QStringLiteral("DP-1")));

        // The relay's own size-only apply, then the route's free placement.
        QVERIFY(geomSpy.count() >= 1);
        const auto args = geomSpy.last();
        QCOMPARE(args.at(0).toString(), w);
        QCOMPARE(args.at(6).toString(), QStringLiteral("DP-2"));
        QVERIFY2(!args.at(7).toBool(), "the route's own apply is a full placement, not size-only");
        QCOMPARE(QSize(args.at(3).toInt(), args.at(4).toInt()), restored);
    }

    // pruneStaleWindows is the backstop for a window that died without a close
    // signal, and it must reach the two open-path pending maps as well: their
    // normal clears are the next frame report and windowClosed, neither of
    // which arrives for such a window. Driven through the observable the maps
    // feed, the open route's size translation. The last leg pins the first of
    // those normal clears: a frame report supersedes a pending rect.
    void testPruneStaleWindows_dropsThePendingOpenMaps()
    {
        PhosphorScreens::FakePhysicalScreenSource fake;
        fake.addScreen(QStringLiteral("DP-1"), QRect(0, 0, 1920, 1080), QStringLiteral("DP-1"));
        fake.addScreen(QStringLiteral("DP-2"), QRect(1920, 0, 1920, 1080), QStringLiteral("DP-2"));
        PhosphorScreens::ScreenManager screenMgr(
            PhosphorScreens::ScreenManagerConfig{.physicalScreenSource = &fake, .useGeometrySensors = false});
        screenMgr.start();

        QObject parent;
        auto* wta =
            new WindowTracker(m_layoutManager, m_zoneDetector, &screenMgr, m_settings, nullptr, nullptr, &parent);
        // Owned here and declared after the parent, so it goes before the
        // adaptor whose service it was built on, as in cleanupFixture.
        const auto snap =
            std::make_unique<SnapEngine>(m_layoutManager, wta->service(), m_zoneDetector, nullptr, nullptr);
        wta->service()->setSnapState(snap->snapState());
        wta->service()->setSnapEngine(snap.get());
        wta->setEngines(snap.get(), nullptr, nullptr);

        auto* registry = new PhosphorEngine::WindowRegistry(&parent);
        wta->setWindowRegistry(registry);
        namespace MetaKey = PhosphorProtocol::Service::WindowMetadataKey;
        QVariantMap frame;
        frame.insert(QString(MetaKey::PositionX), 100);
        frame.insert(QString(MetaKey::PositionY), 100);
        frame.insert(QString(MetaKey::Width), 960);
        frame.insert(QString(MetaKey::Height), 1040);
        wta->setWindowMetadata(QStringLiteral("inst8"), QStringLiteral("pruneapp"), QString(), QString(), QString(), 0,
                               0, QString(), 0, frame);

        using namespace PhosphorRules;
        using namespace PhosphorEngineRules;
        Rule rule;
        rule.id = QUuid::createUuid();
        rule.enabled = true;
        rule.match = MatchExpression::makeLeaf(Field::AppId, Operator::AppIdMatches, QStringLiteral("pruneapp"));
        RuleAction route;
        route.type = QString(ActionType::RouteToScreen);
        route.params.insert(QString(ActionParam::TargetScreenId), QStringLiteral("DP-2"));
        rule.actions = {route};
        RuleStore store(ConfigDefaults::rulesFilePath(), &parent);
        QVERIFY(store.addRule(rule));
        wta->setRuleStore(&store);
        const auto teardown = qScopeGuard([wta] {
            wta->setRuleStore(nullptr);
            wta->setWindowRegistry(nullptr);
            wta->service()->setSnapEngine(nullptr);
            wta->service()->setSnapState(nullptr);
        });

        const QString w = QStringLiteral("pruneapp|inst8");
        const QSize restored(880, 640);
        Q_EMIT snap->sizeRestoreRequested(w, restored, QStringLiteral("DP-1"));

        // Present: the route carries the restored size.
        QSignalSpy before(wta, &WindowTracker::applyGeometryRequested);
        QVERIFY(wta->applyOpenScreenRouting(w, QStringLiteral("DP-1")));
        QVERIFY(before.count() >= 1);
        QCOMPARE(QSize(before.last().at(3).toInt(), before.last().at(4).toInt()), restored);

        // The window dies with no close signal, and the sweep runs for a set
        // that does not name it. The same sweep also drops the registry
        // metadata, which the rule query needs, so that half is re-seeded
        // afterwards: this test is about the pending maps, and without their
        // sweep the restored size would survive and be routed again.
        wta->pruneStaleWindows(QStringList{QStringLiteral("someone-else")});
        wta->setWindowMetadata(QStringLiteral("inst8"), QStringLiteral("pruneapp"), QString(), QString(), QString(), 0,
                               0, QString(), 0, frame);
        QSignalSpy after(wta, &WindowTracker::applyGeometryRequested);
        QVERIFY(wta->applyOpenScreenRouting(w, QStringLiteral("DP-1")));
        QVERIFY(after.count() >= 1);
        QCOMPARE(QSize(after.last().at(3).toInt(), after.last().at(4).toInt()), QSize(960, 1040));

        // The open path asks for a float position, then the effect reports
        // where the window is: the route translates the reported frame.
        Q_EMIT snap->geometryRestoreRequested(w, QRect(100, 100, 880, 640), QStringLiteral("DP-1"));
        wta->setFrameGeometry(w, 200, 150, 700, 500);
        QSignalSpy reported(wta, &WindowTracker::applyGeometryRequested);
        QVERIFY(wta->applyOpenScreenRouting(w, QStringLiteral("DP-1")));
        QVERIFY(reported.count() >= 1);
        QCOMPARE(QSize(reported.last().at(3).toInt(), reported.last().at(4).toInt()), QSize(700, 500));
    }

    // A rule carrying BOTH SnapToZone and RouteToScreen is still moved by
    // applyOpenScreenRouting. Its only caller reaches it exclusively under
    // !shouldSnap — the placement directive already declined (a non-snapping
    // target, no layout, no surviving ordinal) — so suppressing the move on the
    // Placement slot's mere presence left the window neither snapped nor routed
    // (the #921 fix). The verdict is still "matched": the rule owns the
    // window's monitor either way.
    void testApplyOpenScreenRouting_snapToZonePresent_stillHonoursRoute()
    {
        PhosphorScreens::FakePhysicalScreenSource fake;
        fake.addScreen(QStringLiteral("DP-1"), QRect(0, 0, 1920, 1080), QStringLiteral("DP-1"));
        fake.addScreen(QStringLiteral("DP-2"), QRect(1920, 0, 1920, 1080), QStringLiteral("DP-2"));
        PhosphorScreens::ScreenManager screenMgr(
            PhosphorScreens::ScreenManagerConfig{.physicalScreenSource = &fake, .useGeometrySensors = false});
        screenMgr.start();

        QObject parent;
        auto* wta =
            new WindowTracker(m_layoutManager, m_zoneDetector, &screenMgr, m_settings, nullptr, nullptr, &parent);
        // Owned here and declared after the parent, so it goes before the
        // adaptor whose service it was built on, as in cleanupFixture.
        const auto snap =
            std::make_unique<SnapEngine>(m_layoutManager, wta->service(), m_zoneDetector, nullptr, nullptr);
        wta->service()->setSnapState(snap->snapState());
        wta->service()->setSnapEngine(snap.get());
        wta->setEngines(snap.get(), nullptr, nullptr);

        auto* registry = new PhosphorEngine::WindowRegistry(&parent);
        wta->setWindowRegistry(registry);
        wta->setWindowMetadata(QStringLiteral("inst2"), QStringLiteral("snaproute"), QString(), QString(), QString(), 0,
                               0, QString(), 0, QVariantMap());

        using namespace PhosphorRules;
        using namespace PhosphorEngineRules;
        Rule rule;
        rule.id = QUuid::createUuid();
        rule.enabled = true;
        rule.match = MatchExpression::makeLeaf(Field::AppId, Operator::AppIdMatches, QStringLiteral("snaproute"));
        RuleAction route;
        route.type = QString(ActionType::RouteToScreen);
        route.params.insert(QString(ActionParam::TargetScreenId), QStringLiteral("DP-2"));
        RuleAction snapTo;
        snapTo.type = QString(ActionType::SnapToZone);
        snapTo.params.insert(QString(ActionParam::Zones), QJsonArray{1});
        rule.actions = {route, snapTo};
        RuleStore store(ConfigDefaults::rulesFilePath(), &parent);
        QVERIFY(store.addRule(rule));
        wta->setRuleStore(&store);
        // Detach on every exit, including a mid-test QVERIFY abort: the stack
        // store is destroyed before the adaptor that borrows it.
        const auto teardown = qScopeGuard([wta] {
            wta->setRuleStore(nullptr);
            wta->setWindowRegistry(nullptr);
            wta->service()->setSnapEngine(nullptr);
            wta->service()->setSnapState(nullptr);
        });

        const QString w = QStringLiteral("snaproute|inst2");
        wta->setFrameGeometry(w, 100, 100, 800, 600);

        QSignalSpy outputSpy(wta, &WindowTracker::windowOutputMoveExpected);
        QSignalSpy geomSpy(wta, &WindowTracker::applyGeometryRequested);

        QVERIFY2(wta->applyOpenScreenRouting(w, QStringLiteral("DP-1")),
                 "a matched route+snap rule must report the directive as matched");

        // The route is honoured even though the Placement slot rode along:
        // reaching this call at all means the snap did not happen.
        QCOMPARE(outputSpy.count(), 1);
        QCOMPARE(outputSpy.at(0).at(1).toString(), QStringLiteral("DP-2"));
        QCOMPARE(geomSpy.count(), 1);
        QCOMPARE(geomSpy.at(0).at(6).toString(), QStringLiteral("DP-2"));
    }

    // The bool verdict of applyOpenScreenRouting and the directiveMatched
    // out-param of applyOpenRoutingForTiling both report "a directive
    // matched" for the cases where a rule OWNS the window's monitor but no
    // move is needed or possible. The tiling channel's answer vetoes its
    // reopen claim (dispatchOpenToClaimingEngine); the snap channel's bool
    // gates no claim and is pinned so the two channels keep one reading of
    // the same rule.
    void testRoutingVerdicts_matchedButNoMove_reportMatchedOnBothChannels()
    {
        PhosphorScreens::FakePhysicalScreenSource fake;
        fake.addScreen(QStringLiteral("DP-1"), QRect(0, 0, 1920, 1080), QStringLiteral("DP-1"));
        PhosphorScreens::ScreenManager screenMgr(
            PhosphorScreens::ScreenManagerConfig{.physicalScreenSource = &fake, .useGeometrySensors = false});
        screenMgr.start();

        QObject parent;
        auto* wta =
            new WindowTracker(m_layoutManager, m_zoneDetector, &screenMgr, m_settings, nullptr, nullptr, &parent);
        auto* registry = new PhosphorEngine::WindowRegistry(&parent);
        wta->setWindowRegistry(registry);
        wta->setWindowMetadata(QStringLiteral("inst3"), QStringLiteral("pinapp"), QString(), QString(), QString(), 0, 0,
                               QString(), 0, QVariantMap());

        using namespace PhosphorRules;
        using namespace PhosphorEngineRules;
        Rule rule;
        rule.id = QUuid::createUuid();
        rule.enabled = true;
        rule.match = MatchExpression::makeLeaf(Field::AppId, Operator::AppIdMatches, QStringLiteral("pinapp"));
        RuleAction route;
        route.type = QString(ActionType::RouteToScreen);
        route.params.insert(QString(ActionParam::TargetScreenId), QStringLiteral("DP-1"));
        rule.actions = {route};
        RuleStore store(ConfigDefaults::rulesFilePath(), &parent);
        QVERIFY(store.addRule(rule));
        wta->setRuleStore(&store);
        // Detach on every exit, including a mid-test QVERIFY abort: the stack
        // store is destroyed before the adaptor that borrows it.
        const auto teardown = qScopeGuard([wta] {
            wta->setRuleStore(nullptr);
            wta->setWindowRegistry(nullptr);
        });

        const QString w = QStringLiteral("pinapp|inst3");
        wta->setFrameGeometry(w, 100, 100, 800, 600);

        // ALREADY ON TARGET. The snap channel returns true...
        QVERIFY2(wta->applyOpenScreenRouting(w, QStringLiteral("DP-1")),
                 "a rule pinning the window to the screen it already occupies still owns that monitor");
        // ...and the tiling channel must agree, with an EMPTY redirect (no
        // move needed) but directiveMatched set — the two answers are
        // deliberately separate.
        bool matched = false;
        const QString routed = wta->applyOpenRoutingForTiling(w, QStringLiteral("DP-1"), &matched);
        QVERIFY2(routed.isEmpty(), "already on target: no redirect");
        QVERIFY2(matched, "…but the directive matched, so the tiling channel's claim is vetoed");

        // NO RULE AT ALL: both channels report unmatched, so the tiling claim runs.
        wta->setWindowMetadata(QStringLiteral("inst4"), QStringLiteral("otherapp"), QString(), QString(), QString(), 0,
                               0, QString(), 0, QVariantMap());
        const QString other = QStringLiteral("otherapp|inst4");
        wta->setFrameGeometry(other, 100, 100, 800, 600);
        QVERIFY2(!wta->applyOpenScreenRouting(other, QStringLiteral("DP-1")), "no rule → no directive");
        bool otherMatched = true;
        QVERIFY(wta->applyOpenRoutingForTiling(other, QStringLiteral("DP-1"), &otherMatched).isEmpty());
        QVERIFY2(!otherMatched, "no rule → no directive on the tiling channel either");
    }

    // The ownership verdict both channels share (hasValidPlacementTarget) is a
    // PAYLOAD-SHAPE judgement over the SnapToZone targets, and the zone-NAME
    // form (discussion #924) must count: a names-only rule owns the window's
    // target on both channels even though no zone in the test layout carries
    // that name (no engine is wired here; in the daemon the engine would then
    // decline the snap and the remembered-placement fallback stays suppressed,
    // as for an ordinal the layout lacks). The control is a window no rule
    // matches, which both channels must report as unowned. (A payload with no
    // valid target cannot be built through the store: Rule::isValid runs the
    // descriptor validator, which needs at least one valid entry across the
    // two lists.)
    void testRoutingVerdicts_namesOnlyPlacement_ownsOnBothChannels()
    {
        PhosphorScreens::FakePhysicalScreenSource fake;
        fake.addScreen(QStringLiteral("DP-1"), QRect(0, 0, 1920, 1080), QStringLiteral("DP-1"));
        PhosphorScreens::ScreenManager screenMgr(
            PhosphorScreens::ScreenManagerConfig{.physicalScreenSource = &fake, .useGeometrySensors = false});
        screenMgr.start();

        QObject parent;
        auto* wta =
            new WindowTracker(m_layoutManager, m_zoneDetector, &screenMgr, m_settings, nullptr, nullptr, &parent);
        auto* registry = new PhosphorEngine::WindowRegistry(&parent);
        wta->setWindowRegistry(registry);
        wta->setWindowMetadata(QStringLiteral("inst5"), QStringLiteral("namedapp"), QString(), QString(), QString(), 0,
                               0, QString(), 0, QVariantMap());
        wta->setWindowMetadata(QStringLiteral("inst6"), QStringLiteral("otherapp"), QString(), QString(), QString(), 0,
                               0, QString(), 0, QVariantMap());

        using namespace PhosphorRules;
        using namespace PhosphorEngineRules;
        Rule named;
        named.id = QUuid::createUuid();
        named.enabled = true;
        named.match = MatchExpression::makeLeaf(Field::AppId, Operator::AppIdMatches, QStringLiteral("namedapp"));
        RuleAction snapByName;
        snapByName.type = QString(ActionType::SnapToZone);
        snapByName.params.insert(QString(ActionParam::ZoneNames), QJsonArray{QStringLiteral("Editor")});
        named.actions = {snapByName};
        RuleStore store(ConfigDefaults::rulesFilePath(), nullptr); // stack object: no QObject parent
        QVERIFY(store.addRule(named));
        wta->setRuleStore(&store);
        // Detach on every exit: `store` is declared after `parent`, so on a
        // mid-test QVERIFY abort it dies first while the WTA still holds it.
        const auto teardown = qScopeGuard([wta] {
            wta->setRuleStore(nullptr);
            wta->setWindowRegistry(nullptr);
        });

        const QString w = QStringLiteral("namedapp|inst5");
        wta->setFrameGeometry(w, 100, 100, 800, 600);
        QVERIFY2(wta->applyOpenScreenRouting(w, QStringLiteral("DP-1")),
                 "a names-only SnapToZone rule owns the window's target on the snap channel");
        bool matched = false;
        QVERIFY(wta->applyOpenRoutingForTiling(w, QStringLiteral("DP-1"), &matched).isEmpty());
        QVERIFY2(matched, "…and on the tiling channel");

        const QString other = QStringLiteral("otherapp|inst6");
        wta->setFrameGeometry(other, 100, 100, 800, 600);
        QVERIFY2(!wta->applyOpenScreenRouting(other, QStringLiteral("DP-1")), "no rule → no ownership");
        bool otherMatched = true;
        QVERIFY(wta->applyOpenRoutingForTiling(other, QStringLiteral("DP-1"), &otherMatched).isEmpty());
        QVERIFY2(!otherMatched, "no rule → no ownership on the tiling channel either");
    }

    // The column record of move-column-to-workspace names only windows the
    // verb moves. The window being dragged is refused by the verb and stays
    // in its strip, so a tile recorded for it would wait for an arrival that
    // never comes (C75).
    void testColumnStashLeavesOutTheWindowTheVerbRefuses()
    {
        QObject owner;
        auto* scroll = new PhosphorScrollEngine::ScrollEngine(nullptr, nullptr, &owner);
        scroll->setActiveScreens({QStringLiteral("S1")});
        scroll->setCurrentDesktopForScreen(QStringLiteral("S1"), 1);
        const QString dragged = QStringLiteral("app|column-drag");
        scroll->windowOpened(dragged, QStringLiteral("S1"), 0, 0);
        QVERIFY(scroll->isWindowTracked(dragged));
        m_wta->setEngines(m_snapEngine, nullptr, scroll);
        const auto detach = qScopeGuard([this] {
            m_wta->setInteractiveDragWindow(QString());
            m_wta->setEngines(m_snapEngine, nullptr, nullptr);
        });

        m_wta->setInteractiveDragWindow(dragged);
        QVERIFY(!m_wta->stashScrollColumnForWorkspaceMove(QStringLiteral("S1"), {dragged}, 2));

        // Control: dropped, the same column is recorded.
        m_wta->setInteractiveDragWindow(QString());
        QVERIFY(m_wta->stashScrollColumnForWorkspaceMove(QStringLiteral("S1"), {dragged}, 2));
    }

    void testGuardedHandoff_refusalRehomesIntoSource()
    {
        QObject owner;
        auto* source = new PhosphorScrollEngine::ScrollEngine(nullptr, nullptr, &owner);
        source->setActiveScreens({QStringLiteral("S1")});
        source->windowOpened(QStringLiteral("app|gh"), QStringLiteral("S1"), 0, 0);
        QVERIFY(source->isWindowTracked(QStringLiteral("app|gh")));

        auto* dest = new PhosphorScrollEngine::ScrollEngine(nullptr, nullptr, &owner);
        // dest claims NOTHING → handoffReceive refuses.
        PhosphorEngine::IPlacementEngine::HandoffContext ctx;
        ctx.windowId = QStringLiteral("app|gh");
        ctx.toScreenId = QStringLiteral("S2");
        ctx.fromEngineId = source->engineId();
        const bool adopted = WindowTrackingInternal::guardedHandoff(source, dest, ctx, QStringLiteral("S1"));
        QVERIFY(!adopted);
        QVERIFY(!dest->isWindowTracked(QStringLiteral("app|gh")));
        // Re-homed: still managed by the source on the recovery screen.
        QVERIFY(source->isWindowTracked(QStringLiteral("app|gh")));

        // Pre-tracked destination (source == dest): a refused move to an
        // unclaimed screen must report NOT adopted even though
        // isWindowTracked stays true throughout.
        PhosphorEngine::IPlacementEngine::HandoffContext sameCtx;
        sameCtx.windowId = QStringLiteral("app|gh");
        sameCtx.toScreenId = QStringLiteral("S9");
        sameCtx.fromEngineId = source->engineId();
        const bool sameAdopted = WindowTrackingInternal::guardedHandoff(source, source, sameCtx, QStringLiteral("S1"));
        QVERIFY(!sameAdopted);
        QVERIFY(source->isWindowTracked(QStringLiteral("app|gh")));
        QCOMPARE(source->screenForTrackedWindow(QStringLiteral("app|gh")), QStringLiteral("S1"));
    }

    /// Cross-desktop refusal: the recovery must land on the window's SOURCE
    /// desktop, not the recovery screen's current one. A cross-desktop
    /// crossing passes recoverDesktop for exactly this reason — without it
    /// the re-home silently teleports the window onto whatever desktop is
    /// visible, and the user finds it on the wrong desktop after a refusal.
    void testGuardedHandoff_crossDesktopRefusalRecoversSourceDesktop()
    {
        QObject owner;
        auto* source = new PhosphorScrollEngine::ScrollEngine(nullptr, nullptr, &owner);
        source->setActiveScreens({QStringLiteral("S1")});
        source->windowOpened(QStringLiteral("app|xd"), QStringLiteral("S1"), 0, 0);
        QVERIFY(source->isWindowTracked(QStringLiteral("app|xd")));

        auto* dest = new PhosphorScrollEngine::ScrollEngine(nullptr, nullptr, &owner);
        // dest claims nothing → the cross-desktop receive is refused.
        PhosphorEngine::IPlacementEngine::HandoffContext ctx;
        ctx.windowId = QStringLiteral("app|xd");
        ctx.toScreenId = QStringLiteral("S2");
        ctx.toDesktop = 4;
        ctx.fromEngineId = source->engineId();
        const bool adopted =
            WindowTrackingInternal::guardedHandoff(source, dest, ctx, QStringLiteral("S1"), /*recoverDesktop=*/7);
        QVERIFY(!adopted);
        QVERIFY(source->isWindowTracked(QStringLiteral("app|xd")));

        const auto recovered = source->capturePlacement(QStringLiteral("app|xd"));
        QVERIFY(recovered.has_value());
        QCOMPARE(recovered->screenId, QStringLiteral("S1"));
        QCOMPARE(recovered->virtualDesktop, 7);
    }

    /// Cross-mode MOVE adoption gating at the adaptor level: when the target
    /// engine refuses the arrival (its screen set does not claim the release
    /// screen), handleCrossModeMove must leave the window managed by the
    /// source and must NOT arm the daemon-owned output-move marker — a marker
    /// for a move that never happens swallows the window's next genuine
    /// outputChanged.
    void testCrossModeMove_refusedByTarget_rehomesAndArmsNoMarker()
    {
        QObject owner;
        auto* scroll = new PhosphorScrollEngine::ScrollEngine(nullptr, nullptr, &owner);
        // The engine claims NOTHING, so its handoffReceive refuses — while the
        // registry still routes DP-2 to it by mode (the mid-flip shape).
        m_wta->setEngines(m_snapEngine, nullptr, scroll);
        // Restored on every exit: `scroll` dies with `owner` at the end of this
        // test, before cleanupFixture runs.
        const auto restoreEngines = qScopeGuard([this] {
            m_wta->setEngines(m_snapEngine, nullptr, nullptr);
        });
        PhosphorZones::AssignmentEntry scrolling;
        scrolling.mode = PhosphorZones::AssignmentEntry::Scrolling;
        m_layoutManager->setAssignmentEntryDirect(QStringLiteral("DP-2"), 0, QString(), scrolling);
        m_layoutManager->assignLayout(m_screenId, m_layoutManager->currentVirtualDesktop(), QString(), m_testLayout);

        const QString w = QStringLiteral("app|crossmove");
        m_snapEngine->commitSnap(w, m_zoneIds[0], m_screenId);
        QVERIFY(m_snapEngine->isWindowTracked(w));

        QSignalSpy markerSpy(m_wta, &WindowTracker::windowOutputMoveExpected);
        Q_EMIT m_snapEngine->crossModeMoveRequested(w, QStringLiteral("DP-2"), 0, QStringLiteral("right"));

        QVERIFY2(!scroll->isWindowTracked(w), "the refusing target must not end up tracking the window");
        QVERIFY2(m_snapEngine->isWindowTracked(w), "a refused crossing must re-home the window into the source");
        QCOMPARE(m_snapEngine->screenForTrackedWindow(w), m_screenId);
        QVERIFY2(markerSpy.isEmpty(), "no output-move marker may be armed for a refused crossing");
        // Nothing left the source monitor, so the screen-leave release never
        // ran: the re-homed window keeps its zone there.
        QCOMPARE(m_snapEngine->zoneForWindow(w), m_zoneIds[0]);
    }

    /// Auto-assign open placement skips OCCUPIED zones: snapToEmptyZone must
    /// hoist the window into a free zone rather than stacking it onto the
    /// first zone in the layout, and must decline once every zone is taken.
    void testSnapToEmptyZone_skipsOccupiedZonesThenDeclines()
    {
        m_layoutManager->assignLayout(m_screenId, m_layoutManager->currentVirtualDesktop(), QString(), m_testLayout);
        m_settings->setAutoAssignAllLayouts(true); // the layout's own flag is off by default

        m_snapEngine->commitSnap(QStringLiteral("app1|occupant"), m_zoneIds[0], m_screenId);

        const QString w = QStringLiteral("app2|arrival");
        int x = 0, y = 0, width = 0, height = 0;
        bool shouldSnap = false;
        m_snapService->snapToEmptyZone(w, m_screenId, false, x, y, width, height, shouldSnap);

        QVERIFY(shouldSnap);
        QVERIFY(width > 0 && height > 0);
        const QString landed = m_wta->getWindowState(w).zoneId;
        QVERIFY2(landed != m_zoneIds[0], "the occupied zone must not be reused while empty zones remain");
        QVERIFY(landed == m_zoneIds[1] || landed == m_zoneIds[2]);

        // Fill the layout: with no empty zone left there is nothing to hoist into.
        m_snapEngine->commitSnap(QStringLiteral("app3|filler-a"), m_zoneIds[1], m_screenId);
        m_snapEngine->commitSnap(QStringLiteral("app4|filler-b"), m_zoneIds[2], m_screenId);

        bool lateSnap = true;
        m_snapService->snapToEmptyZone(QStringLiteral("app5|late"), m_screenId, false, x, y, width, height, lateSnap);
        QVERIFY2(!lateSnap, "a full layout must decline the empty-zone hoist");
    }

    // ── Open routing runs once per open ──

    // The first routing pass for an open latches its verdict until the window
    // closes. A second pass (the other open channel, a re-announce) moves
    // nothing and still reports the match; windowClosed drops the latch so a
    // reused window id routes again.
    void testOpenRouting_routesOncePerOpenUntilClose()
    {
        auto* registry = new PhosphorEngine::WindowRegistry(m_parent);
        m_wta->setWindowRegistry(registry);
        m_wta->setWindowMetadata(QStringLiteral("once"), QStringLiteral("deskapp"), QString(), QString(), QString(), 0,
                                 0, QString(), 0, QVariantMap());

        using namespace PhosphorRules;
        using namespace PhosphorEngineRules;
        Rule rule;
        rule.id = QUuid::createUuid();
        rule.enabled = true;
        rule.match = MatchExpression::makeLeaf(Field::AppId, Operator::AppIdMatches, QStringLiteral("deskapp"));
        rule.actions = {desktopRoute(4)};
        RuleStore store(ConfigDefaults::rulesFilePath(), nullptr); // stack object: no QObject parent
        QVERIFY(store.addRule(rule));
        m_wta->setRuleStore(&store);
        const auto teardown = qScopeGuard([this] {
            m_wta->setRuleStore(nullptr);
            m_wta->setWindowRegistry(nullptr);
        });

        const QString w = QStringLiteral("deskapp|once");
        QSignalSpy desktopSpy(m_wta, &WindowTracker::windowWorkspaceMoveRequested);
        QVERIFY(m_wta->applyOpenDesktopRouting(w, QStringLiteral("DP-1")));
        QVERIFY2(m_wta->applyOpenDesktopRouting(w, QStringLiteral("DP-1")),
                 "the second pass re-reports the latched match");
        QCOMPARE(desktopSpy.count(), 1);

        m_wta->windowClosed(w, QStringLiteral("DP-1"));
        m_wta->setWindowMetadata(QStringLiteral("once"), QStringLiteral("deskapp"), QString(), QString(), QString(), 0,
                                 0, QString(), 0, QVariantMap());
        QVERIFY(m_wta->applyOpenDesktopRouting(w, QStringLiteral("DP-1")));
        QCOMPARE(desktopSpy.count(), 2);
        QCOMPARE(desktopSpy.at(1).at(2).toInt(), 4);
    }

    // The tiling channel routes on a first placement only: a genuine open
    // always, a re-announce only for a window that no engine placed (its
    // record, if any, carries no engine slot).
    void testIsFirstTilingPlacement_openOrUnrecordedOnly()
    {
        PhosphorProtocol::WindowOpenedEntry opened;
        opened.windowId = QStringLiteral("tileapp|open");
        opened.focusEligible = true;
        QVERIFY(m_wta->isFirstTilingPlacement(opened));

        PhosphorProtocol::WindowOpenedEntry unrecorded;
        unrecorded.windowId = QStringLiteral("tileapp|fresh");
        unrecorded.focusEligible = false;
        QVERIFY2(m_wta->isFirstTilingPlacement(unrecorded), "a window this daemon never placed routes on re-announce");

        PhosphorEngine::WindowPlacement record;
        record.windowId = QStringLiteral("tileapp|placed");
        record.appId = QStringLiteral("tileapp");
        record.screenId = m_screenId;
        record.freeGeometryByScreen.insert(m_screenId, QRect(100, 100, 800, 600));
        QVERIFY(m_wta->service()->placementStore().record(record));
        PhosphorProtocol::WindowOpenedEntry stubbed;
        stubbed.windowId = record.windowId;
        stubbed.focusEligible = false;
        QVERIFY2(m_wta->isFirstTilingPlacement(stubbed),
                 "a geometry-only record, with no engine slot, is not a placement");

        PhosphorEngine::EngineSlot tiledSlot;
        tiledSlot.state = QString(PhosphorEngine::WindowPlacement::stateTiled());
        record.engines.insert(QString(PhosphorEngine::WindowPlacement::autotileEngineId()), tiledSlot);
        QVERIFY(m_wta->service()->placementStore().record(record));
        PhosphorProtocol::WindowOpenedEntry reannounced;
        reannounced.windowId = record.windowId;
        reannounced.focusEligible = false;
        QVERIFY2(!m_wta->isFirstTilingPlacement(reannounced), "a placed window's re-announce does not route again");

        // A genuine open of that same window is still a first placement.
        reannounced.focusEligible = true;
        QVERIFY(m_wta->isFirstTilingPlacement(reannounced));
    }

    // ── Open routing: RouteToWorkspace ──

    // Without a resolver (dynamic workspaces off) the workspace slot is inert:
    // alone it reports no match, beside a RouteToDesktop the positional route
    // applies.
    void testEmitOpenRouting_workspaceRouteWithoutResolverIsInert()
    {
        QSignalSpy desktopSpy(m_wta, &WindowTracker::windowWorkspaceMoveRequested);

        PhosphorRules::ResolvedActions alone;
        QVERIFY(alone.fillSlot(QString(PhosphorEngineRules::ActionSlot::RouteWorkspace),
                               workspaceRoute(QStringLiteral("Work"))));
        QVERIFY(!m_wta->emitOpenRoutingIfMatched(alone, QStringLiteral("wsapp|alone")));
        QCOMPARE(desktopSpy.count(), 0);

        PhosphorRules::ResolvedActions withDesktop;
        QVERIFY(withDesktop.fillSlot(QString(PhosphorEngineRules::ActionSlot::RouteWorkspace),
                                     workspaceRoute(QStringLiteral("Work"))));
        QVERIFY(withDesktop.fillSlot(QString(PhosphorEngineRules::ActionSlot::RouteDesktop), desktopRoute(3)));
        QVERIFY(m_wta->emitOpenRoutingIfMatched(withDesktop, QStringLiteral("wsapp|withdesk")));
        QCOMPARE(desktopSpy.count(), 1);
        QCOMPARE(desktopSpy.at(0).at(2).toInt(), 3);
    }

    // A realized workspace decides the desktop over a RouteToDesktop in the
    // same cascade: the resolver moves the window, so no positional move is
    // emitted. The resolver is asked with the TRIMMED id and name, with the
    // output leg on, and the owner it names is where the open lands.
    void testEmitOpenRouting_realizedWorkspaceWinsOverDesktopRoute()
    {
        QList<ResolverCall> calls;
        installResolver(calls, [](const QString&) {
            return ResolverAnswer{2, QStringLiteral("DP-2")};
        });
        const auto teardown = qScopeGuard([this] {
            m_wta->setWorkspaceRouteResolver({});
        });

        const QString entryId = QUuid::createUuid().toString();
        PhosphorRules::ResolvedActions resolved;
        QVERIFY(resolved.fillSlot(QString(PhosphorEngineRules::ActionSlot::RouteWorkspace),
                                  workspaceRoute(QStringLiteral("  Work  "), QStringLiteral("  ") + entryId)));
        QVERIFY(resolved.fillSlot(QString(PhosphorEngineRules::ActionSlot::RouteDesktop), desktopRoute(3)));

        QSignalSpy desktopSpy(m_wta, &WindowTracker::windowWorkspaceMoveRequested);
        const QString w = QStringLiteral("wsapp|realized");
        QVERIFY(m_wta->emitOpenRoutingIfMatched(resolved, w));
        QCOMPARE(desktopSpy.count(), 0);

        QCOMPARE(calls.size(), 1);
        const ResolverCall call = calls.constFirst();
        QCOMPARE(call.entryId, entryId);
        QCOMPARE(call.name, QStringLiteral("Work"));
        QCOMPARE(call.windowId, w);
        QVERIFY2(call.moveOutput, "a declared workspace decides the monitor too");
        QCOMPARE(m_wta->openRouteLandingScreen(w, QStringLiteral("DP-1")), QStringLiteral("DP-2"));
    }

    // An undeclared workspace (the resolver answers 0) leaves the positional
    // route in charge, and with none beside it nothing matched. A route
    // whose id and name are both blank after trimming never reaches the
    // resolver.
    void testEmitOpenRouting_undeclaredWorkspaceFallsThrough()
    {
        QList<ResolverCall> calls;
        installResolver(calls, [](const QString&) {
            return ResolverAnswer{0, QString()};
        });
        const auto teardown = qScopeGuard([this] {
            m_wta->setWorkspaceRouteResolver({});
        });
        QSignalSpy desktopSpy(m_wta, &WindowTracker::windowWorkspaceMoveRequested);

        PhosphorRules::ResolvedActions withDesktop;
        QVERIFY(withDesktop.fillSlot(QString(PhosphorEngineRules::ActionSlot::RouteWorkspace),
                                     workspaceRoute(QStringLiteral("Elsewhere"))));
        QVERIFY(withDesktop.fillSlot(QString(PhosphorEngineRules::ActionSlot::RouteDesktop), desktopRoute(3)));
        QVERIFY(m_wta->emitOpenRoutingIfMatched(withDesktop, QStringLiteral("wsapp|undeclared")));
        QCOMPARE(calls.size(), 1);
        QCOMPARE(desktopSpy.count(), 1);
        QCOMPARE(desktopSpy.at(0).at(2).toInt(), 3);
        QCOMPARE(m_wta->openRouteLandingScreen(QStringLiteral("wsapp|undeclared"), QStringLiteral("DP-1")),
                 QStringLiteral("DP-1"));

        PhosphorRules::ResolvedActions alone;
        QVERIFY(alone.fillSlot(QString(PhosphorEngineRules::ActionSlot::RouteWorkspace),
                               workspaceRoute(QStringLiteral("Elsewhere"))));
        QVERIFY(!m_wta->emitOpenRoutingIfMatched(alone, QStringLiteral("wsapp|undeclared-alone")));
        QCOMPARE(calls.size(), 2);

        PhosphorRules::ResolvedActions blank;
        QVERIFY(blank.fillSlot(QString(PhosphorEngineRules::ActionSlot::RouteWorkspace),
                               workspaceRoute(QStringLiteral("   "), QStringLiteral("  "))));
        QVERIFY(blank.fillSlot(QString(PhosphorEngineRules::ActionSlot::RouteDesktop), desktopRoute(5)));
        QVERIFY(m_wta->emitOpenRoutingIfMatched(blank, QStringLiteral("wsapp|blank")));
        QCOMPARE(calls.size(), 2);
        QCOMPARE(desktopSpy.count(), 2);
        QCOMPARE(desktopSpy.at(1).at(2).toInt(), 5);
    }

    // Declared but momentarily unresolvable (the resolver answers < 0): the
    // route is parked, the open still belongs to the workspace, and neither
    // the positional desktop nor any monitor applies meanwhile.
    void testEmitOpenRouting_parkedWorkspaceClaimsWithoutMoving()
    {
        QList<ResolverCall> calls;
        installResolver(calls, [](const QString&) {
            return ResolverAnswer{-1, QString()};
        });
        const auto teardown = qScopeGuard([this] {
            m_wta->setWorkspaceRouteResolver({});
        });

        PhosphorRules::ResolvedActions resolved;
        QVERIFY(resolved.fillSlot(QString(PhosphorEngineRules::ActionSlot::RouteWorkspace),
                                  workspaceRoute(QStringLiteral("Work"))));
        QVERIFY(resolved.fillSlot(QString(PhosphorEngineRules::ActionSlot::RouteDesktop), desktopRoute(3)));

        QSignalSpy desktopSpy(m_wta, &WindowTracker::windowWorkspaceMoveRequested);
        const QString w = QStringLiteral("wsapp|parked");
        QVERIFY2(m_wta->emitOpenRoutingIfMatched(resolved, w), "a parked workspace route still owns the open");
        QCOMPARE(desktopSpy.count(), 0);
        QCOMPARE(calls.size(), 1);
        QCOMPARE(m_wta->openRouteLandingScreen(w, QStringLiteral("DP-1")), QStringLiteral("DP-1"));
    }

    // The snap placement directive follows the open's workspace verdict, not
    // the rule's RouteToDesktop: parked names no desktop, a sticky window
    // names none either (it is on every desktop and the resolver moved
    // nothing), a realized route names its desktop and owner. The verdict is
    // single-use: a later builder call that is no open (the Meta+F unfloat)
    // reads the rule's own positional route instead.
    void testPlacementDirective_followsTheWorkspaceVerdict()
    {
        auto* registry = new PhosphorEngine::WindowRegistry(m_parent);
        m_wta->setWindowRegistry(registry);
        for (const QString& instance :
             {QStringLiteral("parked"), QStringLiteral("sticky"), QStringLiteral("realized")}) {
            m_wta->setWindowMetadata(instance, QStringLiteral("wsapp"), QString(), QString(), QString(), 0, 0,
                                     QString(), 0, QVariantMap());
        }

        using namespace PhosphorRules;
        using namespace PhosphorEngineRules;
        Rule rule;
        rule.id = QUuid::createUuid();
        rule.enabled = true;
        rule.match = MatchExpression::makeLeaf(Field::AppId, Operator::AppIdMatches, QStringLiteral("wsapp"));
        rule.actions = {workspaceRoute(QStringLiteral("Work")), desktopRoute(3)};
        RuleStore store(ConfigDefaults::rulesFilePath(), nullptr); // stack object: no QObject parent
        QVERIFY(store.addRule(rule));
        m_wta->setRuleStore(&store);

        QList<ResolverCall> calls;
        installResolver(calls, [](const QString& windowId) {
            if (windowId.endsWith(QLatin1String("|parked"))) {
                return ResolverAnswer{-1, QString()};
            }
            return ResolverAnswer{2, QStringLiteral("DP-1")};
        });
        const auto teardown = qScopeGuard([this] {
            m_wta->setWorkspaceRouteResolver({});
            m_wta->setRuleStore(nullptr);
            m_wta->setWindowRegistry(nullptr);
        });

        QSignalSpy desktopSpy(m_wta, &WindowTracker::windowWorkspaceMoveRequested);

        const QString parked = QStringLiteral("wsapp|parked");
        QVERIFY(m_wta->applyOpenDesktopRouting(parked, QStringLiteral("DP-1")));
        const PhosphorSnapEngine::PlacementDirective parkedDirective =
            m_wta->placementZonesByRule(parked, QStringLiteral("DP-1"));
        QCOMPARE(parkedDirective.targetDesktop, 0);
        QVERIFY(parkedDirective.targetScreenId.isEmpty());

        const QString sticky = QStringLiteral("wsapp|sticky");
        m_wta->service()->setWindowSticky(sticky, true);
        QVERIFY(m_wta->applyOpenDesktopRouting(sticky, QStringLiteral("DP-1")));
        const PhosphorSnapEngine::PlacementDirective stickyDirective =
            m_wta->placementZonesByRule(sticky, QStringLiteral("DP-1"));
        QCOMPARE(stickyDirective.targetDesktop, 0);
        QVERIFY(stickyDirective.targetScreenId.isEmpty());

        const QString realized = QStringLiteral("wsapp|realized");
        QVERIFY(m_wta->applyOpenDesktopRouting(realized, QStringLiteral("DP-1")));
        const PhosphorSnapEngine::PlacementDirective realizedDirective =
            m_wta->placementZonesByRule(realized, QStringLiteral("DP-1"));
        QCOMPARE(realizedDirective.targetDesktop, 2);
        QCOMPARE(realizedDirective.targetScreenId, QStringLiteral("DP-1"));
        const PhosphorSnapEngine::PlacementDirective laterDirective =
            m_wta->placementZonesByRule(realized, QStringLiteral("DP-1"));
        QCOMPARE(laterDirective.targetDesktop, 3);

        QCOMPARE(calls.size(), 3);
        QCOMPARE(desktopSpy.count(), 0);
    }

    // route_precedence on both channels: a realized workspace decides the
    // monitor, so a RouteToScreen in the same cascade stands down. On the snap
    // channel that means no move at all; on the tiling channel the redirect
    // names the workspace owner (empty when the owner is the spawn screen),
    // and the directive is matched either way.
    void testWorkspaceRoute_overridesRouteToScreenOnBothChannels()
    {
        PhosphorScreens::FakePhysicalScreenSource fake;
        fake.addScreen(QStringLiteral("DP-1"), QRect(0, 0, 1920, 1080), QStringLiteral("DP-1"));
        fake.addScreen(QStringLiteral("DP-2"), QRect(1920, 0, 1920, 1080), QStringLiteral("DP-2"));
        PhosphorScreens::ScreenManager screenMgr(
            PhosphorScreens::ScreenManagerConfig{.physicalScreenSource = &fake, .useGeometrySensors = false});
        screenMgr.start();

        PhosphorZones::AssignmentEntry autotile;
        autotile.mode = PhosphorZones::AssignmentEntry::Autotile;
        autotile.tilingAlgorithm = QStringLiteral("dwindle");
        m_layoutManager->setAssignmentEntryDirect(QStringLiteral("DP-2"), 0, QString(), autotile);

        QObject parent;
        auto* wta =
            new WindowTracker(m_layoutManager, m_zoneDetector, &screenMgr, m_settings, nullptr, nullptr, &parent);
        auto* registry = new PhosphorEngine::WindowRegistry(&parent);
        wta->setWindowRegistry(registry);
        for (const QString& instance : {QStringLiteral("snap"), QStringLiteral("tile"), QStringLiteral("home")}) {
            wta->setWindowMetadata(instance, QStringLiteral("wsroute"), QString(), QString(), QString(), 0, 0,
                                   QString(), 0, QVariantMap());
        }

        using namespace PhosphorRules;
        using namespace PhosphorEngineRules;
        Rule rule;
        rule.id = QUuid::createUuid();
        rule.enabled = true;
        rule.match = MatchExpression::makeLeaf(Field::AppId, Operator::AppIdMatches, QStringLiteral("wsroute"));
        RuleAction screenRoute;
        screenRoute.type = QString(ActionType::RouteToScreen);
        screenRoute.params.insert(QString(ActionParam::TargetScreenId), QStringLiteral("DP-1"));
        rule.actions = {workspaceRoute(QStringLiteral("Work")), screenRoute};
        RuleStore store(ConfigDefaults::rulesFilePath(), nullptr); // stack object: no QObject parent
        QVERIFY(store.addRule(rule));
        wta->setRuleStore(&store);
        wta->setWorkspaceRouteResolver(
            [](const QString&, const QString&, const QString& windowId, bool, QString* ownerScreenOut) {
                if (ownerScreenOut) {
                    *ownerScreenOut =
                        windowId.endsWith(QLatin1String("|home")) ? QStringLiteral("DP-1") : QStringLiteral("DP-2");
                }
                return 2;
            });
        const auto teardown = qScopeGuard([wta] {
            wta->setWorkspaceRouteResolver({});
            wta->setRuleStore(nullptr);
            wta->setWindowRegistry(nullptr);
        });

        // Snap channel. The window spawned on DP-2, the workspace owner, while
        // the RouteToScreen names DP-1: honouring the screen route would move
        // the window off the monitor its workspace lives on.
        const QString snapWindow = QStringLiteral("wsroute|snap");
        wta->setFrameGeometry(snapWindow, 2020, 100, 800, 600);
        QSignalSpy outputSpy(wta, &WindowTracker::windowOutputMoveExpected);
        QSignalSpy geomSpy(wta, &WindowTracker::applyGeometryRequested);
        QVERIFY(wta->applyOpenDesktopRouting(snapWindow, QStringLiteral("DP-2")));
        QVERIFY2(wta->applyOpenScreenRouting(snapWindow, QStringLiteral("DP-2")),
                 "the workspace owns the window's monitor");
        QCOMPARE(geomSpy.count(), 0);
        QCOMPARE(outputSpy.count(), 0);

        // Tiling channel. Spawned on DP-1, which the RouteToScreen names, but
        // the workspace owner is DP-2: the redirect goes there.
        bool matched = false;
        const QString tileWindow = QStringLiteral("wsroute|tile");
        QCOMPARE(wta->applyOpenRoutingForTiling(tileWindow, QStringLiteral("DP-1"), &matched), QStringLiteral("DP-2"));
        QVERIFY(matched);
        QCOMPARE(outputSpy.count(), 1);
        QCOMPARE(outputSpy.at(0).at(1).toString(), QStringLiteral("DP-2"));

        // The owner is the spawn screen: no redirect, still matched.
        bool homeMatched = false;
        QVERIFY(wta->applyOpenRoutingForTiling(QStringLiteral("wsroute|home"), QStringLiteral("DP-1"), &homeMatched)
                    .isEmpty());
        QVERIFY(homeMatched);
        QCOMPARE(outputSpy.count(), 1);
    }

    // ── Workspace move verb ──

    // A window no engine places moves the way KWin's own desktop move would:
    // ONE windowWorkspaceMoveRequested carrying both legs. Without the output
    // leg the window keeps its output. A sticky window is refused outright.
    void testMoveWindowToWorkspaceVerb_untrackedWindowRidesOneWorkspaceMove()
    {
        QSignalSpy workspaceSpy(m_wta, &WindowTracker::windowWorkspaceMoveRequested);
        const QString desktopId = QUuid::createUuid().toString(QUuid::WithoutBraces);

        const QString loose = QStringLiteral("looseapp|one");
        m_wta->moveWindowToWorkspaceVerb(loose, QStringLiteral("DP-2"), 3, desktopId, QString());
        QCOMPARE(workspaceSpy.count(), 1);
        const QList<QVariant> withOutput = workspaceSpy.at(0);
        QCOMPARE(withOutput.at(0).toString(), loose);
        QCOMPARE(withOutput.at(1).toString(), desktopId);
        QCOMPARE(withOutput.at(2).toInt(), 3);
        QCOMPARE(withOutput.at(3).toString(), QStringLiteral("DP-2"));

        m_wta->moveWindowToWorkspaceVerb(QStringLiteral("looseapp|two"), QStringLiteral("DP-2"), 3, desktopId,
                                         QString(), /*moveOutput=*/false);
        QCOMPARE(workspaceSpy.count(), 2);
        QVERIFY2(workspaceSpy.at(1).at(3).toString().isEmpty(), "no output leg: the window keeps its output");

        const QString sticky = QStringLiteral("looseapp|sticky");
        m_wta->service()->setWindowSticky(sticky, true);
        m_wta->moveWindowToWorkspaceVerb(sticky, QStringLiteral("DP-2"), 3, desktopId, QString());
        QCOMPARE(workspaceSpy.count(), 2);
    }

    // The workspace verb hands the move the screen it found the window held
    // on (C33). A minimized window on desktops 1 and 2 of DP-1 is adopted
    // into desktop 2 with no zone there, so the snap engine's reverse map
    // answers no screen for it while its desktop-1 store holds it. Moved to
    // DP-2, the move still knows it leaves DP-1 and arms the output-move
    // marker, so the effect does not tear the new placement down as a fresh
    // open when the window's output changes.
    void testMoveWindowToWorkspaceVerb_backgroundHolderKeepsItsSourceScreen()
    {
        // Per-desktop snap stores, as the daemon wires them.
        m_wta->service()->setSnapStateResolver(PhosphorPlacement::snapStateResolverFor(m_snapEngine));
        for (int desktop : {1, 2}) {
            m_layoutManager->assignLayout(m_screenId, desktop, QString(), m_testLayout);
            m_layoutManager->assignLayout(QStringLiteral("DP-2"), desktop, QString(), m_testLayout);
        }
        m_snapEngine->setCurrentDesktopForScreen(m_screenId, 1);
        m_snapEngine->setCurrentDesktopForScreen(QStringLiteral("DP-2"), 1);
        const QString w = QStringLiteral("app|background");
        m_snapEngine->commitSnap(w, m_zoneIds[0], m_screenId);
        m_snapEngine->setCurrentDesktopForScreen(m_screenId, 2);
        const auto onDesktopsOneAndTwo = [](const QString&) {
            PhosphorEngine::DesktopSpan span;
            span.known = true;
            span.desktops = {1, 2};
            return span;
        };
        QCOMPARE(m_snapEngine->reconcileDesktopMemberships(m_screenId, onDesktopsOneAndTwo).adopted.size(), 1);
        QVERIFY2(m_snapEngine->screenForTrackedWindow(w).isEmpty(),
                 "control: the adopted store in view holds no zone, so the reverse map names no screen");
        QCOMPARE(m_snapEngine->heldKeyForWindow(w).value_or(PhosphorEngine::PlacementStateKey{}).screenId, m_screenId);
        m_wta->service()->markSuspensionFloat(w);

        QSignalSpy markerSpy(m_wta, &WindowTracker::windowOutputMoveExpected);
        m_wta->moveWindowToWorkspaceVerb(w, QStringLiteral("DP-2"), 1, QString(), QStringLiteral("right"));

        QCOMPARE(m_snapEngine->heldKeyForWindow(w).value_or(PhosphorEngine::PlacementStateKey{}).screenId,
                 QStringLiteral("DP-2"));
        QCOMPARE(markerSpy.count(), 1);
    }

    // A tiled window on its way to its own workspace keeps its maximize. Onto
    // a desktop that snaps (snapping on, or the default layout on new
    // desktops), the snap engine takes it with no zone, so its frame stays
    // KWin's maximize. The ordinary verb lands a tiled window in the entry
    // zone (PlasmaZones#143).
    void testMoveWindowToOwnWorkspace_snapDestinationGivesNoZone()
    {
        class TilingStub : public StubPlacementEngine
        {
        public:
            using StubPlacementEngine::StubPlacementEngine;
            bool isWindowTiled(const QString& windowId) const override
            {
                return heldScreen.contains(windowId);
            }
        };
        // The entry zone of every crossing is the layout's first zone.
        class FirstZoneResolver : public PhosphorSnapEngine::IZoneAdjacencyResolver
        {
        public:
            QString zone;
            QString getAdjacentZone(const QString&, const QString&, const QString&) const override
            {
                return {};
            }
            QString getFirstZoneInDirection(const QString&, const QString&) const override
            {
                return zone;
            }
            QString getFirstZoneInDirectionOnDesktop(const QString&, const QString&, int) const override
            {
                return zone;
            }
        };

        const QString screen = QStringLiteral("DP-1");
        PhosphorScreens::FakePhysicalScreenSource fake;
        fake.addScreen(screen, QRect(0, 0, 1920, 1080), screen);
        PhosphorScreens::ScreenManager screenMgr(
            PhosphorScreens::ScreenManagerConfig{.physicalScreenSource = &fake, .useGeometrySensors = false});
        screenMgr.start();
        m_layoutManager->assignLayout(screen, 1, QString(), m_testLayout);
        m_layoutManager->assignLayout(screen, 2, QString(), m_testLayout);

        QObject parent;
        auto* wta =
            new WindowTracker(m_layoutManager, m_zoneDetector, &screenMgr, m_settings, nullptr, nullptr, &parent);
        const auto snap =
            std::make_unique<SnapEngine>(m_layoutManager, wta->service(), m_zoneDetector, nullptr, nullptr);
        snap->setEngineSettings(m_settings);
        wta->service()->setSnapState(snap->snapState());
        wta->service()->setSnapEngine(snap.get());
        wta->service()->setSnapStateResolver(PhosphorPlacement::snapStateResolverFor(snap.get()));
        TilingStub scroll;
        scroll.id = QStringLiteral("scrolling");
        wta->setEngines(snap.get(), nullptr, &scroll);
        FirstZoneResolver resolver;
        resolver.zone = m_zoneIds[0];
        snap->setZoneAdjacencyResolver(&resolver);
        const auto teardown = qScopeGuard([wta, &snap] {
            snap->setZoneAdjacencyResolver(nullptr);
            wta->setEngines(nullptr, nullptr, nullptr);
            wta->service()->setSnapEngine(nullptr);
            wta->service()->setSnapState(nullptr);
        });
        snap->setCurrentDesktopForScreen(screen, 1);
        const QString desktopId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QSignalSpy geomSpy(snap.get(), &SnapEngine::applyGeometryRequested);

        const QString moved = QStringLiteral("app|moved");
        scroll.heldScreen.insert(moved, screen);
        wta->moveWindowToWorkspaceVerb(moved, screen, 2, desktopId, QStringLiteral("down"), /*moveOutput=*/false,
                                       /*subjectOfVerb=*/false);
        QCOMPARE(geomSpy.count(), 1);
        QVERIFY2(!geomSpy.at(0).at(5).toString().isEmpty(), "control: the verb lands the window in a zone");
        QCOMPARE(snap->zoneForWindow(moved), m_zoneIds[0]);

        const QString own = QStringLiteral("app|own");
        scroll.heldScreen.insert(own, screen);
        wta->moveWindowToOwnWorkspace(own, screen, 2, desktopId, QStringLiteral("down"), /*moveOutput=*/false);
        QCOMPARE(scroll.handoffReleased.count(own), 1);
        QCOMPARE(geomSpy.count(), 1);
        QVERIFY(snap->isWindowTracked(own));
        QVERIFY(!snap->isFloating(own));
        QVERIFY(snap->zoneForWindow(own).isEmpty());
    }

    void testMoveWindowToOwnWorkspace_tilingDestinationKeepsTheMaximize_data()
    {
        QTest::addColumn<bool>("fromScroll");
        QTest::newRow("scrolling to autotile") << true;
        QTest::newRow("autotile to scrolling") << false;
    }

    // A window that its tiling engine maximized goes to its own workspace,
    // which another tiling engine runs. The move hands the maximize to that
    // engine for the arrival, so the window opens there maximized. The
    // ordinary verb hands nothing over (PlasmaZones#145).
    void testMoveWindowToOwnWorkspace_tilingDestinationKeepsTheMaximize()
    {
        QFETCH(bool, fromScroll);
        using Mode = PhosphorZones::AssignmentEntry::Mode;
        const QString screen = QStringLiteral("DP-1");
        PhosphorScreens::FakePhysicalScreenSource fake;
        fake.addScreen(screen, QRect(0, 0, 1920, 1080), screen);
        PhosphorScreens::ScreenManager screenMgr(
            PhosphorScreens::ScreenManagerConfig{.physicalScreenSource = &fake, .useGeometrySensors = false});
        screenMgr.start();

        QObject parent;
        auto* wta =
            new WindowTracker(m_layoutManager, m_zoneDetector, &screenMgr, m_settings, nullptr, nullptr, &parent);
        auto* scroll = new PhosphorScrollEngine::ScrollEngine(nullptr, nullptr, &parent);
        scroll->setScreenGeometryProviders(
            [](const QString&) {
                return QRect(0, 0, 1920, 1080);
            },
            [](const QString&) {
                return QRect(0, 0, 1920, 1080);
            });
        auto* autotile =
            new PhosphorTileEngine::AutotileEngine(nullptr, nullptr, nullptr, TestHelpers::testRegistry(), &parent);
        wta->setEngines(nullptr, autotile, scroll);
        const auto teardown = qScopeGuard([wta] {
            wta->setEngines(nullptr, nullptr, nullptr);
        });
        // The origin desktop 1 runs the source engine, and the own workspace
        // on desktop 2 runs the other one.
        wta->setContextModeResolver([fromScroll](const QString&, int desktop, const QString&) {
            return (desktop == 1) == fromScroll ? Mode::Scrolling : Mode::Autotile;
        });

        const QString control = QStringLiteral("app|control");
        const QString own = QStringLiteral("app|own");
        const QString desktopId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        // True when the source engine holds the window maximized to the edges.
        const auto openMaximized = [&](const QString& windowId) {
            if (fromScroll) {
                scroll->setCurrentDesktopForScreen(screen, 1);
                scroll->setActiveScreens({screen});
                scroll->windowOpened(windowId, screen, 0, 0);
                if (!QTest::qWaitFor([&] {
                        return scroll->isWindowTracked(windowId);
                    })) {
                    return false;
                }
                return scroll->toggleMaximizeToEdges(screen, windowId) && scroll->isMaximizedToEdges(windowId);
            }
            autotile->setCurrentDesktopForScreen(screen, 1);
            autotile->setAutotileScreens({screen});
            autotile->windowOpened(windowId, screen);
            if (!QTest::qWaitFor([&] {
                    return autotile->isWindowTracked(windowId);
                })) {
                return false;
            }
            return autotile->toggleMaximizeToEdges(screen, windowId) && autotile->isMaximizedToEdges(windowId);
        };
        // What the destination engine holds for the window's arrival.
        const auto arrivesMaximized = [&](const QString& windowId) {
            return fromScroll
                ? autotile->isMaximizedToEdges(windowId)
                : scroll->ownWorkspaceHoldJson(windowId).value(QLatin1String("maximizedToEdges")).toBool(false);
        };

        QVERIFY(openMaximized(control));
        wta->moveWindowToWorkspaceVerb(control, screen, 2, desktopId, QStringLiteral("down"), /*moveOutput=*/false,
                                       /*subjectOfVerb=*/false);
        // The scroll engine reads an empty hold for a window that it never took over, so this
        // fails only when the verb hands a maximize over.
        QVERIFY2(!arrivesMaximized(control), "control: the verb hands no maximize over");

        QVERIFY(openMaximized(own));
        wta->moveWindowToOwnWorkspace(own, screen, 2, desktopId, QStringLiteral("down"), /*moveOutput=*/false);
        QVERIFY(arrivesMaximized(own));

        // The arrival did not come, and the window moves on: the maximize
        // kept for it goes, so no later context opens the window maximized.
        wta->moveWindowToWorkspaceVerb(own, screen, 1, QString(), QStringLiteral("up"), /*moveOutput=*/false,
                                       /*subjectOfVerb=*/false);
        QVERIFY(!arrivesMaximized(own));
    }

    void testMoveWindowToOwnWorkspace_unplacedWindowKeepsTheMaximize_data()
    {
        QTest::addColumn<bool>("toScroll");
        QTest::newRow("to autotile") << false;
        QTest::newRow("to scrolling") << true;
    }

    // A window that maps maximized takes its own workspace before any engine
    // adopts it. The tiling engine that runs the own workspace takes the
    // maximize for the arrival, so its adoption does not end the maximize and
    // with it the own workspace. The ordinary verb hands no maximize over,
    // and neither does a move of a window that is not maximized.
    void testMoveWindowToOwnWorkspace_unplacedWindowKeepsTheMaximize()
    {
        QFETCH(bool, toScroll);
        using Mode = PhosphorZones::AssignmentEntry::Mode;
        const QString screen = QStringLiteral("DP-1");
        PhosphorScreens::FakePhysicalScreenSource fake;
        fake.addScreen(screen, QRect(0, 0, 1920, 1080), screen);
        PhosphorScreens::ScreenManager screenMgr(
            PhosphorScreens::ScreenManagerConfig{.physicalScreenSource = &fake, .useGeometrySensors = false});
        screenMgr.start();

        QObject parent;
        auto* wta =
            new WindowTracker(m_layoutManager, m_zoneDetector, &screenMgr, m_settings, nullptr, nullptr, &parent);
        auto* autotile =
            new PhosphorTileEngine::AutotileEngine(nullptr, nullptr, nullptr, TestHelpers::testRegistry(), &parent);
        auto* scroll = new PhosphorScrollEngine::ScrollEngine(nullptr, nullptr, &parent);
        scroll->setScreenGeometryProviders(
            [](const QString&) {
                return QRect(0, 0, 1920, 1080);
            },
            [](const QString&) {
                return QRect(0, 0, 1920, 1080);
            });
        PhosphorEngine::WindowRegistry registry;
        wta->setWindowRegistry(&registry);
        wta->setEngines(nullptr, autotile, scroll);
        const auto teardown = qScopeGuard([wta] {
            wta->setEngines(nullptr, nullptr, nullptr);
            wta->setWindowRegistry(nullptr);
        });
        // The own workspace on desktop 2 autotiles or scrolls.
        wta->setContextModeResolver([toScroll](const QString&, int, const QString&) {
            return toScroll ? Mode::Scrolling : Mode::Autotile;
        });
        const QString desktopId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        // A new window that no engine has adopted yet.
        const auto mapWindow = [&](const QString& instance, bool maximized) {
            PhosphorEngine::WindowMetadata meta;
            meta.appId = QStringLiteral("app");
            meta.isMaximized = maximized;
            registry.upsert(instance, meta);
            return QStringLiteral("app|") + instance;
        };
        // What the destination engine holds for the window's arrival.
        const auto arrivesMaximized = [&](const QString& windowId) {
            return toScroll
                ? scroll->ownWorkspaceHoldJson(windowId).value(QLatin1String("maximizedToEdges")).toBool(false)
                : autotile->isMaximizedToEdges(windowId);
        };

        const QString control = mapWindow(QStringLiteral("control"), true);
        wta->moveWindowToWorkspaceVerb(control, screen, 2, desktopId, QStringLiteral("down"), /*moveOutput=*/false,
                                       /*subjectOfVerb=*/false);
        QVERIFY2(!arrivesMaximized(control), "control: the verb hands no maximize over");

        const QString plain = mapWindow(QStringLiteral("plain"), false);
        wta->moveWindowToOwnWorkspace(plain, screen, 2, desktopId, QStringLiteral("down"), /*moveOutput=*/false);
        QVERIFY2(!arrivesMaximized(plain), "a window that is not maximized arrives as it is");

        const QString own = mapWindow(QStringLiteral("own"), true);
        wta->moveWindowToOwnWorkspace(own, screen, 2, desktopId, QStringLiteral("down"), /*moveOutput=*/false);
        QVERIFY(arrivesMaximized(own));
        // Only the engine that runs the own workspace keeps the maximize.
        QVERIFY(toScroll ? !autotile->isMaximizedToEdges(own) : scroll->ownWorkspaceHoldJson(own).isEmpty());
        // That engine adopts the window on the own workspace maximized to the
        // edges.
        if (toScroll) {
            scroll->setCurrentDesktopForScreen(screen, 2);
            scroll->setActiveScreens({screen});
            scroll->windowOpened(own, screen, 0, 0);
            QVERIFY(QTest::qWaitFor([&] {
                return scroll->isWindowTracked(own);
            }));
            QVERIFY(scroll->isMaximizedToEdges(own));
        } else {
            autotile->setCurrentDesktopForScreen(screen, 2);
            autotile->setAutotileScreens({screen});
            autotile->windowOpened(own, screen);
            QVERIFY(QTest::qWaitFor([&] {
                return autotile->isWindowTracked(own);
            }));
            QVERIFY(autotile->isMaximizedToEdges(own));
        }

        // The arrival does not come, and the window moves on: the maximize
        // kept for it goes.
        const QString gone = mapWindow(QStringLiteral("gone"), true);
        wta->moveWindowToOwnWorkspace(gone, screen, 2, desktopId, QStringLiteral("down"), /*moveOutput=*/false);
        QVERIFY(arrivesMaximized(gone));
        wta->moveWindowToWorkspaceVerb(gone, screen, 1, QString(), QStringLiteral("up"), /*moveOutput=*/false,
                                       /*subjectOfVerb=*/false);
        QVERIFY(!arrivesMaximized(gone));
    }

    void testMoveWindowToOwnWorkspace_snapSourceKeepsMaximizeAndZone_data()
    {
        QTest::addColumn<bool>("toScroll");
        QTest::newRow("snapping to autotile") << false;
        QTest::newRow("snapping to scrolling") << true;
    }

    // A snapped window that KWin maximized goes to its own workspace, which a
    // tiling engine runs. The move hands the maximize to that engine for the
    // arrival, and the snap engine keeps the zone that the window leaves. The
    // return to the desktop it left takes that zone back, not the entry zone
    // of the crossing. The ordinary verb hands no maximize over.
    void testMoveWindowToOwnWorkspace_snapSourceKeepsMaximizeAndZone()
    {
        QFETCH(bool, toScroll);
        using Mode = PhosphorZones::AssignmentEntry::Mode;
        const QString screen = QStringLiteral("DP-1");
        PhosphorScreens::FakePhysicalScreenSource fake;
        fake.addScreen(screen, QRect(0, 0, 1920, 1080), screen);
        PhosphorScreens::ScreenManager screenMgr(
            PhosphorScreens::ScreenManagerConfig{.physicalScreenSource = &fake, .useGeometrySensors = false});
        screenMgr.start();
        m_layoutManager->assignLayout(screen, 1, QString(), m_testLayout);

        QObject parent;
        auto* wta =
            new WindowTracker(m_layoutManager, m_zoneDetector, &screenMgr, m_settings, nullptr, nullptr, &parent);
        const auto snap =
            std::make_unique<SnapEngine>(m_layoutManager, wta->service(), m_zoneDetector, nullptr, nullptr);
        snap->setEngineSettings(m_settings);
        wta->service()->setSnapState(snap->snapState());
        wta->service()->setSnapEngine(snap.get());
        wta->service()->setSnapStateResolver(PhosphorPlacement::snapStateResolverFor(snap.get()));
        auto* autotile =
            new PhosphorTileEngine::AutotileEngine(nullptr, nullptr, nullptr, TestHelpers::testRegistry(), &parent);
        auto* scroll = new PhosphorScrollEngine::ScrollEngine(nullptr, nullptr, &parent);
        PhosphorEngine::WindowRegistry registry;
        wta->setWindowRegistry(&registry);
        wta->setEngines(snap.get(), autotile, scroll);
        const auto teardown = qScopeGuard([wta] {
            wta->setEngines(nullptr, nullptr, nullptr);
            wta->setWindowRegistry(nullptr);
            wta->service()->setSnapEngine(nullptr);
            wta->service()->setSnapState(nullptr);
        });
        // The origin desktop 1 snaps, and the own workspace on desktop 2
        // autotiles or scrolls.
        wta->setContextModeResolver([toScroll](const QString&, int desktop, const QString&) {
            if (desktop == 1) {
                return Mode::Snapping;
            }
            return toScroll ? Mode::Scrolling : Mode::Autotile;
        });
        snap->setCurrentDesktopForScreen(screen, 1);
        const QString desktopId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        // A window snapped to the second zone, which KWin then maximized.
        const auto openSnappedMaximized = [&](const QString& instance) {
            PhosphorEngine::WindowMetadata meta;
            meta.appId = QStringLiteral("app");
            meta.isMaximized = true;
            registry.upsert(instance, meta);
            const QString windowId = QStringLiteral("app|") + instance;
            snap->commitSnap(windowId, m_zoneIds[1], screen);
            return windowId;
        };
        // What the destination engine holds for the window's arrival.
        const auto arrivesMaximized = [&](const QString& windowId) {
            return toScroll
                ? scroll->ownWorkspaceHoldJson(windowId).value(QLatin1String("maximizedToEdges")).toBool(false)
                : autotile->isMaximizedToEdges(windowId);
        };

        const QString control = openSnappedMaximized(QStringLiteral("control"));
        QCOMPARE(snap->zoneForWindow(control), m_zoneIds[1]);
        wta->moveWindowToWorkspaceVerb(control, screen, 2, desktopId, QStringLiteral("down"), /*moveOutput=*/false,
                                       /*subjectOfVerb=*/false);
        QVERIFY2(!arrivesMaximized(control), "control: the verb hands no maximize over");

        const QString own = openSnappedMaximized(QStringLiteral("own"));
        // What the daemon's hold handler does before the move. The handler
        // names the window by its instance id, which the nested KWin rows
        // cover.
        snap->holdForOwnWorkspace(own);
        wta->moveWindowToOwnWorkspace(own, screen, 2, desktopId, QStringLiteral("down"), /*moveOutput=*/false);
        QVERIFY(arrivesMaximized(own));
        QVERIFY2(!snap->ownWorkspaceHoldJson(own).isEmpty(), "the release on the trip out keeps the hold");

        // The return from the tiling desktop names the entry zone of the crossing.
        PhosphorEngine::IPlacementEngine::HandoffContext back;
        back.windowId = own;
        back.toScreenId = screen;
        back.toDesktop = 1;
        back.fromEngineId = toScroll ? QStringLiteral("scrolling") : QStringLiteral("autotile");
        back.sourceZoneIds = {m_zoneIds[0]};
        snap->handoffReceive(back);
        QCOMPARE(snap->zoneForWindow(own), m_zoneIds[1]);
        QVERIFY2(snap->ownWorkspaceHoldJson(own).isEmpty(), "the return takes the hold back");
    }

    // A snapped window goes to its own workspace, which snaps too. The window
    // arrives with no zone, and the state of the own workspace keeps none of
    // the zone that it left. The return takes that zone back from the hold.
    void testMoveWindowToOwnWorkspace_snapToSnapCarriesNoZone()
    {
        const QString screen = QStringLiteral("DP-1");
        PhosphorScreens::FakePhysicalScreenSource fake;
        fake.addScreen(screen, QRect(0, 0, 1920, 1080), screen);
        PhosphorScreens::ScreenManager screenMgr(
            PhosphorScreens::ScreenManagerConfig{.physicalScreenSource = &fake, .useGeometrySensors = false});
        screenMgr.start();
        m_layoutManager->assignLayout(screen, 1, QString(), m_testLayout);
        m_layoutManager->assignLayout(screen, 2, QString(), m_testLayout);

        QObject parent;
        auto* wta =
            new WindowTracker(m_layoutManager, m_zoneDetector, &screenMgr, m_settings, nullptr, nullptr, &parent);
        const auto snap =
            std::make_unique<SnapEngine>(m_layoutManager, wta->service(), m_zoneDetector, nullptr, nullptr);
        snap->setEngineSettings(m_settings);
        wta->service()->setSnapState(snap->snapState());
        wta->service()->setSnapEngine(snap.get());
        wta->service()->setSnapStateResolver(PhosphorPlacement::snapStateResolverFor(snap.get()));
        wta->setEngines(snap.get(), nullptr, nullptr);
        const auto teardown = qScopeGuard([wta] {
            wta->setEngines(nullptr, nullptr, nullptr);
            wta->service()->setSnapEngine(nullptr);
            wta->service()->setSnapState(nullptr);
        });
        snap->setCurrentDesktopForScreen(screen, 1);
        const QString desktopId = QUuid::createUuid().toString(QUuid::WithoutBraces);

        const QString control = QStringLiteral("app|control");
        snap->commitSnap(control, m_zoneIds[1], screen);
        wta->moveWindowToWorkspaceVerb(control, screen, 2, desktopId, QStringLiteral("down"), /*moveOutput=*/false,
                                       /*subjectOfVerb=*/false);
        QVERIFY2(!snap->zoneForWindow(control).isEmpty(), "control: the verb lands the window in a zone");

        const QString own = QStringLiteral("app|own");
        snap->commitSnap(own, m_zoneIds[1], screen);
        snap->holdForOwnWorkspace(own);
        wta->moveWindowToOwnWorkspace(own, screen, 2, desktopId, QStringLiteral("down"), /*moveOutput=*/false);
        QCOMPARE(snap->heldKeyForWindow(own).value_or(PhosphorEngine::PlacementStateKey{}).desktop, 2);
        QVERIFY(snap->zoneForWindow(own).isEmpty());
        QVERIFY(!snap->ownWorkspaceHoldJson(own).isEmpty());

        // The controller's return is the ordinary verb. The window is free
        // on its own workspace, and the hold gives it the zone it left.
        wta->moveWindowToWorkspaceVerb(own, screen, 1, QString(), QStringLiteral("up"), /*moveOutput=*/false,
                                       /*subjectOfVerb=*/false);
        QCOMPARE(snap->heldKeyForWindow(own).value_or(PhosphorEngine::PlacementStateKey{}).desktop, 1);
        QCOMPARE(snap->zoneForWindow(own), m_zoneIds[1]);
        QVERIFY(snap->ownWorkspaceHoldJson(own).isEmpty());
    }

    // The hold of a snapped window outlives its arrival on its own workspace,
    // round-trips through its JSON, and ends on a drop. A desktop
    // removal moves the desktop it names.
    void testSnapOwnWorkspaceHold_outlivesTheTripOutAndRoundTrips()
    {
        const QString screen = m_screenId;
        m_wta->service()->setSnapStateResolver(PhosphorPlacement::snapStateResolverFor(m_snapEngine));
        m_snapEngine->setCurrentDesktopForScreen(screen, 2);
        const QString own = QStringLiteral("app|own-hold");
        m_snapEngine->commitSnap(own, m_zoneIds[1], screen);
        m_snapEngine->holdForOwnWorkspace(own);
        const QJsonObject json = m_snapEngine->ownWorkspaceHoldJson(own);
        QCOMPARE(json.value(QLatin1String("desktop")).toInt(), 2);
        QCOMPARE(json.value(QLatin1String("zones")).toArray(), QJsonArray{m_zoneIds[1]});

        // The trip out lands on desktop 3 with no zone, and keeps the hold.
        PhosphorEngine::IPlacementEngine::HandoffContext out;
        out.windowId = own;
        out.toScreenId = screen;
        out.toDesktop = 3;
        out.fromEngineId = QStringLiteral("snap");
        m_snapEngine->handoffReceive(out);
        QVERIFY(m_snapEngine->zoneForWindow(own).isEmpty());
        QCOMPARE(m_snapEngine->ownWorkspaceHoldJson(own), json);

        m_snapEngine->dropOwnWorkspaceHold(own);
        QVERIFY(m_snapEngine->ownWorkspaceHoldJson(own).isEmpty());
        m_snapEngine->restoreOwnWorkspaceHold(own, json);
        QCOMPARE(m_snapEngine->ownWorkspaceHoldJson(own), json);

        // Desktop 1 goes, so desktop 2 is desktop 1 now.
        m_snapEngine->renumberDesktopsAfterRemoval(1);
        QCOMPARE(m_snapEngine->ownWorkspaceHoldJson(own).value(QLatin1String("desktop")).toInt(), 1);
        m_snapEngine->setCurrentDesktopForScreen(screen, 1);

        PhosphorEngine::IPlacementEngine::HandoffContext back;
        back.windowId = own;
        back.toScreenId = screen;
        back.toDesktop = 1;
        back.fromEngineId = QStringLiteral("snap");
        back.sourceZoneIds = {m_zoneIds[0]};
        m_snapEngine->handoffReceive(back);
        QCOMPARE(m_snapEngine->zoneForWindow(own), m_zoneIds[1]);
        QVERIFY(m_snapEngine->ownWorkspaceHoldJson(own).isEmpty());

        // A window that closes away has no return to wait for.
        m_snapEngine->restoreOwnWorkspaceHold(own, json);
        QVERIFY(!m_snapEngine->ownWorkspaceHoldJson(own).isEmpty());
        m_snapEngine->pruneStaleWindows({own, QStringLiteral("app|other")});
        QVERIFY2(!m_snapEngine->ownWorkspaceHoldJson(own).isEmpty(), "a live window keeps its hold");
        m_snapEngine->pruneStaleWindows({QStringLiteral("app|other")});
        QVERIFY(m_snapEngine->ownWorkspaceHoldJson(own).isEmpty());
    }

    // The layout of the desktop that the window left changes while the
    // window is on its own workspace. The return does not put the window into
    // a zone of the old layout, which that desktop no longer shows. It lands
    // where the crossing names, and the hold is gone. A second trip replaces
    // the hold of the first.
    /// The workspace controller names a window by its bare instance id. The
    /// registry does not know a window that closed while the daemon was down,
    /// so each engine must still find the hold that it restored for that
    /// window under its full id: to save it again, and to drop it.
    void testOwnWorkspaceHold_bareInstanceIdFindsARestoredHold()
    {
        QObject parent;
        auto* const autotile =
            new PhosphorTileEngine::AutotileEngine(nullptr, nullptr, nullptr, TestHelpers::testRegistry(), &parent);
        auto* const scroll = new PhosphorScrollEngine::ScrollEngine(nullptr, nullptr, &parent);
        const QString instance = QStringLiteral("closed-while-down");
        const QString full = QStringLiteral("org.example.gone|") + instance;
        QJsonObject restored;
        restored[QLatin1String("id")] = full;
        restored[QLatin1String("screen")] = m_screenId;
        restored[QLatin1String("desktop")] = 1;
        restored[QLatin1String("activity")] = QString();
        restored[QLatin1String("zones")] = QJsonArray{m_zoneIds[0]};
        restored[QLatin1String("order")] = QJsonArray{full};
        for (PhosphorEngine::PlacementEngineBase* engine :
             std::initializer_list<PhosphorEngine::PlacementEngineBase*>{m_snapEngine, autotile, scroll}) {
            engine->restoreOwnWorkspaceHold(instance, restored);
            QCOMPARE(engine->ownWorkspaceHoldJson(full).value(QLatin1String("id")).toString(), full);
            QVERIFY2(!engine->ownWorkspaceHoldJson(instance).isEmpty(), qPrintable(engine->engineId()));
            engine->dropOwnWorkspaceHold(instance);
            QVERIFY2(engine->ownWorkspaceHoldJson(full).isEmpty(), qPrintable(engine->engineId()));
        }
    }

    /// The identifier of an output flips between its bare and its
    /// connector-qualified spelling when a monitor of the same model connects
    /// or leaves. The snap engine moves its own-workspace holds on that output
    /// to the new id. The workspace controller moves the other engines' holds
    /// through their codecs, and no other field of a hold changes.
    void testOwnWorkspaceHold_followsARenamedScreen_data()
    {
        QTest::addColumn<QString>("origin");
        QTest::addColumn<QString>("expected");
        QTest::addColumn<QString>("oldId");
        QTest::addColumn<QString>("newId");
        const QString bare = QStringLiteral("PZTEST:Twin:1");
        const QString renamed = QStringLiteral("PZTEST:Twin:1/DP-2");
        QTest::newRow("output") << bare << renamed << bare << renamed;
        QTest::newRow("virtual screen") << QStringLiteral("PZTEST:Twin:1/vs:1") << renamed + QStringLiteral("/vs:1")
                                        << bare << renamed;
        QTest::newRow("another output") << QStringLiteral("PZTEST:Other:2") << QStringLiteral("PZTEST:Other:2") << bare
                                        << renamed;
        QTest::newRow("same prefix") << QStringLiteral("PZTEST:Twin:10") << QStringLiteral("PZTEST:Twin:10") << bare
                                     << renamed;
        QTest::newRow("qualified to bare") << QStringLiteral("PZTEST:Twin:1/DP-2") << QStringLiteral("PZTEST:Twin:1")
                                           << QStringLiteral("PZTEST:Twin:1/DP-2") << QStringLiteral("PZTEST:Twin:1");
        QTest::newRow("qualified to bare, virtual screen")
            << QStringLiteral("PZTEST:Twin:1/DP-2/vs:1") << QStringLiteral("PZTEST:Twin:1/vs:1")
            << QStringLiteral("PZTEST:Twin:1/DP-2") << QStringLiteral("PZTEST:Twin:1");
    }
    void testOwnWorkspaceHold_followsARenamedScreen()
    {
        QFETCH(QString, origin);
        QFETCH(QString, expected);
        QFETCH(QString, oldId);
        QFETCH(QString, newId);
        QObject parent;
        auto* const autotile =
            new PhosphorTileEngine::AutotileEngine(nullptr, nullptr, nullptr, TestHelpers::testRegistry(), &parent);
        auto* const scroll = new PhosphorScrollEngine::ScrollEngine(nullptr, nullptr, &parent);
        const QString full = QStringLiteral("org.example.away|twin-away");
        QJsonObject restored;
        restored[QLatin1String("id")] = full;
        restored[QLatin1String("screen")] = origin;
        restored[QLatin1String("desktop")] = 1;
        restored[QLatin1String("activity")] = QString();
        restored[QLatin1String("zones")] = QJsonArray{m_zoneIds[0]};
        restored[QLatin1String("order")] = QJsonArray{full};
        restored[QLatin1String("leftAnchor")] = QStringLiteral("org.example.left|left");
        restored[QLatin1String("tileIndex")] = 1;
        restored[QLatin1String("maximizedToEdges")] = true;
        m_snapEngine->restoreOwnWorkspaceHold(full, restored);
        autotile->restoreOwnWorkspaceHold(full, restored);
        scroll->restoreOwnWorkspaceHold(full, restored);
        const auto drop = qScopeGuard([this, full] {
            m_snapEngine->dropOwnWorkspaceHold(full);
        });
        const QList<PhosphorEngine::PlacementEngineBase*> engines{m_snapEngine, autotile, scroll};
        QList<QJsonObject> before;
        for (PhosphorEngine::PlacementEngineBase* engine : engines) {
            before.append(engine->ownWorkspaceHoldJson(full));
            QCOMPARE(before.last().value(QLatin1String("screen")).toString(), origin);
        }

        m_snapEngine->renameScreen(oldId, newId);
        // The tiling engines' holds go out and come back under the new id,
        // as the workspace controller moves them.
        for (PhosphorEngine::PlacementEngineBase* engine :
             {static_cast<PhosphorEngine::PlacementEngineBase*>(autotile),
              static_cast<PhosphorEngine::PlacementEngineBase*>(scroll)}) {
            QJsonObject hold = engine->ownWorkspaceHoldJson(full);
            const QString screen =
                PhosphorEngine::screenIdAfterRename(hold.value(QLatin1String("screen")).toString(), oldId, newId);
            if (!screen.isEmpty()) {
                hold[QLatin1String("screen")] = screen;
                engine->restoreOwnWorkspaceHold(full, hold);
            }
        }
        // Only the screen changes. Every other field of each hold stays.
        for (qsizetype i = 0; i < engines.size(); ++i) {
            QJsonObject expectedHold = before.at(i);
            expectedHold[QLatin1String("screen")] = expected;
            QCOMPARE(engines.at(i)->ownWorkspaceHoldJson(full), expectedHold);
        }
    }

    void testSnapOwnWorkspaceHold_returnRefusesZonesOfAnotherLayout()
    {
        const QString screen = m_screenId;
        m_wta->service()->setSnapStateResolver(PhosphorPlacement::snapStateResolverFor(m_snapEngine));
        m_layoutManager->assignLayout(screen, 2, QString(), m_testLayout);
        m_snapEngine->setCurrentDesktopForScreen(screen, 2);
        const QString own = QStringLiteral("app|own-layout");
        m_snapEngine->commitSnap(own, m_zoneIds[1], screen);
        m_snapEngine->holdForOwnWorkspace(own);
        // The window is free at its next trip, so that trip holds nothing.
        m_snapEngine->uncommitSnap(own);
        m_snapEngine->holdForOwnWorkspace(own);
        QVERIFY2(m_snapEngine->ownWorkspaceHoldJson(own).isEmpty(), "a trip replaces the hold of the trip before");
        m_snapEngine->commitSnap(own, m_zoneIds[2], screen);
        m_snapEngine->holdForOwnWorkspace(own);
        QCOMPARE(m_snapEngine->ownWorkspaceHoldJson(own).value(QLatin1String("zones")).toArray(),
                 QJsonArray{m_zoneIds[2]});

        PhosphorEngine::IPlacementEngine::HandoffContext out;
        out.windowId = own;
        out.toScreenId = screen;
        out.toDesktop = 3;
        out.fromEngineId = QStringLiteral("snap");
        m_snapEngine->handoffReceive(out);

        PhosphorZones::Layout* other = createTestLayout(3, m_layoutManager);
        m_layoutManager->addLayout(other);
        m_layoutManager->assignLayout(screen, 2, QString(), other);
        const QString entry = other->zones().first()->id().toString();

        PhosphorEngine::IPlacementEngine::HandoffContext back;
        back.windowId = own;
        back.toScreenId = screen;
        back.toDesktop = 2;
        back.fromEngineId = QStringLiteral("snap");
        back.sourceZoneIds = {entry};
        m_snapEngine->handoffReceive(back);
        QCOMPARE(m_snapEngine->zoneForWindow(own), entry);
        QVERIFY(m_snapEngine->ownWorkspaceHoldJson(own).isEmpty());
    }

    // ── Per-output desktops report ──

    // The effect's mode report is cached and relayed in-process once per
    // change: a repeat of the cached value is dropped, so the workspace gate
    // is not re-run for nothing.
    void testReportPerOutputDesktopsMode_cachesAndRelaysChangesOnly()
    {
        QVERIFY(!m_wta->perOutputDesktopsMode().has_value());
        QSignalSpy relaySpy(m_wta->lifecycleRelay(), &WindowLifecycleRelay::perOutputDesktopsModeReported);

        m_wta->reportPerOutputDesktopsMode(true);
        QVERIFY(m_wta->perOutputDesktopsMode() == std::optional<bool>(true));
        QCOMPARE(relaySpy.count(), 1);
        QCOMPARE(relaySpy.at(0).at(0).toBool(), true);

        m_wta->reportPerOutputDesktopsMode(true);
        QCOMPARE(relaySpy.count(), 1);

        m_wta->reportPerOutputDesktopsMode(false);
        QVERIFY(m_wta->perOutputDesktopsMode() == std::optional<bool>(false));
        QCOMPARE(relaySpy.count(), 2);
        QCOMPARE(relaySpy.at(1).at(0).toBool(), false);
    }

private:
    struct ResolverCall
    {
        QString entryId;
        QString name;
        QString windowId;
        bool moveOutput = false;
    };
    struct ResolverAnswer
    {
        int desktop = 0;
        QString ownerScreen;
    };

    /// A fake workspace resolver on the fixture adaptor: records every call in
    /// @p calls and answers what @p answer returns for the window. The caller
    /// clears it again with a scope guard, since @p calls lives on its stack.
    void installResolver(QList<ResolverCall>& calls, std::function<ResolverAnswer(const QString&)> answer)
    {
        m_wta->setWorkspaceRouteResolver(
            [&calls, answer = std::move(answer)](const QString& entryId, const QString& name, const QString& windowId,
                                                 bool moveOutput, QString* ownerScreenOut) {
                calls.append(ResolverCall{entryId, name, windowId, moveOutput});
                const ResolverAnswer a = answer(windowId);
                if (ownerScreenOut) {
                    *ownerScreenOut = a.ownerScreen;
                }
                return a.desktop;
            });
    }

    static PhosphorRules::RuleAction workspaceRoute(const QString& name, const QString& entryId = QString())
    {
        PhosphorRules::RuleAction action;
        action.type = QString(PhosphorEngineRules::ActionType::RouteToWorkspace);
        action.params.insert(QString(PhosphorEngineRules::ActionParam::TargetWorkspaceName), name);
        if (!entryId.isNull()) {
            action.params.insert(QString(PhosphorEngineRules::ActionParam::TargetWorkspaceId), entryId);
        }
        return action;
    }

    static PhosphorRules::RuleAction desktopRoute(int desktop)
    {
        PhosphorRules::RuleAction action;
        action.type = QString(PhosphorEngineRules::ActionType::RouteToDesktop);
        action.params.insert(QString(PhosphorEngineRules::ActionParam::TargetDesktop), desktop);
        return action;
    }
};

QTEST_MAIN(TestWtaRouting)
#include "test_wta_routing.moc"
