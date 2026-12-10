// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QTest>
#include "offscreenorientation.h"

using PlasmaZones::OffscreenOrientation::topDown;
using PlasmaZones::OffscreenOrientation::topDownForVersion;

/**
 * @brief Which way KWin's OffscreenData gives its texcoords, from the version
 *        of the KWin that runs the effect (PlasmaZones#110).
 */
class TestOffscreenOrientation : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void versionRows_data()
    {
        QTest::addColumn<QString>("version");
        QTest::addColumn<bool>("expected");
        QTest::newRow("6.7.5 bottom-up") << QStringLiteral("6.7.5") << false;
        QTest::newRow("6.7.90 beta top-down") << QStringLiteral("6.7.90") << true;
        QTest::newRow("6.8.0 top-down") << QStringLiteral("6.8.0") << true;
        QTest::newRow("6.8 top-down") << QStringLiteral("6.8") << true;
        QTest::newRow("6.8.3 top-down") << QStringLiteral("6.8.3") << true;
        QTest::newRow("6.8.4 bottom-up") << QStringLiteral("6.8.4") << false;
        QTest::newRow("6.8.5 bottom-up") << QStringLiteral("6.8.5") << false;
        QTest::newRow("6.8.80 master bottom-up") << QStringLiteral("6.8.80") << false;
        QTest::newRow("6.9.0 bottom-up") << QStringLiteral("6.9.0") << false;
        QTest::newRow("distribution suffix") << QStringLiteral("6.8.4-1.fc44") << false;
        QTest::newRow("surrounding space") << QStringLiteral(" 6.8.2\n") << true;
    }

    void versionRows()
    {
        QFETCH(QString, version);
        QFETCH(bool, expected);
        const std::optional<bool> got = topDownForVersion(version);
        QVERIFY(got.has_value());
        QCOMPARE(*got, expected);
    }

    // The report: an effect built against 6.8.3 (top-down) that runs in 6.8.4
    // uses the running KWin's bottom-up texcoords, not its build value.
    void runningVersionWinsOverTheBuild()
    {
        QCOMPARE(topDown(u"6.8.4", true), false);
        QCOMPARE(topDown(u"6.8.3", false), true);
    }

    // A version that cannot be read keeps the build value.
    void unreadableVersionKeepsTheBuildValue()
    {
        QVERIFY(!topDownForVersion(u"").has_value());
        QVERIFY(!topDownForVersion(u"kwin").has_value());
        QCOMPARE(topDown(u"", true), true);
        QCOMPARE(topDown(u"", false), false);
    }
};

QTEST_MAIN(TestOffscreenOrientation)
#include "test_offscreen_orientation.moc"
