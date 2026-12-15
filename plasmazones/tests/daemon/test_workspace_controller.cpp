// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// WorkspaceController against a real reconciler, a real window registry, a
// real ScreenManager over synthetic outputs and a VirtualDesktopManager fed
// desktop lists directly (no KWin, no D-Bus). Covers the adoption gate and
// its timeout, the census across desktop-list changes, the desktop-switch OSD
// suppression around snap-back, the RouteToWorkspace resolver, screen
// removal, first adoption by window location, and the strip stash of a
// workspace moved to another monitor.

#include <PhosphorPaths/SuiteDirectories.h>
#include <PhosphorEngineRuntime/WorkspaceController.h>
#include "common/engineruntimenamespace.h"

#include <PhosphorEngineRuntime/ShortcutManager.h>

#include <PhosphorEngine/WindowRegistry.h>
#include <PhosphorScreens/Manager.h>
#include <PhosphorWorkspaces/VirtualDesktopManager.h>
#include <PhosphorWorkspaces/WorkspaceReconciler.h>

#include "FakePhysicalScreenSource.h"
#include <PhosphorEngineRuntime/ConfigDefaults.h>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>
#include <QUuid>

#include <memory>

using PlasmaZones::WorkspaceController;

namespace {

/// Commits desktop lists and replays a desktop backend's change signals the
/// way the manager receives them.
class ListDriver : public PhosphorWorkspaces::VirtualDesktopManager
{
public:
    using VirtualDesktopManager::DesktopEntry;

    void commit(const QStringList& ids, const QStringList& names = {})
    {
        QList<DesktopEntry> entries;
        for (int i = 0; i < ids.size(); ++i) {
            entries.append(DesktopEntry{i, ids.at(i), names.value(i)});
        }
        QVERIFY(commitDesktopList(entries, ids.value(0), 1));
    }
    void removed(const QString& desktopId)
    {
        QVERIFY(QMetaObject::invokeMethod(this, "onSourceDesktopRemoved", Q_ARG(QString, desktopId)));
    }
    void count(int count)
    {
        QVERIFY(QMetaObject::invokeMethod(this, "onSourceCountChanged", Q_ARG(int, count)));
    }
};

PhosphorEngine::WindowMetadata onDesktop(int desktop)
{
    PhosphorEngine::WindowMetadata meta;
    meta.virtualDesktop = desktop;
    meta.virtualDesktops = {desktop};
    meta.isSticky = false;
    return meta;
}

/// One world per test: outputs, screen manager, desktops, registry and the
/// controller under test. Ledger and debounce timings are shortened.
struct World
{
    PhosphorScreens::FakePhysicalScreenSource screens;
    std::unique_ptr<PhosphorScreens::ScreenManager> screenManager;
    ListDriver vdm;
    PhosphorEngine::WindowRegistry registry;
    std::unique_ptr<WorkspaceController> controller;

    void addScreen(const QString& id, int x)
    {
        screens.addScreen(id, QRect(x, 0, 1920, 1080), id);
    }
    void build()
    {
        screenManager = std::make_unique<PhosphorScreens::ScreenManager>(
            PhosphorScreens::ScreenManagerConfig{.physicalScreenSource = &screens, .useGeometrySensors = false});
        screenManager->start();
        controller = std::make_unique<WorkspaceController>(&vdm, &registry, screenManager.get());
        controller->reconciler().setTimeouts(/*ledgerTimeoutMs=*/400, /*destroyDebounceMs=*/50);
    }
    PhosphorWorkspaces::WorkspaceReconciler& reconciler()
    {
        return controller->reconciler();
    }
    /// A screen-id rename as the daemon delivers it: its own handler re-keys
    /// the manager's row first, then the screen manager announces the rename.
    void renameScreen(const QString& from, const QString& to)
    {
        vdm.renameScreen(from, to);
        screens.setIdentifier(from, to);
        Q_EMIT screenManager->screenIdentifierChanged(from, to);
    }
};

const QString ScreenA = QStringLiteral("PZTEST:A:1");
const QString ScreenB = QStringLiteral("PZTEST:B:2");

/// One output with desktops d1 and d2, the own-workspace option for
/// fullscreen windows on, and hold codecs that record what they get.
/// enter() sends the fullscreen window "w" from d1 to its own workspace d2.
struct OwnWorkspaceWorld
{
    // Before the world: the controller's codecs read them until it goes.
    QJsonObject holds; ///< what the export gives for "w", per engine
    QList<QJsonObject> imports;
    World world;
    std::unique_ptr<QSignalSpy> moves;

