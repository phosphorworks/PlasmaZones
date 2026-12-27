// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_migration_v10_to_v11.cpp
 * @brief Unit tests for the v10 → v11 schema migration: the premade
 *        capture-overlay rules.
 *
 * The step leaves a marker key, and seedCaptureOverlayRules adds the rules to
 * rules.json once in the finalize pass. The tests check that:
 *   - the step stamps 11 and the marker on the live config, the version only
 *     on a profile delta, and leaves a root at v11 alone;
 *   - a converted rules.json gets each rule it lacks, and keeps a rule the user
 *     edited, and the marker goes;
 *   - a rule that the user deletes later does not come back;
 *   - a fresh install gets the rules, and no marker stays.
 */

#include <QDir>
#include "common/engineruntimenamespace.h"
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTest>
#include <QUuid>

#include <PhosphorEngineRules/ActionTypes.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorRules/MatchExpression.h>
#include <PhosphorRules/MatchTypes.h>
#include <PhosphorRules/Rule.h>
#include <PhosphorRules/RuleAction.h>
#include <PhosphorRules/RuleSet.h>
#include "config/configmigration.h"
#include "helpers/IsolatedConfigGuard.h"

using namespace PlasmaZones;
using PlasmaZones::TestHelpers::IsolatedConfigGuard;

namespace {
const QString kVersion = QStringLiteral("_version");
const QString kMarker = QStringLiteral("_v11CaptureOverlayRulesStash");

/// The ids, derived here from the spec (UUIDv5 over the frozen namespace and
/// the length-prefixed segment), so a change to either is caught: the
/// seeding finds a present rule by its id.
QUuid expectedId(const QString& segment)
{
    const QUuid ns(QStringLiteral("{3c6d2a1e-8f47-4b5a-9e21-7d0c4b6a1f38}"));
    return QUuid::createUuidV5(ns, QString::number(segment.size()) + QLatin1Char(':') + segment);
}
QList<QUuid> expectedIds()
{
    return {expectedId(QStringLiteral("spectacle-region-editor")), expectedId(QStringLiteral("flameshot-capture")),
            expectedId(QStringLiteral("portal-region-selector"))};
}

void writeJson(const QString& path, const QJsonObject& root)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(QJsonDocument(root).toJson());
}

QJsonObject readJson(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QJsonDocument::fromJson(f.readAll()).object();
}

PhosphorRules::Rule userRule()
{
    PhosphorRules::Rule rule;
    rule.id = QUuid::createUuid();
    rule.name = QStringLiteral("float dolphin");
    rule.enabled = true;
    rule.priority = 299;
    rule.match = PhosphorRules::MatchExpression::makeLeaf(PhosphorRules::Field::AppId, PhosphorRules::Operator::Equals,
                                                          QStringLiteral("org.kde.dolphin"));
    PhosphorRules::RuleAction action;
    action.type = QString(PhosphorEngineRules::ActionType::Float);
    rule.actions.append(action);
    return rule;
}
} // namespace

