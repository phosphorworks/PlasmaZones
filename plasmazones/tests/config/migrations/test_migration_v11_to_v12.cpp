// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_migration_v11_to_v12.cpp
 * @brief Unit tests for the v11 → v12 schema migration (config → config).
 *
 * v12 replaces the style of the displays with a switch. The tests check that:
 *   - the style "None" turns the switch off, and each other value turns it on;
 *   - a config with no style gets no switch, and other keys stay;
 *   - a root at v12 stays as it is;
 *   - an old config file on disk loads with the switch off, once: a user who
 *     then turns the displays on keeps them.
 */

#include "common/engineruntimenamespace.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/Settings.h>
#include "config/configmigration.h"
#include "helpers/IsolatedConfigGuard.h"

using namespace PlasmaZones;
using PlasmaZones::TestHelpers::IsolatedConfigGuard;

namespace {
const QString kVersion = QStringLiteral("_version");
const QString kStyle = QStringLiteral("OsdStyle");
const QString kSwitch = QStringLiteral("ShowOsd");

QJsonObject withEffects(int version, const QJsonObject& effects)
{
    return {{kVersion, version}, {QStringLiteral("Snapping"), QJsonObject{{QStringLiteral("Effects"), effects}}}};
}

QJsonObject readConfig()
{
    QFile f(ConfigDefaults::configFilePath());
    if (!f.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QJsonDocument::fromJson(f.readAll()).object();
}

QJsonObject effectsOf(const QJsonObject& root)
{
    return root.value(QStringLiteral("Snapping")).toObject().value(QStringLiteral("Effects")).toObject();
}
} // namespace

class TestMigrationV11ToV12 : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void testStyleBecomesSwitch_data()
    {
        QTest::addColumn<QJsonValue>("style");
        QTest::addColumn<bool>("shown");
        QTest::newRow("none") << QJsonValue(0) << false;
        QTest::newRow("text") << QJsonValue(1) << true;
        QTest::newRow("preview") << QJsonValue(2) << true;
        QTest::newRow("none in a string") << QJsonValue(QStringLiteral("0")) << false;
        QTest::newRow("none with a fraction") << QJsonValue(0.4) << false;
        QTest::newRow("no style") << QJsonValue(7) << true;
        QTest::newRow("no number") << QJsonValue(QStringLiteral("none")) << true;
    }

    void testStyleBecomesSwitch()
    {
        QFETCH(QJsonValue, style);
        QFETCH(bool, shown);
        const QJsonObject other{{QStringLiteral("ShowNumbers"), true}};
        QJsonObject before = other;
        before.insert(kStyle, style);
        QJsonObject root = withEffects(11, before);

        ConfigMigration::migrateV11ToV12(root);

        QJsonObject after = other;
        after.insert(kSwitch, shown);
        QCOMPARE(root, withEffects(12, after));
    }

    void testAbsentStyleWritesNothing()
    {
        QJsonObject empty{{kVersion, 11}};
        ConfigMigration::migrateV11ToV12(empty);
        QCOMPARE(empty, (QJsonObject{{kVersion, 12}}));

        const QJsonObject numbers{{QStringLiteral("ShowNumbers"), false}};
        QJsonObject root = withEffects(11, numbers);
        ConfigMigration::migrateV11ToV12(root);
        QCOMPARE(root, withEffects(12, numbers));
    }

    void testAlreadyAtV12IsLeftAlone()
    {
        const QJsonObject before = withEffects(12, {{kStyle, 0}});
        QJsonObject root = before;
        ConfigMigration::migrateV11ToV12(root);
        QCOMPARE(root, before);
    }

    /// The step of version 1 carries the style, so that it reaches this step.
    void testIniFileOfVersion1KeepsTheDisplaysOff()
    {
        IsolatedConfigGuard guard;
        const QString path = ConfigMigration::legacyConfigFilePath();
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("[Display]\nOsdStyle=0\n");
        }
        QVERIFY(ConfigMigration::ensureJsonConfig());
        QCOMPARE(effectsOf(readConfig()).value(kSwitch), QJsonValue(false));
    }

    /// The file of a released version with the style "None".
    void testOldFileKeepsTheDisplaysOffOnce()
    {
        IsolatedConfigGuard guard;
        const QString path = ConfigDefaults::configFilePath();
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(QJsonDocument(withEffects(11, {{kStyle, 0}})).toJson());
        }

        QVERIFY(ConfigMigration::ensureJsonConfig());
        QCOMPARE(readConfig().value(kVersion).toInt(), ConfigSchemaVersion);
        QVERIFY(!effectsOf(readConfig()).contains(kStyle));
        {
            Settings settings;
            QVERIFY(!settings.showOsd());
            settings.setShowOsd(true);
            settings.save();
        }
        QVERIFY(ConfigMigration::ensureJsonConfig());
        QVERIFY(Settings().showOsd());
    }
};

QTEST_MAIN(TestMigrationV11ToV12)
#include "test_migration_v11_to_v12.moc"