    bool enter()
    {
        world.addScreen(ScreenA, 0);
        // d1 holds a second window, so the fullscreen one is not alone there,
        // and d2 is the trailing empty an own workspace takes.
        world.vdm.commit({QStringLiteral("d1"), QStringLiteral("d2")});
        world.registry.upsert(QStringLiteral("other"), onDesktop(1));
        world.build();
        world.controller->setOwnWorkspaceOptions(/*fullscreen=*/true, /*maximized=*/false, /*borderless=*/false);
        PhosphorEngine::WindowRegistry* const registry = &world.registry;
        world.controller->setOwnWorkspaceStateProvider([registry](const QString& instanceId) {
            WorkspaceController::OwnWorkspaceWindowState state;
            const auto meta = registry->metadata(instanceId);
            state.fullscreen = meta && meta->isFullscreen.value_or(false);
            return state;
        });
        world.controller->setOwnWorkspaceHoldCodec(
            [this](const QString& instanceId) {
                return instanceId == QStringLiteral("w") ? holds : QJsonObject();
            },
            [this](const QString&, const QJsonObject& imported) {
                imports.append(imported);
            });
        world.controller->start();
        world.vdm.updateScreenDesktop(ScreenA, 1);
        if (!world.reconciler().isAdopted()) {
            return false;
        }
        QTest::qWait(150);

        moves =
            std::make_unique<QSignalSpy>(world.controller.get(), &WorkspaceController::windowWorkspaceMoveRequested);
        PhosphorEngine::WindowMetadata fullscreen = onDesktop(1);
        fullscreen.isFullscreen = true;
        world.registry.upsert(QStringLiteral("w"), fullscreen);
        if (!QTest::qWaitFor(
                [this] {
                    return !moves->isEmpty();
                },
                1000)
            || moves->last().at(2).toInt() != 2) {
            return false;
        }
        // The window and the output are on the own workspace.
        fullscreen.virtualDesktop = 2;
        fullscreen.virtualDesktops = {2};
        world.registry.upsert(QStringLiteral("w"), fullscreen);
        world.vdm.updateScreenDesktop(ScreenA, 2);
        QTest::qWait(150);
        return world.controller->ownWorkspaceOf(QStringLiteral("w")) == QStringLiteral("d2");
    }
};

/// Writes an own-workspaces.json with one record for the window "w": its
/// origin is @p origin and its own workspace @p own. The autotile and scroll
/// holds name desktop @p storedDesktop, the number of the origin when the file
/// was written.
void writeOwnWorkspaceState(const QString& origin, const QString& own, int storedDesktop)
{
    const QJsonObject holds{
        {QStringLiteral("autotile"),
         QJsonObject{{QStringLiteral("screen"), ScreenA}, {QStringLiteral("desktop"), storedDesktop}}},
        {QStringLiteral("scroll"),
         QJsonObject{{QStringLiteral("screen"), QString(ScreenA + QStringLiteral("/vs:1"))},
                     {QStringLiteral("desktop"), storedDesktop}}},
    };
    const QJsonObject record{
        {QStringLiteral("window"), QStringLiteral("w")},
        {QStringLiteral("screen"), ScreenA},
        {QStringLiteral("origin"), origin},
        {QStringLiteral("own"), own},
        {QStringLiteral("arrived"), true},
        {QStringLiteral("holds"), holds},
    };
    const QJsonObject root{{QStringLiteral("version"), 1}, {QStringLiteral("records"), QJsonArray{record}}};
    QDir().mkpath(PhosphorPaths::appStateDir());
    QFile file(PhosphorPaths::appStateDir() + QStringLiteral("/own-workspaces.json"));
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

/// The world of a restart while "w" is on its own workspace d3. The
/// controller's import is recorded in @p imports.
void startWithOwnWorkspace(World& world, QList<QJsonObject>& imports)
{
    world.addScreen(ScreenA, 0);
    PhosphorEngine::WindowMetadata fullscreen = onDesktop(2);
    fullscreen.isFullscreen = true;
    world.registry.upsert(QStringLiteral("w"), fullscreen);
    world.build();
    world.controller->setOwnWorkspaceHoldCodec(
        [](const QString&) {
            return QJsonObject();
        },
        [&imports](const QString&, const QJsonObject& imported) {
            imports.append(imported);
        });
    world.controller->start();
}

} // namespace

class TestWorkspaceController : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
    }

    void init()
    {
        // The controller restores last session's map and its own workspaces
        // from these files and writes them back. Every case starts from none.
        QFile::remove(PhosphorPaths::appStateDir() + QStringLiteral("/workspaces.json"));
        QFile::remove(PhosphorPaths::appStateDir() + QStringLiteral("/own-workspaces.json"));
    }

    /// With no per-output report at all the compositor is not there, nothing
    /// has pushed the window set, and adopting would reap every desktop that
    /// holds windows. The timeout waits instead. Once a screen reports, the
    /// timeout adopts, seeding only the screens that reported.
    void adoptionTimeout_waitsForCompositor_andSeedsOnlyReportedScreens()
    {
        World world;
        world.addScreen(ScreenA, 0);
        world.addScreen(ScreenB, 1920);
        world.vdm.commit({QStringLiteral("d1"), QStringLiteral("d2"), QStringLiteral("d3")});
        world.build();
        world.controller->start();

        QTest::qWait(3300);
        QVERIFY(!world.reconciler().isAdopted());

        world.vdm.updateScreenDesktop(ScreenA, 1);
        QVERIFY(!world.reconciler().isAdopted()); // B has not reported
        QTRY_VERIFY_WITH_TIMEOUT(world.reconciler().isAdopted(), 4000);
        QCOMPARE(world.reconciler().currentDesktopIdOf(ScreenA), QStringLiteral("d1"));
        // B never reported: the global current is not B's to claim.
        QVERIFY(world.reconciler().currentDesktopIdOf(ScreenB).isEmpty());
    }

    /// KWin moves the windows of a removed desktop to its neighbour, which
    /// takes the removed desktop's number, so the registry's numbers do not
    /// change and no metadata event recounts the windows. The post-commit
    /// reseed counts them on the desktop they landed on: here the trailing
    /// empty becomes occupied and a new trailing empty is asked for.
    void externalRemoval_recountsTheWindowsKWinMoved()
    {
        World world;
        world.addScreen(ScreenA, 0);
        world.vdm.commit({QStringLiteral("d1"), QStringLiteral("d2"), QStringLiteral("d3")});
        world.registry.upsert(QStringLiteral("w"), onDesktop(2));
        world.build();
        world.controller->start();
        world.vdm.updateScreenDesktop(ScreenA, 1);
        QVERIFY(world.reconciler().isAdopted());
        QTest::qWait(150);

        QSignalSpy creates(&world.reconciler(), &PhosphorWorkspaces::WorkspaceReconciler::requestCreateDesktop);
        world.vdm.removed(QStringLiteral("d2"));
        world.vdm.count(2);
        QCOMPARE(world.vdm.desktopIds(), (QStringList{QStringLiteral("d1"), QStringLiteral("d3")}));
        QTRY_VERIFY_WITH_TIMEOUT(!creates.isEmpty(), 1000);
    }

    /// A window whose desktop number is past the end of the list when it is
    /// pushed (the list carrying that desktop has not committed yet) is
    /// counted once the list commits, so the desktop is not reaped as empty.
    void windowPushedAheadOfItsList_isCountedWhenTheListCommits()
    {
        World world;
        world.addScreen(ScreenA, 0);
        world.vdm.commit({QStringLiteral("d1"), QStringLiteral("d2")});
        world.build();
        world.controller->start();
        world.vdm.updateScreenDesktop(ScreenA, 1);
        QVERIFY(world.reconciler().isAdopted());
        QTest::qWait(150);

        QSignalSpy removes(&world.reconciler(), &PhosphorWorkspaces::WorkspaceReconciler::requestRemoveDesktop);
        world.registry.upsert(QStringLiteral("w"), onDesktop(3));
        world.vdm.commit({QStringLiteral("d1"), QStringLiteral("d2"), QStringLiteral("d3")});
        QTest::qWait(400);
        for (const QList<QVariant>& call : std::as_const(removes)) {
            QVERIFY2(call.at(0).toString() != QStringLiteral("d3"), "a desktop holding a window was reaped");
        }
    }

    /// A window that goes fullscreen takes an own workspace, unless it is a
    /// dialog, a notification, a helper window that keeps out of the task bar
    /// or a window that a rule keeps out. Those stay with what is on their
    /// workspace, as the region selector of a screenshot tool must.
    void ownWorkspace_isRefusedForAccessoriesAndRuleExclusions_data()
    {
        QTest::addColumn<QString>("kind");
        QTest::addColumn<bool>("opens");
        QTest::newRow("plain") << QStringLiteral("plain") << true;
        QTest::newRow("transient") << QStringLiteral("transient") << false;
        QTest::newRow("notification") << QStringLiteral("notification") << false;
        QTest::newRow("skip taskbar") << QStringLiteral("skipTaskbar") << false;
        QTest::newRow("excluded by rule") << QStringLiteral("rule") << false;
    }
    void ownWorkspace_isRefusedForAccessoriesAndRuleExclusions()
    {
        QFETCH(QString, kind);
        QFETCH(bool, opens);
        World world;
        world.addScreen(ScreenA, 0);
        // d1 holds a second window, so the fullscreen one is not alone there,
        // and d2 is the trailing empty an own workspace takes.
        world.vdm.commit({QStringLiteral("d1"), QStringLiteral("d2")});
        world.registry.upsert(QStringLiteral("other"), onDesktop(1));
        world.build();
        world.controller->setOwnWorkspaceOptions(/*fullscreen=*/true, /*maximized=*/false, /*borderless=*/false);
        PhosphorEngine::WindowRegistry* const registry = &world.registry;
        world.controller->setOwnWorkspaceStateProvider([registry, kind](const QString& instanceId) {
            WorkspaceController::OwnWorkspaceWindowState state;
            const auto meta = registry->metadata(instanceId);
            state.fullscreen = meta && meta->isFullscreen.value_or(false);
            return state;
        });
        world.controller->setOwnWorkspaceRefusal([kind](const QString&) {
            return kind == QStringLiteral("rule");
        });
        world.controller->start();
        world.vdm.updateScreenDesktop(ScreenA, 1);
        QVERIFY(world.reconciler().isAdopted());
        QTest::qWait(150);

        QSignalSpy moves(world.controller.get(), &WorkspaceController::windowWorkspaceMoveRequested);
        PhosphorEngine::WindowMetadata meta = onDesktop(1);
        meta.isFullscreen = true;
        meta.isTransient = kind == QStringLiteral("transient");
        meta.isNotification = kind == QStringLiteral("notification");
        meta.skipTaskbar = kind == QStringLiteral("skipTaskbar");
        world.registry.upsert(QStringLiteral("w"), meta);
        if (opens) {
            QTRY_VERIFY_WITH_TIMEOUT(!moves.isEmpty(), 1000);
            QCOMPARE(moves.at(0).at(0).toString(), QStringLiteral("w"));
            QCOMPARE(moves.at(0).at(2).toInt(), 2);
        } else {
            QTest::qWait(500);
            QVERIFY2(moves.isEmpty(), "the window was moved to an own workspace");
        }
    }

    /// A window on its own workspace keeps it when the identifier of its
    /// output flips. This happens when a monitor of the same model connects
    /// or leaves. The return goes to the output under its new id, and the
    /// output leaves the own workspace with the window.
    void ownWorkspace_returnFollowsARenamedScreen()
    {
        OwnWorkspaceWorld own;
        QVERIFY(own.enter());
        // Each engine's hold of the window. The tracking service runs first,
        // so the snap engine has already renamed its own hold. The controller
        // must not import it again.
        const QString renamed = ScreenA + QStringLiteral("/DP-1");
        own.holds[QStringLiteral("snap")] = QJsonObject{{QStringLiteral("screen"), renamed}};
        own.holds[QStringLiteral("autotile")] =
            QJsonObject{{QStringLiteral("screen"), ScreenA}, {QStringLiteral("desktop"), QJsonValue(1)}};
        own.holds[QStringLiteral("scroll")] =
            QJsonObject{{QStringLiteral("screen"), QString(ScreenA + QStringLiteral("/vs:1"))},
                        {QStringLiteral("desktop"), QJsonValue(1)}};

        own.world.renameScreen(ScreenA, renamed);
        QCOMPARE(own.world.reconciler().currentDesktopIdOf(renamed), QStringLiteral("d2"));
        QCOMPARE(own.imports.size(), 1);
        const QJsonObject imported = own.imports.first();
        QVERIFY(!imported.contains(QStringLiteral("snap")));
        QCOMPARE(imported.value(QStringLiteral("autotile")).toObject().value(QStringLiteral("screen")).toString(),
                 renamed);
        QCOMPARE(imported.value(QStringLiteral("autotile")).toObject().value(QStringLiteral("desktop")).toInt(), 1);
        QCOMPARE(imported.value(QStringLiteral("scroll")).toObject().value(QStringLiteral("screen")).toString(),
                 renamed + QStringLiteral("/vs:1"));
        // The state file names the new id, so a restart keeps the return.
        QFile file(PhosphorPaths::appStateDir() + QStringLiteral("/own-workspaces.json"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonArray records =
            QJsonDocument::fromJson(file.readAll()).object().value(QLatin1String("records")).toArray();
        QCOMPARE(records.size(), 1);
        QCOMPARE(records.first().toObject().value(QLatin1String("screen")).toString(), renamed);

        QSignalSpy switches(own.world.controller.get(), &WorkspaceController::screenDesktopSwitchRequested);
        own.moves->clear();
        PhosphorEngine::WindowMetadata restored = onDesktop(2);
        restored.isFullscreen = false;
        own.world.registry.upsert(QStringLiteral("w"), restored);
        QTRY_VERIFY_WITH_TIMEOUT(!own.moves->isEmpty(), 1000);
        QCOMPARE(own.moves->last().at(1).toString(), renamed);
        QCOMPARE(own.moves->last().at(2).toInt(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(!switches.isEmpty(), 1000);
        QCOMPARE(switches.last().at(0).toString(), renamed);
        QCOMPARE(switches.last().at(1).toString(), QStringLiteral("d1"));
    }

    /// Desktop 1 was removed while the daemon was down, so the origin d2 of a
    /// window on its own workspace is desktop 1 now. The state file still
    /// names desktop 2 in the engines' holds. The import gives the engines
    /// the number that the origin's id has now.
    void ownWorkspace_restoredHoldsFollowTheOriginId()
    {
        writeOwnWorkspaceState(QStringLiteral("d2"), QStringLiteral("d3"), /*storedDesktop=*/2);
        QList<QJsonObject> imports;
        World world;
        world.vdm.commit({QStringLiteral("d2"), QStringLiteral("d3")});
        startWithOwnWorkspace(world, imports);

        QCOMPARE(imports.size(), 1);
        const QJsonObject imported = imports.first();
        QCOMPARE(imported.value(QStringLiteral("autotile")).toObject().value(QStringLiteral("desktop")).toInt(), 1);
        QCOMPARE(imported.value(QStringLiteral("scroll")).toObject().value(QStringLiteral("desktop")).toInt(), 1);
        QCOMPARE(imported.value(QStringLiteral("scroll")).toObject().value(QStringLiteral("screen")).toString(),
                 QString(ScreenA + QStringLiteral("/vs:1")));
    }

    /// The origin is gone. Its stored number names another desktop now, so
    /// the engines get no hold.
    void ownWorkspace_holdsOfAGoneOriginAreNotRestored()
    {
        writeOwnWorkspaceState(QStringLiteral("gone"), QStringLiteral("d3"), /*storedDesktop=*/1);
        QList<QJsonObject> imports;
        World world;
        world.vdm.commit({QStringLiteral("d2"), QStringLiteral("d3")});
        startWithOwnWorkspace(world, imports);
        QTest::qWait(50);
        QVERIFY2(imports.isEmpty(), "a hold of a gone origin was restored under another desktop's number");
    }

    /// No desktop list is known at start. The holds wait for the first list,
    /// and are then imported under the origin's number in that list. While
    /// they wait, they follow a renamed screen, and a write of the state file
    /// keeps them.
    void ownWorkspace_restoredHoldsWaitForTheDesktopList()
    {
        writeOwnWorkspaceState(QStringLiteral("d2"), QStringLiteral("d3"), /*storedDesktop=*/2);
        QList<QJsonObject> imports;
        World world;
        startWithOwnWorkspace(world, imports);
        QVERIFY(imports.isEmpty());

        // The rename writes the state file again.
        const QString renamed = ScreenA + QStringLiteral("/DP-1");
        world.renameScreen(ScreenA, renamed);
        QVERIFY(imports.isEmpty());
        QFile file(PhosphorPaths::appStateDir() + QStringLiteral("/own-workspaces.json"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonArray records =
            QJsonDocument::fromJson(file.readAll()).object().value(QLatin1String("records")).toArray();
        QCOMPARE(records.size(), 1);
        const QJsonObject saved = records.first().toObject().value(QLatin1String("holds")).toObject();
        QCOMPARE(saved.value(QStringLiteral("autotile")).toObject().value(QStringLiteral("screen")).toString(),
                 renamed);
        QCOMPARE(saved.value(QStringLiteral("scroll")).toObject().value(QStringLiteral("screen")).toString(),
                 renamed + QStringLiteral("/vs:1"));

        world.vdm.commit({QStringLiteral("d2"), QStringLiteral("d3")});
        QTRY_COMPARE_WITH_TIMEOUT(imports.size(), 1, 1000);
        const QJsonObject autotile = imports.first().value(QStringLiteral("autotile")).toObject();
        QCOMPARE(autotile.value(QStringLiteral("desktop")).toInt(), 1);
        QCOMPARE(autotile.value(QStringLiteral("screen")).toString(), renamed);
        QCOMPARE(imports.first().value(QStringLiteral("scroll")).toObject().value(QStringLiteral("screen")).toString(),
                 renamed + QStringLiteral("/vs:1"));
    }

    /// A window that opens on an own workspace visits the origin, and its
    /// close brings the output back to the own workspace. The way back
    /// follows the output when its identifier flips during the visit.
    void ownWorkspace_visitorReturnFollowsARenamedScreen()
    {
        OwnWorkspaceWorld own;
        QVERIFY(own.enter());

        // A launcher opens on the own workspace and visits the origin.
        own.moves->clear();
        own.world.registry.upsert(QStringLiteral("v"), onDesktop(2));
        QTRY_VERIFY_WITH_TIMEOUT(!own.moves->isEmpty(), 1000);
        QCOMPARE(own.moves->last().at(0).toString(), QStringLiteral("v"));
        QCOMPARE(own.moves->last().at(2).toInt(), 1);
        own.world.registry.upsert(QStringLiteral("v"), onDesktop(1));
        own.world.vdm.updateScreenDesktop(ScreenA, 1);
        QTest::qWait(150);

        const QString renamed = ScreenA + QStringLiteral("/DP-1");
        own.world.renameScreen(ScreenA, renamed);
        QCOMPARE(own.world.reconciler().currentDesktopIdOf(renamed), QStringLiteral("d1"));

        QSignalSpy switches(own.world.controller.get(), &WorkspaceController::screenDesktopSwitchRequested);
        own.world.registry.remove(QStringLiteral("v"));
        QTRY_VERIFY_WITH_TIMEOUT(!switches.isEmpty(), 1000);
        QCOMPARE(switches.last().at(0).toString(), renamed);
        QCOMPARE(switches.last().at(1).toString(), QStringLiteral("d2"));
    }

    /// A visit waits while the desktop structure settles. The identifier of
    /// the output can flip in that time, and the visit then uses the new id.
    void ownWorkspace_deferredVisitFollowsARenamedScreen()
    {
        OwnWorkspaceWorld own;
        QVERIFY(own.enter());
        // The arrival used up the trailing empty desktop, and the new one is
        // not there yet. So a visit now waits for the structure to settle.
        QVERIFY(own.world.reconciler().hasPendingStructuralOps());

        own.moves->clear();
        own.world.registry.upsert(QStringLiteral("v"), onDesktop(2));
        QVERIFY(own.moves->isEmpty());
        const QString renamed = ScreenA + QStringLiteral("/DP-1");
        own.world.renameScreen(ScreenA, renamed);
        own.world.vdm.commit({QStringLiteral("d1"), QStringLiteral("d2"), QStringLiteral("d3")});

        QTRY_VERIFY_WITH_TIMEOUT(!own.moves->isEmpty(), 2000);
        QCOMPARE(own.moves->last().at(0).toString(), QStringLiteral("v"));
        QCOMPARE(own.moves->last().at(1).toString(), renamed);
        QCOMPARE(own.moves->last().at(2).toInt(), 1);
    }

    /// A window placed on several desktops (not all of them) keeps each one
    /// of them: it counts toward every desktop it is on.
    void windowOnSeveralDesktops_keepsEachOfThem()
    {
        World world;
        world.addScreen(ScreenA, 0);
        world.vdm.commit({QStringLiteral("d1"), QStringLiteral("d2"), QStringLiteral("d3"), QStringLiteral("d4")});
        PhosphorEngine::WindowMetadata meta = onDesktop(2);
        meta.virtualDesktops = {2, 3};
        world.registry.upsert(QStringLiteral("w"), meta);
        world.build();
        QSignalSpy removes(&world.reconciler(), &PhosphorWorkspaces::WorkspaceReconciler::requestRemoveDesktop);
        world.controller->start();
        world.vdm.updateScreenDesktop(ScreenA, 1);
        QVERIFY(world.reconciler().isAdopted());
        QTest::qWait(300);
        for (const QList<QVariant>& call : std::as_const(removes)) {
            const QString id = call.at(0).toString();
            QVERIFY2(id != QStringLiteral("d2") && id != QStringLiteral("d3"), "a desktop the window is on was reaped");
        }
    }

    /// A report that lands a screen on another screen's workspace keeps the
    /// desktop-switch card quiet, owner-wins sends a CORRECTION switch back,
    /// and the report answering it is quiet too, exactly once.
    void foreignReport_snapsBackAsCorrection_andSilencesBothCards()
    {
        World world;
        world.addScreen(ScreenA, 0);
        world.addScreen(ScreenB, 1920);
        // Each slice ends in an empty desktop (A: d1 d2, B: d3 d4), so
        // adoption asks for no create and no structural op holds owner-wins.
        world.vdm.commit({QStringLiteral("d1"), QStringLiteral("d2"), QStringLiteral("d3"), QStringLiteral("d4")});
        world.build();
        world.controller->start();
        world.vdm.updateScreenDesktop(ScreenA, 1);
        world.vdm.updateScreenDesktop(ScreenB, 3);
        QVERIFY(world.reconciler().isAdopted());
        QVERIFY(!world.reconciler().hasPendingStructuralOps());
        QCOMPARE(world.reconciler().map().ownerOf(QStringLiteral("d3")), ScreenB);

        QVERIFY(!world.controller->takeDesktopSwitchOsdSuppression(ScreenA, 1));
        QVERIFY(world.controller->takeDesktopSwitchOsdSuppression(ScreenA, 3));

        QSignalSpy switches(world.controller.get(), &WorkspaceController::screenDesktopSwitchRequested);
        world.vdm.updateScreenDesktop(ScreenA, 3);
        QCOMPARE(switches.count(), 1);
        QCOMPARE(switches.at(0).at(0).toString(), ScreenA);
        QCOMPARE(switches.at(0).at(1).toString(), QStringLiteral("d1"));
        QCOMPARE(switches.at(0).at(2).value<PhosphorProtocol::ScreenDesktopSwitchPurpose>(),
                 PhosphorProtocol::ScreenDesktopSwitchPurpose::Correction);

        QVERIFY(world.controller->takeDesktopSwitchOsdSuppression(ScreenA, 1));
        QVERIFY(!world.controller->takeDesktopSwitchOsdSuppression(ScreenA, 1));
    }

    /// The effect answers a switch it did not make with a report of the live
    /// desktop, which VirtualDesktopManager swallows when it equals what it
    /// already holds. Such a switch must not hold the screen until its ledger
    /// entry expires: one to the desktop already shown is retired by that
    /// answer as soon as it arrives, and an unanswered user switch gives way
    /// to the user's next press.
    void unansweredSwitch_doesNotHoldTheScreen()
    {
        World world;
        world.addScreen(ScreenA, 0);
        world.vdm.commit({QStringLiteral("d1"), QStringLiteral("d2"), QStringLiteral("d3")});
        world.registry.upsert(QStringLiteral("w"), onDesktop(2));
        world.build();
        world.controller->start();
        world.vdm.updateScreenDesktop(ScreenA, 1);
        QVERIFY(world.reconciler().isAdopted());

        world.controller->focusWorkspaceAt(ScreenA, 0);
        QCOMPARE(world.reconciler().inFlightSetCurrentTarget(ScreenA), QStringLiteral("d1"));
        // The effect's forced answer, which the adaptor relays ahead of
        // VirtualDesktopManager's dedup.
        world.controller->noteScreenDesktopReport(ScreenA, 1);
        QVERIFY(world.reconciler().inFlightSetCurrentTarget(ScreenA).isEmpty());

        // A user switch the compositor has not answered does not eat the
        // user's next press: the next one replaces it.
        world.controller->focusWorkspaceAt(ScreenA, 1);
        QCOMPARE(world.reconciler().inFlightSetCurrentTarget(ScreenA), QStringLiteral("d2"));
        world.controller->focusWorkspaceAt(ScreenA, 2);
        QCOMPARE(world.reconciler().inFlightSetCurrentTarget(ScreenA), QStringLiteral("d3"));
    }

    /// A switch to the desktop the output already shows is answered by the
    /// effect and by nothing else. An answer made up daemon-side came on top
    /// of the effect's own, and that second answer was then read as the
    /// answer to the user's next press, retiring it as refused.
    void switchToTheShownDesktop_isAnsweredOnlyByTheEffect()
    {
        World world;
        world.addScreen(ScreenA, 0);
        world.vdm.commit({QStringLiteral("d1"), QStringLiteral("d2"), QStringLiteral("d3")});
        world.registry.upsert(QStringLiteral("w"), onDesktop(2));
        world.build();
        world.controller->start();
        world.vdm.updateScreenDesktop(ScreenA, 1);
        QVERIFY(world.reconciler().isAdopted());

        world.controller->focusWorkspaceAt(ScreenA, 0); // d1, already shown
        QTest::qWait(50);
        QCOMPARE(world.reconciler().inFlightSetCurrentTarget(ScreenA), QStringLiteral("d1"));

        // The user's next press replaces it before the effect has answered.
        world.controller->focusWorkspaceAt(ScreenA, 1);
        QCOMPARE(world.reconciler().inFlightSetCurrentTarget(ScreenA), QStringLiteral("d2"));
        // The effect answers the first press: A is still on d1. That is the
        // first press's answer, not a refusal of the second.
        world.controller->noteScreenDesktopReport(ScreenA, 1);
        QCOMPARE(world.reconciler().inFlightSetCurrentTarget(ScreenA), QStringLiteral("d2"));
        // Then the second: the switch itself.
        world.controller->noteScreenDesktopReport(ScreenA, 2);
        world.vdm.updateScreenDesktop(ScreenA, 2);
        QVERIFY(world.reconciler().inFlightSetCurrentTarget(ScreenA).isEmpty());
        QCOMPARE(world.reconciler().currentDesktopIdOf(ScreenA), QStringLiteral("d2"));
    }

    /// A snap-back the compositor refuses is answered with the foreign desktop
    /// the screen still shows, a report VirtualDesktopManager swallows. That
    /// answer still settles the snap-back, so a later switch the user makes by
    /// hand to the workspace the snap-back aimed at gets its card.
    void refusedSnapBack_leavesNothingToSilenceALaterSwitch()
    {
        World world;
        world.addScreen(ScreenA, 0);
        world.addScreen(ScreenB, 1920);
        world.vdm.commit({QStringLiteral("d1"), QStringLiteral("d2"), QStringLiteral("d3"), QStringLiteral("d4")});
        world.build();
        world.controller->start();
        world.vdm.updateScreenDesktop(ScreenA, 1);
        world.vdm.updateScreenDesktop(ScreenB, 3);
        QVERIFY(world.reconciler().isAdopted());

        world.vdm.updateScreenDesktop(ScreenA, 3); // B's d3: corrected toward d1
        QCOMPARE(world.reconciler().inFlightSetCurrentTarget(ScreenA), QStringLiteral("d1"));
        QVERIFY(world.controller->takeDesktopSwitchOsdSuppression(ScreenA, 3));

        // Refused: the answer is the desktop A still shows.
        world.controller->noteScreenDesktopReport(ScreenA, 3);
        QVERIFY(world.reconciler().inFlightSetCurrentTarget(ScreenA).isEmpty());

        // The user goes to d1 by hand: an ordinary switch, with its card.
        QVERIFY(!world.controller->takeDesktopSwitchOsdSuppression(ScreenA, 1));
    }

    /// The user switches on to another screen's workspace before a snap-back
    /// is answered. That report is a landing, not the snap-back's answer, so
    /// the snap-back still owes one: when it lands on the workspace it aimed
    /// at, that switch stays as quiet as the first.
    void foreignLandingBeforeTheSnapBackAnswer_keepsTheAnswerQuiet()
    {
        World world;
        world.addScreen(ScreenA, 0);
        world.addScreen(ScreenB, 1920);
        world.vdm.commit({QStringLiteral("d1"), QStringLiteral("d2"), QStringLiteral("d3"), QStringLiteral("d4")});
        world.build();
        world.controller->start();
        world.vdm.updateScreenDesktop(ScreenA, 1);
        world.vdm.updateScreenDesktop(ScreenB, 3);
        QVERIFY(world.reconciler().isAdopted());

        world.vdm.updateScreenDesktop(ScreenA, 3); // B's d3: corrected toward d1
        QCOMPARE(world.reconciler().inFlightSetCurrentTarget(ScreenA), QStringLiteral("d1"));
        QVERIFY(world.controller->takeDesktopSwitchOsdSuppression(ScreenA, 3));

        // KWin's own next-desktop press takes A on to d4, B's as well. The
        // adaptor relays the report first, then the manager records it.
        world.controller->noteScreenDesktopReport(ScreenA, 4);
        world.vdm.updateScreenDesktop(ScreenA, 4);
        QVERIFY(world.controller->takeDesktopSwitchOsdSuppression(ScreenA, 4));

        // The snap-back lands: quiet, it is not a switch the user made.
        world.controller->noteScreenDesktopReport(ScreenA, 1);
        world.vdm.updateScreenDesktop(ScreenA, 1);
        QVERIFY(world.controller->takeDesktopSwitchOsdSuppression(ScreenA, 1));
        // Consumed: the user's own later switch back to d1 gets its card.
        QVERIFY(!world.controller->takeDesktopSwitchOsdSuppression(ScreenA, 1));
    }

    /// A screen-id rename carries the snap-back state with it: a correction
    /// refused inside the cooldown is not let through early by the rename,
    /// and the retry waiting for the cooldown runs under the new id instead
    /// of asking about an id the map no longer knows.
    void screenIdRename_keepsTheSnapBackCooldownAndItsRetry()
    {
        World world;
        world.addScreen(ScreenA, 0);
        world.addScreen(ScreenB, 1920);
        world.vdm.commit({QStringLiteral("d1"), QStringLiteral("d2"), QStringLiteral("d3"), QStringLiteral("d4")});
        world.build();
        world.controller->start();
        world.vdm.updateScreenDesktop(ScreenA, 1);
        world.vdm.updateScreenDesktop(ScreenB, 3);
        QVERIFY(world.reconciler().isAdopted());

        QSignalSpy switches(world.controller.get(), &WorkspaceController::screenDesktopSwitchRequested);
        world.vdm.updateScreenDesktop(ScreenA, 3); // foreign: corrected at once
        QCOMPARE(switches.count(), 1);
        // Refused. A is still on B's desktop, and the next correction waits
        // out the cooldown.
        world.controller->noteScreenDesktopReport(ScreenA, 3);
        QCOMPARE(switches.count(), 1);

        const QString renamed = ScreenA + QStringLiteral("/DP-1");
        world.screens.setIdentifier(ScreenA, renamed);
        Q_EMIT world.screenManager->screenIdentifierChanged(ScreenA, renamed);
        QCOMPARE(world.reconciler().map().ownerOf(QStringLiteral("d1")), renamed);
        QCOMPARE(switches.count(), 1);

        QTRY_COMPARE_WITH_TIMEOUT(switches.count(), 2, 2500);
        QCOMPARE(switches.last().at(0).toString(), renamed);
        QCOMPARE(switches.last().at(1).toString(), QStringLiteral("d1"));
    }

    /// The effect can still report under an output's old spelling after the
    /// daemon has renamed it (the two learn of the rename over different
    /// channels). A forced answer to a switch sent under the old spelling
    /// retires the switch the rename re-keyed to the new id, and a changed
    /// report under the old spelling is recorded under the new id. Neither
    /// leaves a row under the dead id.
    void answerUnderTheOldScreenSpelling_retiresTheRekeyedSwitch()
    {
        World world;
        world.addScreen(ScreenA, 0);
        world.vdm.commit({QStringLiteral("d1"), QStringLiteral("d2"), QStringLiteral("d3")});
        world.registry.upsert(QStringLiteral("w"), onDesktop(2));
        world.build();
        world.controller->start();
        world.vdm.updateScreenDesktop(ScreenA, 1);
        QVERIFY(world.reconciler().isAdopted());

        const QString renamed = ScreenA + QStringLiteral("/DP-1");
        world.controller->focusWorkspaceAt(ScreenA, 0); // d1, already shown
        QCOMPARE(world.reconciler().inFlightSetCurrentTarget(ScreenA), QStringLiteral("d1"));
        world.renameScreen(ScreenA, renamed);
        QCOMPARE(world.reconciler().inFlightSetCurrentTarget(renamed), QStringLiteral("d1"));

        // The forced answer, under the old spelling.
        world.controller->noteScreenDesktopReport(ScreenA, 1);
        world.vdm.updateScreenDesktop(ScreenA, 1);
        QVERIFY(world.reconciler().inFlightSetCurrentTarget(renamed).isEmpty());

        // A changed report under the old spelling (the user's own switch,
        // made before the effect re-spelled the output) is recorded under the
        // new id.
        world.controller->noteScreenDesktopReport(ScreenA, 2);
        world.vdm.updateScreenDesktop(ScreenA, 2);
        QCOMPARE(world.vdm.currentDesktopForScreen(renamed), 2);
        QCOMPARE(world.reconciler().currentDesktopIdOf(renamed), QStringLiteral("d2"));
        QVERIFY(!world.vdm.hasScreenDesktopReport(ScreenA));
        QVERIFY(world.reconciler().currentDesktopIdOf(ScreenA).isEmpty());
    }

    /// The rule resolver finds the declaration by its entry id (any spelling
    /// of the UUID) and falls back to the name. A target no declaration
    /// carries is Unrealized, before adoption too, so the positional route
    /// stays available for it.
    void routeResolver_matchesEntryIdThenName_andLeavesUndeclaredUnrealized()
    {
        World world;
        world.addScreen(ScreenA, 0);
        world.vdm.commit({QStringLiteral("d1"), QStringLiteral("d2")});
        world.registry.upsert(QStringLiteral("w"), onDesktop(1));
        world.build();

        const QUuid uuid = QUuid::createUuid();
        QVariantMap entry;
        entry.insert(PlasmaZones::ConfigDefaults::namedEntryIdField(), uuid.toString());
        entry.insert(PlasmaZones::ConfigDefaults::namedEntryNameField(), QStringLiteral("Web"));
        entry.insert(PlasmaZones::ConfigDefaults::namedEntryOutputField(), QString());
        entry.insert(PlasmaZones::ConfigDefaults::namedEntryPositionField(), -1);
        world.controller->applyNamedDeclarations({entry});
        world.controller->start();

        using Verdict = WorkspaceController::WorkspaceRouteVerdict;
        QCOMPARE(world.controller->routeWindowToNamedWorkspace(QString(), QStringLiteral("Nowhere"),
                                                               QStringLiteral("w"), true),
                 static_cast<int>(Verdict::Unrealized));
        QCOMPARE(
            world.controller->routeWindowToNamedWorkspace(QString(), QStringLiteral("Web"), QStringLiteral("w"), true),
            static_cast<int>(Verdict::Unresolvable));

        // Adoption realizes the declaration: no desktop carries the name, so
        // one is created for it. KWin's answer is a list with the new desktop
        // at the position asked for.
        QSignalSpy creates(&world.reconciler(), &PhosphorWorkspaces::WorkspaceReconciler::requestCreateDesktop);
        world.vdm.updateScreenDesktop(ScreenA, 1);
        QVERIFY(world.reconciler().isAdopted());
        QTRY_VERIFY(!creates.isEmpty());
        QCOMPARE(creates.first().at(1).toString(), QStringLiteral("Web"));
        QVERIFY(world.reconciler().hasPendingStructuralOps());
        QCOMPARE(
            world.controller->routeWindowToNamedWorkspace(QString(), QStringLiteral("Web"), QStringLiteral("w"), true),
            static_cast<int>(Verdict::Unresolvable));

        QSignalSpy moves(world.controller.get(), &WorkspaceController::windowWorkspaceMoveRequested);
        QStringList ids{QStringLiteral("d1"), QStringLiteral("d2")};
        ids.insert(static_cast<int>(creates.first().at(0).toUInt()), QStringLiteral("dw"));
        world.vdm.commit(ids);
        QCOMPARE(world.reconciler().map().entryFor(QStringLiteral("dw")).name, QStringLiteral("Web"));
        QCOMPARE(world.reconciler().map().entryFor(QStringLiteral("dw")).namedId, uuid.toString());
        // The route parked during the create re-issues once it has settled.
        QTRY_VERIFY(!moves.isEmpty());
        QCOMPARE(moves.last().at(3).toString(), QStringLiteral("dw"));
        QCOMPARE(moves.last().at(6).toBool(), true);

        // By id, in another spelling of the same UUID, whatever name the rule
        // still carries; then by name when the id names no entry.
        const int expected = world.vdm.desktopIndexOf(QStringLiteral("dw"));
        QString owner;
        const QString otherSpelling = uuid.toString(QUuid::WithoutBraces).toUpper();
        QCOMPARE(world.controller->routeWindowToNamedWorkspace(otherSpelling, QStringLiteral("Renamed since"),
                                                               QStringLiteral("w"), true, &owner),
                 expected);
        QCOMPARE(owner, ScreenA);
        QCOMPARE(world.controller->routeWindowToNamedWorkspace(QUuid::createUuid().toString(), QStringLiteral("Web"),
                                                               QStringLiteral("w"), true),
                 expected);
    }

    /// First adoption hands a desktop no screen shows to the screen its
    /// windows are on, not to the screen before it in KWin's order. Both
    /// screens show d1 here, and d2's only window sits on B.
    void firstAdoption_givesAnUnshownDesktopToTheScreenItsWindowsAreOn()
    {
        World world;
        world.addScreen(ScreenA, 0);
        world.addScreen(ScreenB, 1920);
        world.vdm.commit({QStringLiteral("d1"), QStringLiteral("d2"), QStringLiteral("d3")});
        world.registry.upsert(QStringLiteral("w"), onDesktop(2));
        world.build();
        world.controller->setWindowScreenResolver([](const QString& windowId) {
            return windowId == QStringLiteral("w") ? ScreenB : QString();
        });
        world.controller->start();
        world.vdm.updateScreenDesktop(ScreenA, 1);
        world.vdm.updateScreenDesktop(ScreenB, 1);
        QVERIFY(world.reconciler().isAdopted());

        // KWin order alone would give d2 to A, the owner before it.
        QCOMPARE(world.reconciler().map().ownerOf(QStringLiteral("d2")), ScreenB);
    }

    /// Moving a workspace to another monitor records its scrolling strips for
    /// that monitor before any rider moves: each rider is released from its
    /// strip on its own move, so a record taken after the first one would
    /// read a strip that has already lost a column.
    void workspaceToMonitor_stashesTheStripsBeforeTheFirstRiderMoves()
    {
        World world;
        world.addScreen(ScreenA, 0);
        world.addScreen(ScreenB, 1920);
        // A: d1 d2, B: d3 d4. The rider sits on A's current desktop.
        world.vdm.commit({QStringLiteral("d1"), QStringLiteral("d2"), QStringLiteral("d3"), QStringLiteral("d4")});
        world.registry.upsert(QStringLiteral("w"), onDesktop(1));
        world.build();

        struct StashCall
        {
            QStringList windowIds;
            QString targetScreenId;
            int desktop = 0;
            int movesBefore = -1;
        };
        QList<StashCall> stashes;
        int moves = 0;
        world.controller->setStripStashHandler(
            [&stashes, &moves](const QStringList& windowIds, const QString& targetScreenId, int desktop) {
                stashes.append(StashCall{windowIds, targetScreenId, desktop, moves});
            });
        QObject::connect(world.controller.get(), &WorkspaceController::windowWorkspaceMoveRequested,
                         world.controller.get(), [&moves]() {
                             ++moves;
                         });

        world.controller->start();
        world.vdm.updateScreenDesktop(ScreenA, 1);
        world.vdm.updateScreenDesktop(ScreenB, 3);
        QVERIFY(world.reconciler().isAdopted());
        QTRY_VERIFY(!world.reconciler().hasPendingStructuralOps());
        const int movesBeforeVerb = moves;

        world.controller->moveWorkspaceToOutput(ScreenA, PlasmaZones::NavigationDirection::Right);
        QTRY_VERIFY(moves > movesBeforeVerb);

        QCOMPARE(stashes.size(), 1);
        QCOMPARE(stashes.first().windowIds, QStringList{QStringLiteral("w")});
        QCOMPARE(stashes.first().targetScreenId, ScreenB);
        QCOMPARE(stashes.first().desktop, world.vdm.desktopIndexOf(QStringLiteral("d1")));
        QCOMPARE(stashes.first().movesBefore, movesBeforeVerb);
        QCOMPARE(world.reconciler().map().ownerOf(QStringLiteral("d1")), ScreenB);
    }

    /// An unplugged output is known by the identifier it carried: its
    /// connector name no longer resolves once the output is gone, and a
    /// removal under that name left the dead screen holding its slice.
    void screenRemoval_usesTheScreensIdentifier()
    {
        World world;
        world.addScreen(ScreenA, 0);
        world.screens.addScreen(QStringLiteral("PZTEST-B"), QRect(1920, 0, 1920, 1080), ScreenB);
        world.vdm.commit({QStringLiteral("d1"), QStringLiteral("d2"), QStringLiteral("d3"), QStringLiteral("d4")});
        world.build();
        world.controller->start();
        world.vdm.updateScreenDesktop(ScreenA, 1);
        world.vdm.updateScreenDesktop(ScreenB, 3);
        QVERIFY(world.reconciler().isAdopted());
        QVERIFY(world.reconciler().map().hasScreen(ScreenB));

        world.screens.removeScreen(QStringLiteral("PZTEST-B"));
        QVERIFY(!world.reconciler().map().hasScreen(ScreenB));
        QCOMPARE(world.reconciler().map().ownerOf(QStringLiteral("d3")), ScreenA);
    }
};

QTEST_MAIN(TestWorkspaceController)
#include "test_workspace_controller.moc"
