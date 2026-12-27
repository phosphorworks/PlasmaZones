// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_kzones_importer.cpp
 * @brief Verifies KZonesImporter converts layouts and app rules and persists
 *        them directly through LayoutRegistry and RuleStore with zero D-Bus
 *        or daemon dependency.
 */

#include "common/hostsettings.h"
#include "helpers/IsolatedConfigGuard.h"
#include "utils/kzonesimporter.h"

#include <PhosphorEngineRules/ActionParams.h>
#include <PhosphorEngineRules/ActionTypes.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorRules/RuleStore.h>
#include <PhosphorZones/Layout.h>
#include <PhosphorZones/LayoutRegistry.h>

#include "config/configmigration.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

using namespace PlasmaZones;
using PlasmaZones::TestHelpers::IsolatedConfigGuard;

namespace {

QString kwinrcPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/kwinrc");
}

} // namespace

class TestKZonesImporter : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        PlasmaZones::initPlasmaZonesHost();
    }

    void hasKZonesConfig_detectsPresenceInKwinrc()
    {
        IsolatedConfigGuard guard;
        QVERIFY(!KZonesImporter::hasKZonesConfig());

        QSettings kwinrc(kwinrcPath(), QSettings::IniFormat);
        kwinrc.beginGroup(QStringLiteral("Script-kzones"));
        kwinrc.setValue(QStringLiteral("layoutsJson"), QStringLiteral("   "));
        kwinrc.endGroup();
        kwinrc.sync();
        QVERIFY(!KZonesImporter::hasKZonesConfig());

        kwinrc.beginGroup(QStringLiteral("Script-kzones"));
        kwinrc.setValue(QStringLiteral("layoutsJson"), QStringLiteral("[{\"name\":\"Demo\",\"zones\":[]}]"));
        kwinrc.endGroup();
        kwinrc.sync();
        QVERIFY(KZonesImporter::hasKZonesConfig());
    }

    /// The old settings are not converted yet. An import makes no rules.json, which the conversion would take as its
    /// own.
    void anImportWaitsForTheConversion()
    {
        IsolatedConfigGuard guard;
        QFile ini(ConfigMigration::legacyConfigFilePath());
        QVERIFY(ini.open(QIODevice::WriteOnly) && ini.write("[Display]\n") > 0);
        ini.close();
        const QJsonObject zone{{QStringLiteral("x"), 0},
                               {QStringLiteral("y"), 0},
                               {QStringLiteral("width"), 100},
                               {QStringLiteral("height"), 100},
                               {QStringLiteral("applications"), QJsonArray{QStringLiteral("firefox")}}};
        const QJsonArray layouts{
            QJsonObject{{QStringLiteral("name"), QStringLiteral("One")}, {QStringLiteral("zones"), QJsonArray{zone}}}};
        const KZonesImporter::ImportResult refused = KZonesImporter::importLayouts(layouts);
        QCOMPARE(refused.imported, 0);
        QCOMPARE(
            refused.message,
            QStringLiteral("Your old settings could not be converted yet. Log out and log in again to try again."));
        QVERIFY(!QFile::exists(PhosphorEngineRuntime::ConfigDefaults::rulesFilePath()));

        QVERIFY(ini.remove());
        QCOMPARE(KZonesImporter::importLayouts(layouts).imported, 1);
        QVERIFY(QFile::exists(PhosphorEngineRuntime::ConfigDefaults::rulesFilePath()));
    }

    void importFromKwinrc_persistsLayoutsAndSnapRulesToDisk()
    {
        IsolatedConfigGuard guard;

        const QJsonArray kzones{
            QJsonObject{
                {QStringLiteral("name"), QStringLiteral("  Dev Split  ")},
                {QStringLiteral("padding"), 12},
                {QStringLiteral("zones"),
                 QJsonArray{
                     // Zero-area zone must be skipped without leaving a gap in zone numbers.
                     QJsonObject{{QStringLiteral("x"), 0},
                                 {QStringLiteral("y"), 0},
                                 {QStringLiteral("width"), 0},
                                 {QStringLiteral("height"), 100}},
                     QJsonObject{{QStringLiteral("x"), 0},
                                 {QStringLiteral("y"), 0},
                                 {QStringLiteral("width"), 50},
                                 {QStringLiteral("height"), 100},
                                 {QStringLiteral("applications"),
                                  QJsonArray{QStringLiteral("org.kde.konsole"), QStringLiteral("firefox")}}},
                     QJsonObject{{QStringLiteral("x"), 50},
                                 {QStringLiteral("y"), 0},
                                 {QStringLiteral("width"), 50},
                                 {QStringLiteral("height"), 100},
                                 {QStringLiteral("applications"), QJsonArray{QStringLiteral("firefox")}}},
                 }},
            },
        };

        QSettings kwinrc(kwinrcPath(), QSettings::IniFormat);
        kwinrc.beginGroup(QStringLiteral("Script-kzones"));
        kwinrc.setValue(QStringLiteral("layoutsJson"),
                        QString::fromUtf8(QJsonDocument(kzones).toJson(QJsonDocument::Compact)));
        kwinrc.endGroup();
        kwinrc.sync();

        const KZonesImporter::ImportResult result = KZonesImporter::importFromKwinrc();
        QCOMPARE(result.imported, 1);
        QVERIFY(!result.pendingSelectLayoutId.isEmpty());
        QVERIFY(!result.message.isEmpty());

        // Verify persisted layout on disk via a fresh LayoutRegistry.
        PhosphorRules::RuleStore ruleStore(PhosphorEngineRuntime::ConfigDefaults::rulesFilePath());
        ruleStore.load();
        PhosphorZones::LayoutRegistry registry(&ruleStore, PhosphorEngineRuntime::ConfigDefaults::layoutsSubdir());
        registry.loadLayouts();

        const QUuid importedUuid = QUuid::fromString(result.pendingSelectLayoutId);
        QVERIFY(!importedUuid.isNull());
        PhosphorZones::Layout* layout = registry.layoutById(importedUuid);
        QVERIFY(layout != nullptr);
        QCOMPARE(layout->name(), QStringLiteral("Dev Split"));
        QCOMPARE(layout->zonePadding(), 12);
        QCOMPARE(layout->zones().size(), 2);
        QCOMPARE(layout->zones().at(0)->zoneNumber(), 1);
        QCOMPARE(layout->zones().at(1)->zoneNumber(), 2);

        // Verify persisted SnapToZone rules in rules.json (first zone wins for firefox).
        QCOMPARE(ruleStore.count(), 2);
        QHash<QString, int> appZones;
        for (const PhosphorRules::Rule& rule : ruleStore.ruleSet().rules()) {
            QVERIFY(rule.enabled);
            QVERIFY(rule.match.isLeaf());
            QCOMPARE(rule.match.predicate().field, PhosphorRules::Field::AppId);
            QCOMPARE(rule.match.predicate().op, PhosphorRules::Operator::AppIdMatches);
            QCOMPARE(rule.actions.size(), 1);
            QCOMPARE(rule.actions.constFirst().type, QString(PhosphorEngineRules::ActionType::SnapToZone));
            const QJsonArray zones =
                rule.actions.constFirst().params.value(QString(PhosphorEngineRules::ActionParam::Zones)).toArray();
            QCOMPARE(zones.size(), 1);
            appZones.insert(rule.match.predicate().value.toString(), zones.first().toInt());
        }
        QCOMPARE(appZones.value(QStringLiteral("org.kde.konsole")), 1);
        QCOMPARE(appZones.value(QStringLiteral("firefox")), 1);
    }

    void importFromFile_handlesBomSingleObjectAndErrors()
    {
        IsolatedConfigGuard guard;
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        // Missing path / empty path.
        QCOMPARE(KZonesImporter::importFromFile(QString()).imported, 0);
        QCOMPARE(KZonesImporter::importFromFile(tempDir.filePath(QStringLiteral("missing.json"))).imported, 0);

        // Malformed JSON.
        const QString badPath = tempDir.filePath(QStringLiteral("bad.json"));
        {
            QFile f(badPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("{ not json");
        }
        QCOMPARE(KZonesImporter::importFromFile(badPath).imported, 0);

        // Single layout object with UTF-8 BOM.
        const QString bomPath = tempDir.filePath(QStringLiteral("single-bom.json"));
        const QJsonObject single{
            {QStringLiteral("name"), QStringLiteral("Single Object")},
            {QStringLiteral("zones"),
             QJsonArray{QJsonObject{{QStringLiteral("x"), 0},
                                    {QStringLiteral("y"), 0},
                                    {QStringLiteral("width"), 100},
                                    {QStringLiteral("height"), 100}}}},
        };
        {
            QFile f(bomPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("\xEF\xBB\xBF");
            f.write(QJsonDocument(single).toJson(QJsonDocument::Compact));
        }

        const KZonesImporter::ImportResult res = KZonesImporter::importFromFile(bomPath);
        QCOMPARE(res.imported, 1);
        QVERIFY(!res.pendingSelectLayoutId.isEmpty());
    }
};

QTEST_MAIN(TestKZonesImporter)
#include "test_kzones_importer.moc"
