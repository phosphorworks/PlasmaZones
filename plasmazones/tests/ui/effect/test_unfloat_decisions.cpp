// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QTest>
#include "handlers/unfloatdecisions.h"

using PlasmaZones::UnfloatDecisions::ManagedFrames;
using PlasmaZones::UnfloatDecisions::Result;
using PlasmaZones::UnfloatDecisions::resultOf;

/**
 * @brief What the effect does after the unfloat that ends a minimize. It tries
 *        again only while the window still floats for the minimize.
 */
class TestUnfloatDecisions : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void result_data()
    {
        QTest::addColumn<std::optional<bool>>("isFloating");
        QTest::addColumn<std::optional<QStringList>>("otherFloats");
        QTest::addColumn<Result>("expected");
        const QString window = QStringLiteral("app|1");
        const QString sibling = QStringLiteral("app|2");
        const auto floats = [](const QStringList& windows) {
            return std::optional<QStringList>(windows);
        };
        const std::optional<QStringList> noList;
        QTest::newRow("no answer") << std::optional<bool>() << floats({window}) << Result::Refused;
        QTest::newRow("placed") << std::optional<bool>(false) << noList << Result::Ended;
        QTest::newRow("another float") << std::optional<bool>(true) << floats({sibling, window}) << Result::Kept;
        QTest::newRow("another float, the class changed")
            << std::optional<bool>(true) << floats({QStringLiteral("older|1")}) << Result::Kept;
        QTest::newRow("the minimize floats it") << std::optional<bool>(true) << floats({}) << Result::Refused;
        QTest::newRow("another float of a sibling")
            << std::optional<bool>(true) << floats({sibling}) << Result::Refused;
        QTest::newRow("floats, no list") << std::optional<bool>(true) << noList << Result::Refused;
    }
    void result()
    {
        QFETCH(std::optional<bool>, isFloating);
        QFETCH(std::optional<QStringList>, otherFloats);
        QFETCH(Result, expected);
        QCOMPARE(resultOf(QStringLiteral("app|1"), isFloating, otherFloats), expected);
    }

    // A window that stays floating in its old tile has no free position until something moves it.
    void oldTileFrame_isNoFreePosition()
    {
        const QString window = QStringLiteral("app|1");
        const QRectF tile(8, 8, 788, 438);
        ManagedFrames frames;
        QVERIFY(!frames.holds(window, tile));
        frames.note(window, tile);
        QVERIFY(frames.holds(window, tile));
        QVERIFY(frames.holds(window, tile.translated(0.2, 0)));
        QVERIFY(!frames.holds(window, tile.translated(1, 0)));
        QVERIFY(!frames.holds(QStringLiteral("app|2"), tile));
        frames.forget(window);
        QVERIFY(!frames.holds(window, tile));
    }

    // The engine can move the restored window to its free position before the effect asks for the end of the minimize.
    void positionAfterTheRestore_isFree()
    {
        const QString window = QStringLiteral("app|1");
        const QRectF tile(8, 8, 788, 438);
        const QRectF free(300, 200, 640, 480);
        ManagedFrames frames;
        frames.note(window, tile);
        frames.follow(window, tile);
        QVERIFY(!frames.holds(window, free));

        // The window floats now. Its next minimize must not make its free position a managed one.
        frames.forgetIfLeft(window, free);
        frames.follow(window, free);
        QVERIFY(!frames.holds(window, free));
        QVERIFY(!frames.holds(window, tile));
    }

    void anotherOutputDuringTheMinimize_movesTheOldTile()
    {
        const QString window = QStringLiteral("app|1");
        const QRectF tile(8, 8, 788, 438);
        ManagedFrames frames;
        frames.note(window, tile);
        frames.follow(window, tile.translated(1920, 0));
        QVERIFY(frames.holds(window, tile.translated(1920, 0)));
        frames.forgetIfLeft(window, tile.translated(1920, 0));
        QVERIFY(frames.holds(window, tile.translated(1920, 0)));
    }
};

QTEST_APPLESS_MAIN(TestUnfloatDecisions)
#include "test_unfloat_decisions.moc"
