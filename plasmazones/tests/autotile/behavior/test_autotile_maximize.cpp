// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Maximize to edges on a tiling screen (AutotileEngine::toggleMaximizeToEdges,
// phosphor-works-archive/workspace#28). The engine applies the maximize after the
// algorithm has run, so every algorithm gets it: the window keeps its tile and
// its place in the order, its own entry takes the screen's available area with
// the maximizedToEdges flag, and the other entries keep their rects. Runs the
// real retile pipeline with real screen geometry and the bundled Luau
// algorithms.

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTest>

#include <PhosphorScreens/Manager.h>
#include <PhosphorTileEngine/AutotileEngine.h>
#include <PhosphorTiles/TilingState.h>

#include "FakePhysicalScreenSource.h"

#include "helpers/AutotileTestHelpers.h"
#include "helpers/ScriptedAlgoTestSetup.h"

using PhosphorTileEngine::AutotileEngine;

namespace {

const QString Screen = QStringLiteral("DP-1");

/// The last batch's entries, keyed by window id.
QHash<QString, QJsonObject> lastBatch(const QSignalSpy& spy)
{
    QHash<QString, QJsonObject> out;
    if (spy.isEmpty()) {
        return out;
    }
    const QJsonArray arr = QJsonDocument::fromJson(spy.last().first().toString().toUtf8()).array();
    for (const QJsonValue& v : arr) {
        const QJsonObject obj = v.toObject();
        out.insert(obj.value(QLatin1String("windowId")).toString(), obj);
    }
    return out;
}

QRect rectOf(const QJsonObject& obj)
{
    return QRect(obj.value(QLatin1String("x")).toInt(), obj.value(QLatin1String("y")).toInt(),
                 obj.value(QLatin1String("width")).toInt(), obj.value(QLatin1String("height")).toInt());
}

bool maximizedFlag(const QJsonObject& obj)
{
    return obj.value(QLatin1String("maximizedToEdges")).toBool(false);
}

} // namespace

class TestAutotileMaximize : public QObject
{
    Q_OBJECT

    PlasmaZones::TestHelpers::ScriptedAlgoTestSetup m_scriptSetup;

    struct World
    {
        PhosphorScreens::FakePhysicalScreenSource provider;
        std::unique_ptr<PhosphorScreens::ScreenManager> manager;
        std::unique_ptr<AutotileEngine> engine;
    };

