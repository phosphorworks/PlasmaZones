// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_autotile_screen_rename.cpp
 * @brief The autotile engine when the id of an output flips (workspace#102).
 *
 * A monitor of the same model that connects or leaves flips the id of the
 * other output between its bare and its connector-qualified spelling
 * (PlasmaZones#163). The output stays connected, so the tiling state of every
 * desktop of it, with its window order and its tuned master count and split
 * ratio, follows the new id.
 */

#include <QCoreApplication>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTest>

#include <PhosphorEngine/EngineTypes.h>
#include <PhosphorEngine/PerScreenKeys.h>
#include <PhosphorEngine/PlacementEngineBase.h>
#include <PhosphorTileEngine/AutotileEngine.h>
#include <PhosphorTiles/TilingState.h>

#include "helpers/AutotileTestHelpers.h"

using namespace PlasmaZones;
using namespace PhosphorTileEngine;

namespace {
const QString kBare = QStringLiteral("TST:Twin:1");
const QString kQualified = QStringLiteral("TST:Twin:1/DP-2");
const QString kPrefixSibling = QStringLiteral("TST:Twin:10");

QString vs(const QString& screenId, int index)
{
    return screenId + QStringLiteral("/vs:") + QString::number(index);
}

QString win(const char* name, qsizetype screen)
{
    return QStringLiteral("app|%1%2").arg(QString::fromLatin1(name)).arg(screen);
}

/// On each of @p screens: desktop 2 holds a, b, c with three masters and a
/// split of 0.7, desktop 3 holds d, and the screen shows desktop 1 with e.
/// False when a state is missing.
bool stage(AutotileEngine& engine, const QStringList& screens)
{
    const QSet<QString> set(screens.cbegin(), screens.cend());
    for (int desktop : {2, 3, 1}) {
        for (const QString& screen : screens) {
            engine.setCurrentDesktopForScreen(screen, desktop);
        }
        engine.setAutotileScreens(set);
        for (qsizetype i = 0; i < screens.size(); ++i) {
            const QString& screen = screens.at(i);
            if (desktop == 2) {
                for (const char* name : {"a", "b", "c"}) {
                    engine.windowOpened(win(name, i), screen);
                }
                QCoreApplication::processEvents();
                PhosphorTiles::TilingState* state = engine.tilingStateForScreen(screen);
                if (!state) {
                    return false;
                }
                state->setMasterCount(3);
                state->setSplitRatio(0.7);
            } else {
                engine.windowOpened(win(desktop == 3 ? "d" : "e", i), screen);
            }
        }
        QCoreApplication::processEvents();
    }
    return true;
}

/// The state @p screen tiles on @p desktop.
PhosphorTiles::TilingState* stateOn(AutotileEngine& engine, const QString& screen, int desktop,
                                    const QSet<QString>& screens)
{
    engine.setCurrentDesktopForScreen(screen, desktop);
    engine.setAutotileScreens(screens);
    return engine.tilingStateForScreen(screen);
}
} // namespace

class TestAutotileScreenRename : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // A baseline, not a test of the fix: the windows' screen-change path does
    // not rebuild the states of the desktops that the output does not show.
    // Without the rename, the next screen set reads the old id as a removed
    // screen and the new id as an added one. The states of desktops 2 and 3
    // stay under the old id, and the new id finds them empty.
    void withoutTheRenameTheStatesStayUnderTheOldId()
    {
        AutotileEngine engine(nullptr, nullptr, nullptr, PlasmaZones::TestHelpers::testRegistry());
        QVERIFY(stage(engine, {kBare}));

        engine.setCurrentDesktopForScreen(kQualified, 1);
        engine.setAutotileScreens({kQualified});
        QCoreApplication::processEvents();

        PhosphorTiles::TilingState* d2 = stateOn(engine, kQualified, 2, {kQualified});
        QVERIFY(d2);
        QCOMPARE(d2->windowCount(), 0);
        const auto held = engine.heldKeyForWindow(win("a", 0));
        QVERIFY(held);
        QCOMPARE(held->screenId, kBare);
    }

    void renames_data()
    {
        QTest::addColumn<QString>("oldId");
        QTest::addColumn<QString>("newId");
        QTest::addColumn<bool>("virtualScreens");
        QTest::newRow("bare to qualified") << kBare << kQualified << false;
        QTest::newRow("qualified to bare") << kQualified << kBare << false;
        QTest::newRow("bare to qualified, virtual screens") << kBare << kQualified << true;
        QTest::newRow("qualified to bare, virtual screens") << kQualified << kBare << true;
    }

    // With the rename first, every state of the output keeps its windows, its
    // order and its tuning under the new id, on every desktop. The set push
    // that follows releases nothing. The tuned flags have their own test in
    // test_engine_settings.cpp, which has the settings that a refresh reads.
    void renames()
    {
        QFETCH(QString, oldId);
        QFETCH(QString, newId);
        QFETCH(bool, virtualScreens);
        const QStringList oldScreens = virtualScreens ? QStringList{vs(oldId, 0), vs(oldId, 1)} : QStringList{oldId};
        const QStringList newScreens = virtualScreens ? QStringList{vs(newId, 0), vs(newId, 1)} : QStringList{newId};
        const QSet<QString> newSet(newScreens.cbegin(), newScreens.cend());
        AutotileEngine engine(nullptr, nullptr, nullptr, PlasmaZones::TestHelpers::testRegistry());
        QVERIFY(stage(engine, oldScreens));
        // Each screen shows desktop 3 on its own. The global desktop stays 1.
        for (const QString& screen : oldScreens) {
            engine.setCurrentDesktopForScreen(screen, 3);
        }
        QSignalSpy released(&engine, &PhosphorEngine::PlacementEngineBase::windowsReleased);
        QSignalSpy announced(&engine, &AutotileEngine::autotileScreensChanged);

        PhosphorTileEngine::renameScreen(engine, oldId, newId);
        QVERIFY(!announced.isEmpty());
        QStringList screens = announced.first().first().toStringList();
        screens.sort();
        QCOMPARE(screens, newScreens);
        QCOMPARE(announced.first().at(1).toBool(), false);
        engine.setAutotileScreens(newSet);
        QCoreApplication::processEvents();

        QCOMPARE(released.size(), 0);
        // The desktop that each screen shows moved with it.
        for (qsizetype i = 0; i < newScreens.size(); ++i) {
            PhosphorTiles::TilingState* shown = engine.tilingStateForScreen(newScreens.at(i));
            QVERIFY(shown);
            QCOMPARE(shown->windowOrder(), QStringList{win("d", i)});
        }
        for (qsizetype i = 0; i < newScreens.size(); ++i) {
            const QString& screen = newScreens.at(i);
            for (const auto& [desktop, name] : {std::pair{1, "e"}, std::pair{3, "d"}}) {
                PhosphorTiles::TilingState* state = stateOn(engine, screen, desktop, newSet);
                QVERIFY(state);
                QCOMPARE(state->windowOrder(), QStringList{win(name, i)});
            }
            PhosphorTiles::TilingState* d2 = stateOn(engine, screen, 2, newSet);
            QVERIFY(d2);
            QCOMPARE(d2->windowOrder(), (QStringList{win("a", i), win("b", i), win("c", i)}));
            QCOMPARE(d2->masterCount(), 3);
            QCOMPARE(d2->splitRatio(), 0.7);
            QCOMPARE(d2->screenId(), screen);
            const auto held = engine.heldKeyForWindow(win("a", i));
            QVERIFY(held);
            QCOMPARE(held->screenId, screen);
            QCOMPARE(held->desktop, 2);
        }
        for (const QString& screen : oldScreens) {
            QVERIFY(!engine.isAutotileScreen(screen));
        }
    }

    // The per-screen rule overrides of the output (its tiling parameters from
    // the rules) follow it.
    void perScreenOverridesFollowTheOutput()
    {
        AutotileEngine engine(nullptr, nullptr, nullptr, PlasmaZones::TestHelpers::testRegistry());
        const QString key = QString::fromLatin1(PhosphorEngine::PerScreenKeys::MasterCount);
        engine.setAutotileScreens({kBare});
        engine.applyPerScreenConfig(kBare, QVariantMap{{key, 2}});
        QVERIFY(engine.hasPerScreenOverride(kBare, key));

        PhosphorTileEngine::renameScreen(engine, kBare, kQualified);

        QVERIFY(engine.hasPerScreenOverride(kQualified, key));
        QVERIFY(!engine.hasPerScreenOverride(kBare, key));
    }

    // An own-workspace hold names the context that its window goes back to.
    void ownWorkspaceHoldFollowsTheOutput()
    {
        AutotileEngine engine(nullptr, nullptr, nullptr, PlasmaZones::TestHelpers::testRegistry());
        QJsonObject hold;
        hold[QLatin1String("id")] = QStringLiteral("app|away");
        hold[QLatin1String("screen")] = vs(kBare, 1);
        hold[QLatin1String("desktop")] = 2;
        hold[QLatin1String("activity")] = QString();
        engine.restoreOwnWorkspaceHold(QStringLiteral("app|away"), hold);
        QJsonObject expected = engine.ownWorkspaceHoldJson(QStringLiteral("app|away"));
        QVERIFY(!expected.isEmpty());
        expected[QLatin1String("screen")] = vs(kQualified, 1);

        PhosphorTileEngine::renameScreen(engine, kBare, kQualified);

        QCOMPARE(engine.ownWorkspaceHoldJson(QStringLiteral("app|away")), expected);
    }

    // An output whose id only starts with the old id is another output.
    void anotherOutputThatSharesThePrefixStays()
    {
        AutotileEngine engine(nullptr, nullptr, nullptr, PlasmaZones::TestHelpers::testRegistry());
        QVERIFY(stage(engine, {kBare, kPrefixSibling}));
        QSignalSpy released(&engine, &PhosphorEngine::PlacementEngineBase::windowsReleased);

        PhosphorTileEngine::renameScreen(engine, kBare, kQualified);
        const QSet<QString> set{kQualified, kPrefixSibling};
        engine.setAutotileScreens(set);
        QCoreApplication::processEvents();

        QCOMPARE(released.size(), 0);
        PhosphorTiles::TilingState* sibling = stateOn(engine, kPrefixSibling, 2, set);
        QVERIFY(sibling);
        QCOMPARE(sibling->windowOrder(), (QStringList{win("a", 1), win("b", 1), win("c", 1)}));
        PhosphorTiles::TilingState* renamed = stateOn(engine, kQualified, 2, set);
        QVERIFY(renamed);
        QCOMPARE(renamed->windowOrder(), (QStringList{win("a", 0), win("b", 0), win("c", 0)}));
        const auto held = engine.heldKeyForWindow(win("a", 1));
        QVERIFY(held);
        QCOMPARE(held->screenId, kPrefixSibling);
    }
};

QTEST_MAIN(TestAutotileScreenRename)
#include "test_autotile_screen_rename.moc"