class TestMigrationV10ToV11 : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void testStepStampsVersionAndMarker()
    {
        QJsonObject root{{kVersion, 10},
                         {QStringLiteral("Animations"), QJsonObject{{QStringLiteral("Enabled"), true}}}};
        ConfigMigration::migrateV10ToV11(root, /*liveConfig=*/true);
        QCOMPARE(root.value(kVersion).toInt(), 11);
        QVERIFY(root.value(kMarker).toBool());
        QVERIFY(root.value(QStringLiteral("Animations")).toObject().value(QStringLiteral("Enabled")).toBool());
    }

    /// A profile delta or an imported file: only the version, or applying the
    /// profile later would bring back a rule the user deleted.
    void testProfileDeltaGetsNoMarker()
    {
        QJsonObject root{{kVersion, 10}};
        ConfigMigration::migrateV10ToV11(root, /*liveConfig=*/false);
        QCOMPARE(root, (QJsonObject{{kVersion, 11}}));
    }

    void testAlreadyAtV11IsLeftAlone()
    {
        const QJsonObject before{{kVersion, 11}};
        QJsonObject root = before;
        ConfigMigration::migrateV10ToV11(root, /*liveConfig=*/true);
        QCOMPARE(root, before);
    }

    /// An upgrade from v10: the rules are added beside the user's own, a
    /// premade rule the user already edited keeps the edit, and the marker
    /// goes. Deleted afterwards, a rule stays deleted.
    void testSeedingAddsOnceAndNeverResurrects()
    {
        IsolatedConfigGuard guard;
        const QString configPath = ConfigDefaults::configFilePath();
        const QString rulesPath = ConfigDefaults::rulesFilePath();

        PhosphorRules::RuleSet set;
        QVERIFY(set.addRule(userRule()));
        // A second user rule at the top of the Advanced band.
        PhosphorRules::Rule advanced = userRule();
        advanced.priority = 599;
        QVERIFY(set.addRule(advanced));
        // A copy of the Spectacle rule, turned off: already there, so it is
        // not touched.
        PhosphorRules::Rule edited = userRule();
        edited.id = expectedIds().at(0);
        edited.name = QStringLiteral("my spectacle rule");
        edited.enabled = false;
        QVERIFY(set.addRule(edited));
        QDir().mkpath(QFileInfo(rulesPath).absolutePath());
        QVERIFY(set.saveToFile(rulesPath));

        QJsonObject root{{kVersion, 10}};
        ConfigMigration::migrateV10ToV11(root, /*liveConfig=*/true);
        writeJson(configPath, root);

        QVERIFY(ConfigMigration::seedCaptureOverlayRules(configPath));

        auto after = PhosphorRules::RuleSet::loadFromFile(rulesPath);
        QVERIFY(after.has_value());
        QCOMPARE(after->rules().size(), 5);
        for (const QUuid& id : expectedIds()) {
            QVERIFY2(after->ruleById(id).has_value(), qPrintable(id.toString()));
        }
        const auto kept = after->ruleById(expectedIds().at(0));
        QCOMPARE(kept->name, QStringLiteral("my spectacle rule"));
        QVERIFY(!kept->enabled);
        const auto flameshot = after->ruleById(expectedIds().at(1));
        QCOMPARE(flameshot->actions.size(), 1);
        QCOMPARE(flameshot->actions.at(0).type, QString(PhosphorEngineRules::ActionType::ExcludeOwnWorkspace));
        QVERIFY(flameshot->enabled);
        QVERIFY(flameshot->priority > 0);
        // An added rule takes the highest free priority of its band: the
        // user's rules hold 299 and 599, the tops of the two bands.
        QCOMPARE(after->ruleById(expectedIds().at(2))->priority, 298);
        QCOMPARE(flameshot->priority, 598);
        QSet<int> priorities;
        for (const PhosphorRules::Rule& rule : after->rules()) {
            if (rule.id != expectedIds().at(0)) {
                QVERIFY2(!priorities.contains(rule.priority), qPrintable(rule.name));
                priorities.insert(rule.priority);
            }
        }
        QVERIFY2(!readJson(configPath).contains(kMarker), "the marker must go once the rules are in");

        // The user deletes the Flameshot rule. The next start, through the
        // whole migration and every finalizer, adds nothing.
        QVERIFY(after->removeRule(expectedIds().at(1)));
        QVERIFY(after->saveToFile(rulesPath));
        ConfigMigration::resetMigrationGuardForTesting();
        QVERIFY(ConfigMigration::ensureJsonConfig());
        auto again = PhosphorRules::RuleSet::loadFromFile(rulesPath);
        QVERIFY(again.has_value());
        QVERIFY2(!again->ruleById(expectedIds().at(1)).has_value(), "a deleted premade rule came back");
        QCOMPARE(again->rules().size(), 4);
    }

    void testSeedingKeepsACopyOfWrongRules_data()
    {
        QTest::addColumn<QJsonObject>("wrong");
        QTest::addColumn<bool>("canCopy");
        QJsonObject wrongMatch = userRule().toJson();
        wrongMatch.insert(QStringLiteral("match"), 5);
        QJsonObject wrongAction = userRule().toJson();
        wrongAction.insert(QStringLiteral("actions"),
                           wrongAction.value(QStringLiteral("actions")).toArray() + QJsonValue(5));
        QTest::newRow("a rule") << wrongMatch << true;
        QTest::newRow("an action") << wrongAction << true;
        QTest::newRow("no copy, so no save") << wrongMatch << false;
        QTest::newRow("no mistake") << userRule().toJson() << true;
    }

    /// The loader leaves a wrong rule out, so the save removes it.
    void testSeedingKeepsACopyOfWrongRules()
    {
        QFETCH(QJsonObject, wrong);
        QFETCH(bool, canCopy);
        IsolatedConfigGuard guard;
        const QString configPath = ConfigDefaults::configFilePath();
        const QString rulesPath = ConfigDefaults::rulesFilePath();
        const QString copyPath = rulesPath + QStringLiteral(".corrupt.bak");
        const QJsonObject before{{kVersion, PhosphorRules::RuleSet::SchemaVersion},
                                 {QStringLiteral("rules"), QJsonArray{userRule().toJson(), wrong}}};
        writeJson(rulesPath, before);
        if (!canCopy) {
            // Each name for a copy is taken.
            writeJson(copyPath, {});
            for (int n = 2; n < 100; ++n) {
                writeJson(copyPath + QLatin1Char('.') + QString::number(n), {});
            }
        }
        QJsonObject root{{kVersion, 10}};
        ConfigMigration::migrateV10ToV11(root, /*liveConfig=*/true);
        writeJson(configPath, root);

        QCOMPARE(ConfigMigration::seedCaptureOverlayRules(configPath), canCopy);
        QCOMPARE(readJson(rulesPath) == before, !canCopy);
        if (canCopy) {
            const bool isWrong = QByteArray(QTest::currentDataTag()) != "no mistake";
            QCOMPARE(readJson(copyPath), isWrong ? before : QJsonObject());
        }
    }

    /// A store that does not load keeps the marker through a whole start,
    /// in which the v4 finalizer puts the store aside. A store that the user
    /// puts back then gets the rules.
    void testUnloadableStoreKeepsTheMarker()
    {
        IsolatedConfigGuard guard;
        const QString configPath = ConfigDefaults::configFilePath();
        const QString rulesPath = ConfigDefaults::rulesFilePath();
        QDir().mkpath(QFileInfo(rulesPath).absolutePath());
        {
            QFile f(rulesPath);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("{ not json");
        }
        writeJson(configPath, QJsonObject{{kVersion, 10}});

        ConfigMigration::resetMigrationGuardForTesting();
        ConfigMigration::ensureJsonConfig();
        QVERIFY2(readJson(configPath).contains(kMarker), "the marker must stay while the store does not load");

        // The user puts back a store that loads and holds none of the rules.
        QFile::remove(rulesPath);
        PhosphorRules::RuleSet set;
        const PhosphorRules::Rule mine = userRule();
        QVERIFY(set.addRule(mine));
        QVERIFY(set.saveToFile(rulesPath));
        ConfigMigration::resetMigrationGuardForTesting();
        QVERIFY(ConfigMigration::ensureJsonConfig());
        auto after = PhosphorRules::RuleSet::loadFromFile(rulesPath);
        QVERIFY(after.has_value());
        for (const QUuid& id : expectedIds()) {
            QVERIFY2(after->ruleById(id).has_value(), qPrintable(id.toString()));
        }
        QVERIFY(after->ruleById(mine.id).has_value());
        QVERIFY(!readJson(configPath).contains(kMarker));
    }

    /// A fresh install builds rules.json with the rules, and the chain leaves
    /// no marker behind.
    void testFreshInstallSeedsTheRules()
    {
        IsolatedConfigGuard guard;
        QVERIFY(ConfigMigration::ensureJsonConfig());
        auto set = PhosphorRules::RuleSet::loadFromFile(ConfigDefaults::rulesFilePath());
        QVERIFY(set.has_value());
        for (const QUuid& id : expectedIds()) {
            QVERIFY2(set->ruleById(id).has_value(), qPrintable(id.toString()));
        }
        QVERIFY(!readJson(ConfigDefaults::configFilePath()).contains(kMarker));
    }
};

QTEST_MAIN(TestMigrationV10ToV11)
#include "test_migration_v10_to_v11.moc"