    static std::unique_ptr<World> makeWorld(const QString& algorithm, const QStringList& windows)
    {
        auto world = std::make_unique<World>();
        world->provider.addScreen(Screen, QRect(0, 0, 1920, 1080));
        world->manager = std::make_unique<PhosphorScreens::ScreenManager>(
            PhosphorScreens::ScreenManagerConfig{.physicalScreenSource = &world->provider,
                                                 .useGeometrySensors = false});
        world->manager->start();
        world->engine = std::make_unique<AutotileEngine>(nullptr, nullptr, world->manager.get(),
                                                         PlasmaZones::TestHelpers::testRegistry());
        world->engine->setAutotileScreens({Screen});
        world->engine->setAlgorithm(algorithm);
        for (const QString& id : windows) {
            world->engine->windowOpened(id, Screen);
        }
        return world;
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_scriptSetup.init());
    }

    // The maximized window takes the available area with the flag. Its
    // neighbours keep the rects the algorithm gave them, and the order is
    // unchanged.
    void toggle_maximizesOneWindowAndKeepsTheOthers()
    {
        auto world = makeWorld(QStringLiteral("master-stack"), {QStringLiteral("a"), QStringLiteral("b")});
        AutotileEngine& engine = *world->engine;
        PhosphorTiles::TilingState* state = engine.tilingStateForScreen(Screen);
        QTRY_COMPARE(state->calculatedZones().size(), 2);

        QSignalSpy tiledSpy(&engine, &AutotileEngine::windowsTiled);
        engine.retile(Screen);
        QTRY_VERIFY(!tiledSpy.isEmpty());
        const QHash<QString, QJsonObject> before = lastBatch(tiledSpy);
        QCOMPARE(before.size(), 2);
        QVERIFY(!maximizedFlag(before.value(QStringLiteral("a"))));
        const QStringList orderBefore = state->tiledWindows();

        tiledSpy.clear();
        QVERIFY(engine.toggleMaximizeToEdges(Screen, QStringLiteral("b")));
        QVERIFY(engine.isMaximizedToEdges(QStringLiteral("b")));
        QTRY_VERIFY(!tiledSpy.isEmpty());
        const QHash<QString, QJsonObject> after = lastBatch(tiledSpy);
        QCOMPARE(after.size(), 2);

        const QRect area = world->manager->screenAvailableGeometry(Screen);
        QVERIFY(area.isValid());
        QVERIFY(maximizedFlag(after.value(QStringLiteral("b"))));
        QCOMPARE(rectOf(after.value(QStringLiteral("b"))), area);
        QVERIFY(!after.value(QStringLiteral("b")).contains(QLatin1String("monocle")));

        QVERIFY(!maximizedFlag(after.value(QStringLiteral("a"))));
        QCOMPARE(rectOf(after.value(QStringLiteral("a"))), rectOf(before.value(QStringLiteral("a"))));
        QCOMPARE(state->tiledWindows(), orderBefore);
    }

    // A second toggle restores the tile the algorithm gives the window.
    void toggleTwice_restoresTheTile()
    {
        auto world = makeWorld(QStringLiteral("columns"), {QStringLiteral("a"), QStringLiteral("b")});
        AutotileEngine& engine = *world->engine;
        PhosphorTiles::TilingState* state = engine.tilingStateForScreen(Screen);
        QTRY_COMPARE(state->calculatedZones().size(), 2);

        QSignalSpy tiledSpy(&engine, &AutotileEngine::windowsTiled);
        engine.retile(Screen);
        QTRY_VERIFY(!tiledSpy.isEmpty());
        const QRect tileBefore = rectOf(lastBatch(tiledSpy).value(QStringLiteral("a")));

        QVERIFY(engine.toggleMaximizeToEdges(Screen, QStringLiteral("a")));
        tiledSpy.clear();
        QVERIFY(engine.toggleMaximizeToEdges(Screen, QStringLiteral("a")));
        QVERIFY(!engine.isMaximizedToEdges(QStringLiteral("a")));
        QTRY_VERIFY(!tiledSpy.isEmpty());
        const QJsonObject entry = lastBatch(tiledSpy).value(QStringLiteral("a"));
        QVERIFY(!maximizedFlag(entry));
        QCOMPARE(rectOf(entry), tileBefore);
    }

    // An empty window id names the screen's focused window.
    void emptyWindowId_namesTheFocusedWindow()
    {
        auto world = makeWorld(QStringLiteral("columns"), {QStringLiteral("a"), QStringLiteral("b")});
        AutotileEngine& engine = *world->engine;
        QTRY_COMPARE(engine.tilingStateForScreen(Screen)->calculatedZones().size(), 2);
        engine.windowFocused(QStringLiteral("a"), Screen);

        QVERIFY(engine.toggleMaximizeToEdges(Screen, QString()));
        QVERIFY(engine.isMaximizedToEdges(QStringLiteral("a")));
        QVERIFY(!engine.isMaximizedToEdges(QStringLiteral("b")));
    }

    // Refusals change nothing: an unknown window, a floating one, and a window
    // in a monocle stack, whose maximize the monocle flag already owns.
    void refusals_changeNothing()
    {
        auto world = makeWorld(QStringLiteral("columns"), {QStringLiteral("a"), QStringLiteral("b")});
        AutotileEngine& engine = *world->engine;
        QTRY_COMPARE(engine.tilingStateForScreen(Screen)->calculatedZones().size(), 2);

        QVERIFY(!engine.toggleMaximizeToEdges(Screen, QStringLiteral("nobody")));

        engine.setWindowFloat(QStringLiteral("b"), true, Screen);
        QVERIFY(!engine.toggleMaximizeToEdges(Screen, QStringLiteral("b")));
        QVERIFY(!engine.isMaximizedToEdges(QStringLiteral("b")));

        auto mono = makeWorld(QStringLiteral("monocle"), {QStringLiteral("m1"), QStringLiteral("m2")});
        QTRY_COMPARE(mono->engine->tilingStateForScreen(Screen)->calculatedZones().size(), 2);
        QVERIFY(!mono->engine->toggleMaximizeToEdges(Screen, QStringLiteral("m1")));
        QVERIFY(!mono->engine->isMaximizedToEdges(QStringLiteral("m1")));
    }

    // Floating a maximized window sets its maximize aside, and the unfloat
    // brings it back maximized, as a scrolling column's float record does.
    void float_setsTheMaximizeAside()
    {
        auto world = makeWorld(QStringLiteral("columns"), {QStringLiteral("a"), QStringLiteral("b")});
        AutotileEngine& engine = *world->engine;
        QTRY_COMPARE(engine.tilingStateForScreen(Screen)->calculatedZones().size(), 2);

        QVERIFY(engine.toggleMaximizeToEdges(Screen, QStringLiteral("a")));
        engine.setWindowFloat(QStringLiteral("a"), true, Screen);
        QTRY_VERIFY(!engine.isMaximizedToEdges(QStringLiteral("a")));

        QSignalSpy tiledSpy(&engine, &AutotileEngine::windowsTiled);
        engine.setWindowFloat(QStringLiteral("a"), false, Screen);
        QTRY_VERIFY(lastBatch(tiledSpy).contains(QStringLiteral("a")));
        QVERIFY(maximizedFlag(lastBatch(tiledSpy).value(QStringLiteral("a"))));
        QVERIFY(engine.isMaximizedToEdges(QStringLiteral("a")));
    }

    // An own-workspace trip (PlasmaZones#1201): with a hold, the handoff on
    // the way out keeps the maximize, and the return to the origin puts the
    // window back between the windows it was between.
    void ownWorkspaceHold_keepsMaximizeAndPlace()
    {
        auto world =
            makeWorld(QStringLiteral("columns"), {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")});
        AutotileEngine& engine = *world->engine;
        PhosphorTiles::TilingState* state = engine.tilingStateForScreen(Screen);
        QTRY_COMPARE(state->calculatedZones().size(), 3);
        QCOMPARE(state->tiledWindows(), QStringList({QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")}));

        QVERIFY(engine.toggleMaximizeToEdges(Screen, QStringLiteral("b")));
        engine.holdForOwnWorkspace(QStringLiteral("b"));
        engine.handoffRelease(QStringLiteral("b"));
        QVERIFY(engine.isMaximizedToEdges(QStringLiteral("b")));
        QCOMPARE(state->tiledWindows(), QStringList({QStringLiteral("a"), QStringLiteral("c")}));

        engine.windowOpened(QStringLiteral("b"), Screen);
        QTRY_COMPARE(state->tiledWindows(),
                     QStringList({QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")}));
    }

    // A window restored on an own workspace that this engine does not run
    // comes back with the maximize that the hold kept for the trip. The
    // return ends it: the window came back because it is no longer
    // maximized. A maximized return made the workspace controller open a new
    // own workspace for it again and again.
    void ownWorkspaceReturn_endsTheHeldMaximize()
    {
        auto world =
            makeWorld(QStringLiteral("columns"), {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")});
        AutotileEngine& engine = *world->engine;
        PhosphorTiles::TilingState* state = engine.tilingStateForScreen(Screen);
        QTRY_COMPARE(state->calculatedZones().size(), 3);

        QVERIFY(engine.toggleMaximizeToEdges(Screen, QStringLiteral("b")));
        engine.holdForOwnWorkspace(QStringLiteral("b"));
        engine.handoffRelease(QStringLiteral("b"));
        QVERIFY(engine.isMaximizedToEdges(QStringLiteral("b")));

        QSignalSpy tiledSpy(&engine, &AutotileEngine::windowsTiled);
        engine.windowOpened(QStringLiteral("b"), Screen);
        QTRY_COMPARE(state->tiledWindows(),
                     QStringList({QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")}));
        QVERIFY(!engine.isMaximizedToEdges(QStringLiteral("b")));
        QTRY_VERIFY(lastBatch(tiledSpy).contains(QStringLiteral("b")));
        QVERIFY(!maximizedFlag(lastBatch(tiledSpy).value(QStringLiteral("b"))));
    }

    // The return in the order the daemon makes it (PlasmaZones#1201): the
    // controller marks the hold as returning, the compositor reports the
    // window's new desktop (the release), and the screen switches to the
    // origin. The switch puts the window back between the windows it was
    // between, focused, before the origin is retiled. The compositor's later
    // announce of the window there changes nothing.
    void ownWorkspaceReturn_takesItsPlaceWithTheSwitch()
    {
        auto world = makeWorld(QStringLiteral("columns"), {});
        AutotileEngine& engine = *world->engine;
        engine.setCurrentDesktopForScreen(Screen, 1);
        for (const QString& id : {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")}) {
            engine.windowOpened(id, Screen);
        }
        PhosphorTiles::TilingState* origin = engine.tilingStateForScreen(Screen);
        QTRY_COMPARE(origin->calculatedZones().size(), 3);

        QVERIFY(engine.toggleMaximizeToEdges(Screen, QStringLiteral("b")));
        engine.holdForOwnWorkspace(QStringLiteral("b"));
        engine.handoffRelease(QStringLiteral("b"));
        engine.setCurrentDesktopForScreen(Screen, 2);
        engine.windowOpened(QStringLiteral("b"), Screen);
        QTRY_VERIFY(engine.tilingStateForScreen(Screen)->containsWindow(QStringLiteral("b")));

        QVERIFY(engine.toggleMaximizeToEdges(Screen, QStringLiteral("b")));
        engine.returnFromOwnWorkspace(QStringLiteral("b"));
        engine.handoffRelease(QStringLiteral("b"));
        engine.setCurrentDesktopForScreen(Screen, 1);
        QCOMPARE(engine.tilingStateForScreen(Screen), origin);
        QCOMPARE(origin->tiledWindows(), QStringList({QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")}));
        QCOMPARE(origin->focusedWindow(), QStringLiteral("b"));
        QVERIFY(!engine.isMaximizedToEdges(QStringLiteral("b")));

        engine.windowOpened(QStringLiteral("b"), Screen);
        QCOMPARE(origin->tiledWindows(), QStringList({QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")}));
    }

    // A switch to the origin without the return (the user goes there while
    // the window is still away) leaves the window to its arrival.
    void ownWorkspaceSwitch_withoutTheReturnPlacesNothing()
    {
        auto world = makeWorld(QStringLiteral("columns"), {});
        AutotileEngine& engine = *world->engine;
        engine.setCurrentDesktopForScreen(Screen, 1);
        for (const QString& id : {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")}) {
            engine.windowOpened(id, Screen);
        }
        PhosphorTiles::TilingState* origin = engine.tilingStateForScreen(Screen);
        QTRY_COMPARE(origin->calculatedZones().size(), 3);
        engine.holdForOwnWorkspace(QStringLiteral("b"));
        engine.handoffRelease(QStringLiteral("b"));
        engine.setCurrentDesktopForScreen(Screen, 2);
        engine.setCurrentDesktopForScreen(Screen, 1);
        QCOMPARE(origin->tiledWindows(), QStringList({QStringLiteral("a"), QStringLiteral("c")}));
        engine.windowOpened(QStringLiteral("b"), Screen);
        QTRY_COMPARE(origin->tiledWindows(),
                     QStringList({QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")}));
    }

    // The window that a maximize was kept for went elsewhere. The drop
    // removes it, and leaves alone a window that this engine tracks and the
    // hold of a window away on its own workspace.
    void maximizeOnArrival_dropWhenTheArrivalDidNotCome()
    {
        auto world = makeWorld(QStringLiteral("columns"), {QStringLiteral("a"), QStringLiteral("c")});
        AutotileEngine& engine = *world->engine;
        QTRY_COMPARE(engine.tilingStateForScreen(Screen)->calculatedZones().size(), 2);

        engine.maximizeToEdgesOnArrival(QStringLiteral("b"));
        QVERIFY(engine.isMaximizedToEdges(QStringLiteral("b")));
        engine.dropMaximizeOnArrival(QStringLiteral("b"));
        QVERIFY(!engine.isMaximizedToEdges(QStringLiteral("b")));

        QVERIFY(engine.toggleMaximizeToEdges(Screen, QStringLiteral("a")));
        engine.dropMaximizeOnArrival(QStringLiteral("a"));
        QVERIFY(engine.isMaximizedToEdges(QStringLiteral("a")));

        QVERIFY(engine.toggleMaximizeToEdges(Screen, QStringLiteral("c")));
        engine.holdForOwnWorkspace(QStringLiteral("c"));
        engine.handoffRelease(QStringLiteral("c"));
        engine.dropMaximizeOnArrival(QStringLiteral("c"));
        QVERIFY(engine.isMaximizedToEdges(QStringLiteral("c")));

        // The trip ends without a return to this engine: the maximize goes
        // with the hold.
        engine.dropOwnWorkspaceHold(QStringLiteral("c"));
        QVERIFY(!engine.isMaximizedToEdges(QStringLiteral("c")));
    }

    // A window that another engine had maximized comes here with its
    // maximize, as a maximized strip window does on its way to its own
    // workspace (PlasmaZones#145). Its first tile is maximized to the edges,
    // and the state then ends as any other maximize does.
    void maximizeOnArrival_firstTileIsMaximized()
    {
        auto world = makeWorld(QStringLiteral("columns"), {QStringLiteral("a")});
        AutotileEngine& engine = *world->engine;
        QTRY_COMPARE(engine.tilingStateForScreen(Screen)->calculatedZones().size(), 1);

        engine.maximizeToEdgesOnArrival(QStringLiteral("b"));
        QSignalSpy tiledSpy(&engine, &AutotileEngine::windowsTiled);
        engine.windowOpened(QStringLiteral("b"), Screen);
        QTRY_VERIFY(lastBatch(tiledSpy).contains(QStringLiteral("b")));
        QVERIFY(maximizedFlag(lastBatch(tiledSpy).value(QStringLiteral("b"))));
        QVERIFY(engine.isMaximizedToEdges(QStringLiteral("b")));
        QVERIFY(lastBatch(tiledSpy).contains(QStringLiteral("a")));
        QVERIFY(!maximizedFlag(lastBatch(tiledSpy).value(QStringLiteral("a"))));

        QVERIFY(engine.toggleMaximizeToEdges(Screen, QStringLiteral("b")));
        QVERIFY(!engine.isMaximizedToEdges(QStringLiteral("b")));
    }

    // Without a hold the handoff ends the maximize, as every per-mode state
    // ends when the window leaves the engine.
    void handoffWithoutHold_endsTheMaximize()
    {
        auto world = makeWorld(QStringLiteral("columns"), {QStringLiteral("a"), QStringLiteral("b")});
        AutotileEngine& engine = *world->engine;
        QTRY_COMPARE(engine.tilingStateForScreen(Screen)->calculatedZones().size(), 2);

        QVERIFY(engine.toggleMaximizeToEdges(Screen, QStringLiteral("b")));
        engine.handoffRelease(QStringLiteral("b"));
        QVERIFY(!engine.isMaximizedToEdges(QStringLiteral("b")));
    }

    // Closing a maximized window ends its maximize, so a window that later
    // reuses the id is not maximized.
    void close_endsTheMaximize()
    {
        auto world = makeWorld(QStringLiteral("columns"), {QStringLiteral("a"), QStringLiteral("b")});
        AutotileEngine& engine = *world->engine;
        QTRY_COMPARE(engine.tilingStateForScreen(Screen)->calculatedZones().size(), 2);

        QVERIFY(engine.toggleMaximizeToEdges(Screen, QStringLiteral("a")));
        engine.windowClosed(QStringLiteral("a"));
        QVERIFY(!engine.isMaximizedToEdges(QStringLiteral("a")));
    }
};

QTEST_MAIN(TestAutotileMaximize)
#include "test_autotile_maximize.moc"
