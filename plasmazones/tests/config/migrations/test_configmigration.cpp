// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QTest>
#include <QRegularExpression>
#include <QScopeGuard>
#include "common/engineruntimenamespace.h"
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QStandardPaths>
#include <QStringList>
#include <QTextStream>

#include "common/hostsettings.h"
#include "config/configmigration.h"
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/ConfigBackends.h>
#include <PhosphorEngineRuntime/Settings.h>
#include <PhosphorEngineRuntime/SettingsSchema.h>
#include "helpers/IsolatedConfigGuard.h"

#include <PhosphorZones/LayoutSettingsStore.h>

#include <PhosphorConfig/Schema.h>
#include <PhosphorEngineRules/ActionTypes.h>
#include <PhosphorRules/MatchExpression.h>
#include <PhosphorRules/MatchTypes.h>
#include <PhosphorRules/Rule.h>
#include <PhosphorRules/RuleAction.h>
#include <PhosphorRules/RuleSet.h>
#include <PhosphorRules/RuleStore.h>

#include <QHash>
#include <QSet>
#include <QUuid>

#include <chrono>
#include <thread>

#include <unistd.h>

using namespace PlasmaZones;
using namespace std::chrono_literals;
using PlasmaZones::TestHelpers::IsolatedConfigGuard;

class TestConfigMigration : public QObject
{
    Q_OBJECT

private:
    void writeIniFile(const QString& path, const QString& content)
    {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream out(&f);
        out << content;
    }

    QJsonObject readJsonConfig(const QString& path)
    {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            return {};
        }
        return QJsonDocument::fromJson(f.readAll()).object();
    }

private Q_SLOTS:

    // =========================================================================
    // No migration needed
    // =========================================================================

    void testFreshInstall_noFiles()
    {
        IsolatedConfigGuard guard;
        // No old config, no new config
        QVERIFY(ConfigMigration::ensureJsonConfig());
        // No JSON file created (fresh install gets defaults on first save)
        QVERIFY(!QFile::exists(ConfigDefaults::configFilePath()));
    }

    void testJsonAlreadyAtCurrentVersion()
    {
        IsolatedConfigGuard guard;
        // Create JSON config at current schema version — should be a no-op
        QDir().mkpath(QFileInfo(ConfigDefaults::configFilePath()).absolutePath());
        QFile f(ConfigDefaults::configFilePath());
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QStringLiteral("{\"_version\":%1}").arg(PlasmaZones::ConfigSchemaVersion).toUtf8());
        f.close();

        QVERIFY(ConfigMigration::ensureJsonConfig());
    }

    void testJsonAtOlderVersion_runsMigration()
    {
        IsolatedConfigGuard guard;
        // Create JSON config at v1 — migration chain should upgrade to current version
        QDir().mkpath(QFileInfo(ConfigDefaults::configFilePath()).absolutePath());
        QFile f(ConfigDefaults::configFilePath());
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{\"_version\":1}");
        f.close();

        QVERIFY(ConfigMigration::ensureJsonConfig());

        QJsonObject root = readJsonConfig(ConfigDefaults::configFilePath());
        QCOMPARE(root.value(QStringLiteral("_version")).toInt(), PlasmaZones::ConfigSchemaVersion);
    }

    // =========================================================================
    // Migration
    // =========================================================================

    /// The conversion of the INI fails, and a program goes on. Its save does not hide the INI, and the next start
    /// converts it.
    void testAFailedConversionIsTriedAgain_data()
    {
        QTest::addColumn<bool>("isDaemon");
        QTest::newRow("the daemon") << true;
        QTest::newRow("the settings app") << false;
    }
    void testAFailedConversionIsTriedAgain()
    {
        QFETCH(const bool, isDaemon);
        IsolatedConfigGuard guard;
        const auto restoreHandling = qScopeGuard([] {
            ConfigMigration::setCorruptConfigHandling(ConfigMigration::CorruptConfigHandling::Quarantine);
        });
        ConfigMigration::setCorruptConfigHandling(isDaemon ? ConfigMigration::CorruptConfigHandling::Quarantine
                                                           : ConfigMigration::CorruptConfigHandling::LeaveInPlace);
        const QString ini = ConfigMigration::legacyConfigFilePath();
        writeIniFile(ini, QStringLiteral("[Display]\nShowOnAllMonitors=true\n[WindowTracking]\nLast=one\n"));
        // The step to version 2 cannot write its file.
        const QString blocked = ConfigDefaults::sessionFilePath();
        QVERIFY(QDir().mkpath(blocked));
        (void)ConfigMigration::takeFailedConversion();

        const QString path = ConfigDefaults::configFilePath();
        for (int start = 0; start < 2; ++start) {
            // The user gets one message for all tries.
            QVERIFY(!ConfigMigration::ensureJsonConfigWithRetries(1ms));
            QVERIFY(QFile::exists(ini));
            QVERIFY(ConfigMigration::takeFailedConversion());
            const auto backend = PhosphorEngineRuntime::createDefaultConfigBackend();
            QVERIFY(backend->loadFailed());
            backend->group(QStringLiteral("Display"))->writeBool(QStringLiteral("Other"), true);
            QVERIFY(!backend->sync());
            QVERIFY(!QFile::exists(path));
        }

        QVERIFY(QDir().rmdir(blocked));
        const auto backend = PhosphorEngineRuntime::createDefaultConfigBackend();
        QVERIFY(ConfigMigration::ensureJsonConfig());
        QVERIFY(!ConfigMigration::takeFailedConversion());
        QVERIFY(!QFile::exists(ini));
        backend->reparseConfiguration();
        QVERIFY(!backend->loadFailed());
        QCOMPARE(readJsonConfig(path).value(QStringLiteral("_version")).toInt(), PlasmaZones::ConfigSchemaVersion);
        QVERIFY(PhosphorEngineRuntime::Settings().showZonesOnAllMonitors());
    }

    /// An old file is there, but it cannot be opened. The conversion waits for it, and the next start that can read it
    /// converts it.
    void testAnUnreadableOldFileWaits_data()
    {
        QTest::addColumn<bool>("isIni");
        QTest::newRow("the INI file") << true;
        QTest::newRow("assignments.json") << false;
    }
    void testAnUnreadableOldFileWaits()
    {
        if (::geteuid() == 0) {
            QSKIP("Root can read each file.");
        }
        QFETCH(const bool, isIni);
        IsolatedConfigGuard guard;
        const QString path = ConfigDefaults::configFilePath();
        const QString old = isIni ? ConfigMigration::legacyConfigFilePath()
                                  : QFileInfo(path).absolutePath() + QStringLiteral("/assignments.json");
        QVERIFY(QDir().mkpath(QFileInfo(old).absolutePath()));
        QFile file(old);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write(isIni ? "[Display]\nShowOnAllMonitors=true\n"
                                 : R"({"Assignment:DP-2": {"Mode": 1, "TilingAlgorithm": "bsp"}})")
                > 0);
        file.close();
        QVERIFY(file.setPermissions(QFile::WriteOwner));
        (void)ConfigMigration::takeFailedConversion();

        QVERIFY(!ConfigMigration::ensureJsonConfig());
        QVERIFY(ConfigMigration::takeFailedConversion());
        QVERIFY(QFile::exists(old));
        QVERIFY(!QFile::exists(path) && !QFile::exists(ConfigDefaults::rulesFilePath()));

        QVERIFY(file.setPermissions(QFile::ReadOwner | QFile::WriteOwner));
        QVERIFY(ConfigMigration::ensureJsonConfig());
        QVERIFY(!QFile::exists(old));
        if (isIni) {
            QVERIFY(PhosphorEngineRuntime::Settings().showZonesOnAllMonitors());
        } else {
            QFile rules(ConfigDefaults::rulesFilePath());
            QVERIFY(rules.open(QIODevice::ReadOnly));
            QVERIFY(rules.readAll().contains("DP-2"));
        }
    }

    /// An old INI file has assignments of its own. A faulty assignments.json leaves a copy.
    void testAnIniKeepsAFaultyAssignmentsFile()
    {
        IsolatedConfigGuard guard;
        const QString assignments =
            QFileInfo(ConfigDefaults::configFilePath()).absolutePath() + QStringLiteral("/assignments.json");
        QVERIFY(QDir().mkpath(QFileInfo(assignments).absolutePath()));
        QFile file(assignments);
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write("{\"a\": ") == 6);
        file.close();
        writeIniFile(ConfigMigration::legacyConfigFilePath(), QStringLiteral("[Assignment:DP-3]\nMode=0\n"));

        QVERIFY(ConfigMigration::ensureJsonConfig());
        QFile copy(assignments + QStringLiteral(".corrupt.bak"));
        QVERIFY(copy.open(QIODevice::ReadOnly));
        QCOMPARE(copy.readAll(), QByteArray("{\"a\": "));
    }

    /// The rules are converted already, so an assignments.json that cannot be opened does not stop the conversion.
    void testUnreadableAssignmentsBesideConvertedRules()
    {
        if (::geteuid() == 0) {
            QSKIP("Root can read each file.");
        }
        IsolatedConfigGuard guard;
        const QString path = ConfigDefaults::configFilePath();
        const auto write = [](const QString& name, const QByteArray& text) {
            QFile file(name);
            return QDir().mkpath(QFileInfo(name).absolutePath()) && file.open(QIODevice::WriteOnly)
                && file.write(text) == text.size();
        };
        QVERIFY(ConfigMigration::ensureJsonConfig());
        QVERIFY(QFile::exists(ConfigDefaults::rulesFilePath()));
        QVERIFY(write(path, R"({"_version": 11, "Shaders": {"FrameRate": 47}})"));
        const QString assignments = QFileInfo(path).absolutePath() + QStringLiteral("/assignments.json");
        QVERIFY(write(assignments, "{}"));
        QVERIFY(QFile::setPermissions(assignments, QFile::WriteOwner));

        ConfigMigration::resetMigrationGuardForTesting();
        QVERIFY(ConfigMigration::ensureJsonConfig());
        QCOMPARE(readJsonConfig(path).value(QStringLiteral("_version")).toInt(), PlasmaZones::ConfigSchemaVersion);
    }

    /// The assignments of a failed import do not replace the ones that still wait.
    void testAFailedImportKeepsTheAssignments_data()
    {
        QTest::addColumn<QByteArray>("before");
        QTest::newRow("readable") << QByteArray("{\"Assignment:DP-1\": {\"Mode\": 1}}");
        QTest::newRow("faulty") << QByteArray("{\"a\": ");
        QTest::newRow("no file") << QByteArray();
    }
    void testAFailedImportKeepsTheAssignments()
    {
        QFETCH(const QByteArray, before);
        IsolatedConfigGuard guard;
        const QString path = ConfigDefaults::configFilePath();
        const QString folder = QFileInfo(path).absolutePath();
        QVERIFY(QDir().mkpath(folder));
        QFile file(folder + QStringLiteral("/assignments.json"));
        if (!before.isEmpty()) {
            QVERIFY(file.open(QIODevice::WriteOnly) && file.write(before) == before.size());
            file.close();
        }
        // The import writes its assignments, but it cannot write the session.
        QVERIFY(QDir().mkpath(ConfigDefaults::sessionFilePath()));
        const QString ini = folder + QStringLiteral("/other.ini");
        writeIniFile(ini, QStringLiteral("[WindowTracking]\nLast=one\n[Assignment:DP-3]\nMode=0\n"));

        QVERIFY(!ConfigMigration::convertLegacyConfig(ini, path));
        QCOMPARE(file.exists(), !before.isEmpty());
        if (file.exists()) {
            QVERIFY(file.open(QIODevice::ReadOnly));
            QCOMPARE(file.readAll(), before);
        }
    }

    /// An import replaces the settings. It works beside a faulty assignments.json, and keeps a copy of that file.
    void testAnImportKeepsAFaultyAssignmentsFile()
    {
        IsolatedConfigGuard guard;
        const auto restoreHandling = qScopeGuard([] {
            ConfigMigration::setCorruptConfigHandling(ConfigMigration::CorruptConfigHandling::Quarantine);
        });
        ConfigMigration::setCorruptConfigHandling(ConfigMigration::CorruptConfigHandling::LeaveInPlace);
        const QString path = ConfigDefaults::configFilePath();
        const QString assignments = QFileInfo(path).absolutePath() + QStringLiteral("/assignments.json");
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        QFile file(assignments);
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write("{\"a\": ") == 6);
        file.close();
        const QString ini = QFileInfo(path).absolutePath() + QStringLiteral("/other.ini");
        writeIniFile(ini, QStringLiteral("[Display]\nShowOnAllMonitors=true\n[Assignment:DP-3]\nMode=0\n"));

        // The file waits again when the import fails.
        QVERIFY(!ConfigMigration::convertLegacyConfig(ini + QStringLiteral(".missing"), path));
        QVERIFY(QFile::exists(assignments));

        QVERIFY(ConfigMigration::convertLegacyConfig(ini, path));
        QFile copy(assignments + QStringLiteral(".corrupt.bak"));
        QVERIFY(copy.open(QIODevice::ReadOnly));
        QCOMPARE(copy.readAll(), QByteArray("{\"a\": "));
    }

    /// A faulty config.json moves away while the INI is there. The message says which settings the user has now.
    void testAReplacedConfigTellsTheResult_data()
    {
        QTest::addColumn<bool>("converts");
        QTest::newRow("the INI converts") << true;
        QTest::newRow("the INI does not convert") << false;
    }
    void testAReplacedConfigTellsTheResult()
    {
        QFETCH(const bool, converts);
        IsolatedConfigGuard guard;
        writeIniFile(ConfigMigration::legacyConfigFilePath(),
                     QStringLiteral("[Display]\nShowOnAllMonitors=true\n[WindowTracking]\nLast=one\n"));
        const QString path = ConfigDefaults::configFilePath();
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write("{\"a\": ") > 0);
        file.close();
        if (!converts) {
            QVERIFY(QDir().mkpath(ConfigDefaults::sessionFilePath()));
        }
        (void)ConfigMigration::takeFileMessages();
        (void)ConfigMigration::takeFailedConversion();

        QCOMPARE(ConfigMigration::ensureJsonConfigWithRetries(1ms), converts);
        const QStringList messages = ConfigMigration::takeFileMessages();
        QCOMPARE(messages.size(), 1);
        QVERIFY2(messages.constFirst().contains(QLatin1String("defaults")) != converts,
                 qPrintable(messages.constFirst()));
        QCOMPARE(ConfigMigration::takeFailedConversion(), !converts);
    }

    /// config.json is a link to a file that no program can write, as a package manager makes it. Its known keys apply,
    /// the rules can be saved, and the start does not wait.
    void testAReadOnlyConfigDoesNotWait_data()
    {
        QTest::addColumn<QByteArray>("version");
        QTest::newRow("no version") << QByteArray();
        QTest::newRow("an old version") << QByteArray(R"("_version": 10, )");
    }
    void testAReadOnlyConfigDoesNotWait()
    {
        if (::geteuid() == 0) {
            QSKIP("Root can write a file that is read-only.");
        }
        QFETCH(const QByteArray, version);
        IsolatedConfigGuard guard;
        const QString path = ConfigDefaults::configFilePath();
        const QDir dir = QFileInfo(path).dir();
        QVERIFY(dir.mkpath(QStringLiteral("store")));
        const QString target = dir.filePath(QStringLiteral("store/config.json"));
        QFile file(target);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write("{" + version + R"("Unknown": {"a": 1}})") > 0);
        file.close();
        QVERIFY(file.setPermissions(QFile::ReadOwner));
        QVERIFY(QFile::link(target, path));
        // The assignments of the user wait too, but the rules are saved as before.
        QFile assignments(dir.filePath(QStringLiteral("assignments.json")));
        QVERIFY(assignments.open(QIODevice::WriteOnly) && assignments.write("{}") == 2);
        assignments.close();

        QElapsedTimer timer;
        timer.start();
        QVERIFY(!ConfigMigration::ensureJsonConfigWithRetries(10s));
        QVERIFY(timer.elapsed() < 10000);
        QVERIFY(!ConfigMigration::takeFailedConversion());
        QVERIFY(!ConfigMigration::conversionIsDue({}));
        PhosphorRules::RuleStore store(ConfigDefaults::rulesFilePath());
        const PhosphorEngineRuntime::Settings settings(&store, nullptr);
        QVERIFY(!settings.configUnreadable() && store.maySave());
    }

    /// The conversion fails for a moment only. The daemon tries it again before it starts, and tells nothing.
    void testARetryConvertsAfterAShortFault()
    {
        IsolatedConfigGuard guard;
        writeIniFile(ConfigMigration::legacyConfigFilePath(),
                     QStringLiteral("[Display]\nShowOnAllMonitors=true\n[WindowTracking]\nLast=one\n"));
        const QString blocked = ConfigDefaults::sessionFilePath();
        QVERIFY(QDir().mkpath(blocked));
        (void)ConfigMigration::takeFailedConversion();
        std::jthread other([blocked] {
            std::this_thread::sleep_for(500ms);
            QDir().rmdir(blocked);
        });
        QVERIFY(ConfigMigration::ensureJsonConfigWithRetries(2s));
        QVERIFY(!ConfigMigration::takeFailedConversion());
        QVERIFY(PhosphorEngineRuntime::Settings().showZonesOnAllMonitors());
    }

    /// The migration of an old config.json fails. The file stays as it was, and the user gets a message.
    void testAFailedMigrationLeavesTheFile_data()
    {
        QTest::addColumn<QByteArray>("version");
        QTest::newRow("version 1") << QByteArray(R"(, "_version": 1)");
        QTest::newRow("no version") << QByteArray();
    }
    void testAFailedMigrationLeavesTheFile()
    {
        QFETCH(const QByteArray, version);
        IsolatedConfigGuard guard;
        const QString path = ConfigDefaults::configFilePath();
        const QByteArray old = R"({"WindowTracking": {"Last": "one"})" + version + "}";
        const auto bytes = [&path] {
            QFile file(path);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write(old) == old.size());
        file.close();
        // The step to version 2 cannot write its file.
        QVERIFY(QDir().mkpath(ConfigDefaults::sessionFilePath()));
        (void)ConfigMigration::takeFailedConversion();
        QVERIFY(!ConfigMigration::ensureJsonConfig());
        QVERIFY(ConfigMigration::takeFailedConversion());
        const auto backend = PhosphorEngineRuntime::createDefaultConfigBackend();
        QVERIFY(backend->loadFailed());
        backend->group(QStringLiteral("Display"))->writeBool(QStringLiteral("Other"), true);
        QVERIFY(!backend->sync());
        QCOMPARE(bytes(), old);
    }

    /// A user makes a small config.json by hand while the program runs, and it has no version. No conversion failed on
    /// it, so it applies, and a save of it works.
    void testAHandmadeConfigWithoutAVersionApplies()
    {
        IsolatedConfigGuard guard;
        QVERIFY(ConfigMigration::ensureJsonConfig());
        PhosphorEngineRuntime::Settings settings;
        const bool value = !settings.showZonesOnAllMonitors();
        const QString path = ConfigDefaults::configFilePath();
        const QJsonObject display{{QStringLiteral("ShowOnAllMonitors"), value}};
        const QJsonObject behavior{{QStringLiteral("Display"), display}};
        const QByteArray byHand = QJsonDocument(QJsonObject{{QStringLiteral("Snapping"),
                                                             QJsonObject{{QStringLiteral("Behavior"), behavior}}}})
                                      .toJson();
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write(byHand) == byHand.size());
        file.close();
        settings.load();
        QVERIFY(!settings.configUnreadable());
        QCOMPARE(settings.showZonesOnAllMonitors(), value);
        settings.setShowOsd(!settings.showOsd());
        const int duration = settings.animationDuration() + 10;
        settings.setAnimationDuration(duration);
        QVERIFY(settings.save());
        QCOMPARE(PhosphorEngineRuntime::Settings().showZonesOnAllMonitors(), value);

        // The next start does not convert it as version 1, which has other keys in groups of the same name.
        ConfigMigration::resetMigrationGuardForTesting();
        QVERIFY(ConfigMigration::ensureJsonConfig());
        const PhosphorEngineRuntime::Settings next;
        QCOMPARE(next.animationDuration(), duration);
        QCOMPARE(next.showZonesOnAllMonitors(), value);
    }

    void testMigrateBasicSettings()
    {
        IsolatedConfigGuard guard;
        writeIniFile(ConfigMigration::legacyConfigFilePath(),
                     QStringLiteral("[Activation]\n"
                                    "SnappingEnabled=true\n"
                                    "ToggleActivation=false\n"
                                    "\n"
                                    "[Display]\n"
                                    "ShowOnAllMonitors=true\n"));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        // JSON config should exist
        QVERIFY(QFile::exists(ConfigDefaults::configFilePath()));

        // Old file should be renamed to .bak
        QVERIFY(!QFile::exists(ConfigMigration::legacyConfigFilePath()));
        QVERIFY(QFile::exists(ConfigMigration::legacyConfigFilePath() + QStringLiteral(".bak")));

        // Verify content
        QJsonObject root = readJsonConfig(ConfigDefaults::configFilePath());
        QCOMPARE(root.value(QStringLiteral("_version")).toInt(), PlasmaZones::ConfigSchemaVersion);

        QJsonObject snapping = root.value(QStringLiteral("Snapping")).toObject();
        QCOMPARE(snapping.value(QStringLiteral("Enabled")).toBool(), true);

        QJsonObject behavior = snapping.value(QStringLiteral("Behavior")).toObject();
        QCOMPARE(behavior.value(QStringLiteral("ToggleActivation")).toBool(), false);

        QJsonObject behaviorDisplay = behavior.value(QStringLiteral("Display")).toObject();
        QCOMPARE(behaviorDisplay.value(QStringLiteral("ShowOnAllMonitors")).toBool(), true);
    }

    void testMigrateColors()
    {
        IsolatedConfigGuard guard;
        // UseSystemColors=false pins the colors as USER picks: the v5→v6
        // color conversion keeps pinned colors but drops palette-following
        // ones, and an absent UseSystemColors defaulted to following.
        writeIniFile(ConfigMigration::legacyConfigFilePath(),
                     QStringLiteral("[Appearance]\n"
                                    "UseSystemColors=false\n"
                                    "HighlightColor=82,148,226,255\n"
                                    "BorderColor=255,0,0,128\n"));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        QJsonObject root = readJsonConfig(ConfigDefaults::configFilePath());
        QJsonObject snapping = root.value(QStringLiteral("Snapping")).toObject();
        // The v3→v4 step renames the zone-overlay groups Snapping.Appearance.*
        // → Snapping.Zones.*, so the fully-migrated config lands them here.
        QJsonObject zones = snapping.value(QStringLiteral("Zones")).toObject();
        QJsonObject colors = zones.value(QStringLiteral("Colors")).toObject();

        // Colors should be converted to hex
        QString highlight = colors.value(QStringLiteral("Highlight")).toString();
        QVERIFY2(highlight.startsWith(QLatin1Char('#')),
                 qPrintable(QStringLiteral("Expected hex color, got: ") + highlight));

        // Verify the hex parses back to the original color
        QColor c(highlight);
        QCOMPARE(c.red(), 82);
        QCOMPARE(c.green(), 148);
        QCOMPARE(c.blue(), 226);
        QCOMPARE(c.alpha(), 255);
    }

    void testMigrateJsonTriggers()
    {
        IsolatedConfigGuard guard;
        writeIniFile(ConfigMigration::legacyConfigFilePath(),
                     QStringLiteral("[Activation]\n"
                                    "DragActivationTriggers=[{\"modifier\":2,\"mouseButton\":0}]\n"));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        QJsonObject root = readJsonConfig(ConfigDefaults::configFilePath());
        QJsonObject snapping = root.value(QStringLiteral("Snapping")).toObject();
        QJsonObject behavior = snapping.value(QStringLiteral("Behavior")).toObject();

        // Should be stored as native JSON array, not a string
        QJsonValue triggers = behavior.value(QStringLiteral("Triggers"));
        QVERIFY2(triggers.isArray(), "Triggers should be a native JSON array after migration");

        QJsonArray arr = triggers.toArray();
        QCOMPARE(arr.size(), 1);
        QCOMPARE(arr[0].toObject().value(QStringLiteral("modifier")).toInt(), 2);
        QCOMPARE(arr[0].toObject().value(QStringLiteral("mouseButton")).toInt(), 0);
    }

    void testMigratePerScreenGroups()
    {
        IsolatedConfigGuard guard;
        writeIniFile(ConfigMigration::legacyConfigFilePath(),
                     QStringLiteral("[ZoneSelector:eDP-1]\n"
                                    "Position=3\n"
                                    "MaxRows=5\n"
                                    "\n"
                                    "[AutotileScreen:HDMI-1]\n"
                                    "Algorithm=bsp\n"
                                    "\n"
                                    "[SnappingScreen:DP-2]\n"
                                    "SnapAssistEnabled=true\n"));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        QJsonObject root = readJsonConfig(ConfigDefaults::configFilePath());
        QJsonObject perScreen = root.value(QStringLiteral("PerScreen")).toObject();

        // ZoneSelector
        QJsonObject zs = perScreen.value(QStringLiteral("ZoneSelector")).toObject();
        QJsonObject edp = zs.value(QStringLiteral("eDP-1")).toObject();
        QCOMPARE(edp.value(QStringLiteral("Position")).toInt(), 3);
        QCOMPARE(edp.value(QStringLiteral("MaxRows")).toInt(), 5);

        // Autotile
        QJsonObject at = perScreen.value(QStringLiteral("Autotile")).toObject();
        QJsonObject hdmi = at.value(QStringLiteral("HDMI-1")).toObject();
        QCOMPARE(hdmi.value(QStringLiteral("Algorithm")).toString(), QStringLiteral("bsp"));

        // Snapping
        QJsonObject sn = perScreen.value(QStringLiteral("Snapping")).toObject();
        QJsonObject dp2 = sn.value(QStringLiteral("DP-2")).toObject();
        QCOMPARE(dp2.value(QStringLiteral("SnapAssistEnabled")).toBool(), true);
    }

    void testMigrateAssignmentGroups_notPerScreen()
    {
        IsolatedConfigGuard guard;
        writeIniFile(ConfigMigration::legacyConfigFilePath(),
                     QStringLiteral("[Assignment:eDP-1:Desktop:1:Activity:abc-123]\n"
                                    "Mode=0\n"
                                    "SnappingLayout={uuid-here}\n"
                                    "TilingAlgorithm=bsp\n"));

        // ensureJsonConfig runs the full v1→v4 chain. The v1→v2 step extracts
        // Assignment groups to assignments.json; the v4 conversion folds them
        // into rules.json and retires assignments.json (renames it to
        // assignments.json.migrated so a downgrade can recover). Assert the
        // v4 end-state.
        QVERIFY(ConfigMigration::ensureJsonConfig());

        // Assignment groups must NOT be in config.json.
        QJsonObject configRoot = readJsonConfig(ConfigDefaults::configFilePath());
        QVERIFY2(!configRoot.contains(QStringLiteral("PerScreen")), "Assignment groups should not be under PerScreen");
        const QString groupName = QStringLiteral("Assignment:eDP-1:Desktop:1:Activity:abc-123");
        QVERIFY2(!configRoot.contains(groupName), "Assignment group should not remain in config.json");

        // assignments.json was superseded by rules.json and retired from
        // its original location (renamed to .migrated, or removed in the
        // fallback path).
        const QString assignmentsPath =
            QFileInfo(ConfigDefaults::rulesFilePath()).absolutePath() + QStringLiteral("/assignments.json");
        QVERIFY2(!QFile::exists(assignmentsPath), "assignments.json must be retired by the v4 conversion");

        // The assignment lives in rules.json as a context rule. Priority is
        // seeded in the Context band by pinned-dimension count: the exact
        // (screen+desktop+activity) shape → 306, with SetEngineMode (snapping) +
        // SetSnappingLayout + SetTilingAlgorithm.
        const QJsonObject wr = readJsonConfig(ConfigDefaults::rulesFilePath());
        QCOMPARE(wr.value(QStringLiteral("_version")).toInt(), 4);
        bool foundExact = false;
        for (const QJsonValue& v : wr.value(QStringLiteral("rules")).toArray()) {
            const QJsonObject r = v.toObject();
            if (r.value(QStringLiteral("priority")).toInt() != 306) {
                continue;
            }
            QStringList types;
            for (const QJsonValue& av : r.value(QStringLiteral("actions")).toArray()) {
                types.append(av.toObject().value(QStringLiteral("type")).toString());
            }
            types.sort();
            QCOMPARE(types,
                     (QStringList{QStringLiteral("setEngineMode"), QStringLiteral("setSnappingLayout"),
                                  QStringLiteral("setTilingAlgorithm")}));
            foundExact = true;
        }
        QVERIFY2(foundExact, "exact-context assignment rule (priority 306) missing from rules.json");
    }

    void testMigrateAssignmentGroups_readableAsRule()
    {
        IsolatedConfigGuard guard;
        writeIniFile(ConfigMigration::legacyConfigFilePath(),
                     QStringLiteral("[Assignment:eDP-1:Desktop:1]\n"
                                    "Mode=1\n"
                                    "TilingAlgorithm=dwindle\n"));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        // The v3→v4 conversion turned the assignment into a screen+desktop
        // context rule (priority 303, autotile mode + the dwindle algorithm).
        const QJsonObject wr = readJsonConfig(ConfigDefaults::rulesFilePath());
        bool foundDesktopRule = false;
        for (const QJsonValue& v : wr.value(QStringLiteral("rules")).toArray()) {
            const QJsonObject r = v.toObject();
            if (r.value(QStringLiteral("priority")).toInt() != 303) {
                continue;
            }
            QString mode;
            QString algorithm;
            // RuleAction serializes its params inline alongside `type` — there
            // is no nested "params" object.
            for (const QJsonValue& av : r.value(QStringLiteral("actions")).toArray()) {
                const QJsonObject action = av.toObject();
                if (action.value(QStringLiteral("type")).toString() == QLatin1String("setEngineMode")) {
                    mode = action.value(QStringLiteral("mode")).toString();
                } else if (action.value(QStringLiteral("type")).toString() == QLatin1String("setTilingAlgorithm")) {
                    algorithm = action.value(QStringLiteral("algorithm")).toString();
                }
            }
            QCOMPARE(mode, QStringLiteral("autotile"));
            QCOMPARE(algorithm, QStringLiteral("dwindle"));
            foundDesktopRule = true;
        }
        QVERIFY2(foundDesktopRule, "screen+desktop assignment rule (priority 303) missing from rules.json");
    }

    void testMigrateNumericValues()
    {
        IsolatedConfigGuard guard;
        writeIniFile(ConfigMigration::legacyConfigFilePath(),
                     QStringLiteral("[Zones]\n"
                                    "Padding=8\n"
                                    "OuterGap=4\n"
                                    "\n"
                                    "[Appearance]\n"
                                    "ActiveOpacity=0.3\n"));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        QJsonObject root = readJsonConfig(ConfigDefaults::configFilePath());
        QJsonObject snapping = root.value(QStringLiteral("Snapping")).toObject();
        // The shared inner/outer gaps are no longer migrated to a stored group —
        // the global default is rule-backed (the managed baseline appearance
        // Rule), so the v1 Padding/OuterGap values are silently dropped and
        // no top-level "Gaps" group is produced.
        QVERIFY(!root.contains(QStringLiteral("Gaps")));

        // Zone-overlay groups land under Snapping.Zones.* after the v3→v4 rename.
        QJsonObject zones = snapping.value(QStringLiteral("Zones")).toObject();
        QJsonObject opacity = zones.value(QStringLiteral("Opacity")).toObject();
        QCOMPARE(opacity.value(QStringLiteral("Active")).toDouble(), 0.3);
    }

    void testMigrateRootLevelKeys()
    {
        IsolatedConfigGuard guard;
        writeIniFile(ConfigMigration::legacyConfigFilePath(),
                     QStringLiteral("RenderingBackend=vulkan\n"
                                    "\n"
                                    "[Activation]\n"
                                    "SnappingEnabled=true\n"));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        QJsonObject root = readJsonConfig(ConfigDefaults::configFilePath());
        // migrateV1ToV2 moves the root RenderingBackend to Rendering.Backend,
        // and migrateV9ToV10 retires it: the daemon renders through Vulkan
        // only. Neither spelling may remain.
        QVERIFY(!root.contains(QStringLiteral("RenderingBackend")));
        QVERIFY(!root.value(QStringLiteral("Rendering")).toObject().contains(QStringLiteral("Backend")));
    }

    void testMigrateRenderingBackendFromGeneralGroup()
    {
        IsolatedConfigGuard guard;
        // QSettings maps [General]/RenderingBackend identically to ungrouped
        // RenderingBackend. migrateV1ToV2 moves both to the "Rendering" group,
        // and migrateV9ToV10 retires the key there.
        writeIniFile(ConfigMigration::legacyConfigFilePath(),
                     QStringLiteral("[General]\n"
                                    "RenderingBackend=vulkan\n"
                                    "\n"
                                    "[Activation]\n"
                                    "SnappingEnabled=true\n"));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        QJsonObject root = readJsonConfig(ConfigDefaults::configFilePath());
        QJsonObject rendering = root.value(QStringLiteral("Rendering")).toObject();
        QVERIFY(!rendering.contains(QStringLiteral("Backend")));

        // Must NOT be under General
        QJsonObject general = root.value(QStringLiteral("General")).toObject();
        QVERIFY2(!general.contains(QStringLiteral("RenderingBackend")),
                 "RenderingBackend should not remain under General after migration");
    }

    // config.json stores the default GPU as an ABSENT key, so a config
    // without Rendering/Gpu means "default", never "look elsewhere". A legacy
    // plasmazonesrc left beside it (a restored backup, a second install, a
    // failed rename) is migration input only. Fails if
    // readRenderingConfigFromDisk gains a fallback to the legacy INI.
    void testRenderingBootReadIgnoresLegacyIniBesideJson()
    {
        IsolatedConfigGuard guard;
        writeIniFile(ConfigMigration::legacyConfigFilePath(), QStringLiteral("[Rendering]\nGpu=1002:73bf\n"));
        QVERIFY(QFile::exists(ConfigMigration::legacyConfigFilePath()));

        // Before any config.json exists: still the default.
        QCOMPARE(HostSettings::readRenderingConfigFromDisk().gpuDevice, HostSettings::defaultGpuDevice());

        // A current-version config.json with no Rendering/Gpu key.
        QDir().mkpath(QFileInfo(ConfigDefaults::configFilePath()).absolutePath());
        QFile f(ConfigDefaults::configFilePath());
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QStringLiteral("{\"_version\":%1,\"Rendering\":{}}").arg(PlasmaZones::ConfigSchemaVersion).toUtf8());
        f.close();
        QVERIFY(QFile::exists(ConfigMigration::legacyConfigFilePath()));

        QCOMPARE(HostSettings::readRenderingConfigFromDisk().gpuDevice, HostSettings::defaultGpuDevice());
    }

    // The boot read normalizes the stored GPU pin, as the schema does.
    void testRenderingBootReadNormalizesGpu()
    {
        IsolatedConfigGuard guard;
        QDir().mkpath(QFileInfo(ConfigDefaults::configFilePath()).absolutePath());
        QFile f(ConfigDefaults::configFilePath());
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QStringLiteral("{\"_version\":%1,\"Rendering\":{\"Gpu\":\" 1002:73BF \"}}")
                    .arg(PlasmaZones::ConfigSchemaVersion)
                    .toUtf8());
        f.close();

        QCOMPARE(HostSettings::readRenderingConfigFromDisk().gpuDevice, QStringLiteral("1002:73bf"));
    }

    // v1 kept the zone-span chord as a single ZoneSpanModifier scalar beside
    // the ZoneSpanTriggers list. v2 has only the list, so a v1 config with the
    // scalar and no list must come out with a one-entry list built from it,
    // and no Modifier key. Fails if migrateV1ToV2 stops folding the scalar in
    // (the list would be absent and the user's chord would reset to Ctrl), or
    // starts writing the scalar into v2 again.
    void testMigrateZoneSpanModifier_withoutTriggers_becomesTriggerList()
    {
        IsolatedConfigGuard guard;
        writeIniFile(ConfigMigration::legacyConfigFilePath(),
                     QStringLiteral("[Activation]\n"
                                    "ZoneSpanEnabled=true\n"
                                    "ZoneSpanModifier=4\n"));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        const QJsonObject zoneSpan = readJsonConfig(ConfigDefaults::configFilePath())
                                         .value(QStringLiteral("Snapping"))
                                         .toObject()
                                         .value(QStringLiteral("Behavior"))
                                         .toObject()
                                         .value(QStringLiteral("ZoneSpan"))
                                         .toObject();
        QVERIFY2(zoneSpan.value(ConfigDefaults::triggersKey()).isArray(),
                 qPrintable(QString::fromUtf8(QJsonDocument(zoneSpan).toJson(QJsonDocument::Compact))));
        const QJsonArray triggers = zoneSpan.value(ConfigDefaults::triggersKey()).toArray();
        QCOMPARE(triggers.size(), 1);
        const QJsonObject entry = triggers.first().toObject();
        QCOMPARE(entry.value(ConfigDefaults::triggerModifierField()).toInt(-1), static_cast<int>(DragModifier::Meta));
        QCOMPARE(entry.value(ConfigDefaults::triggerMouseButtonField()).toInt(-1), 0);
        QVERIFY(!zoneSpan.contains(ConfigDefaults::modifierKey()));
    }

    // A v1 config carrying both keeps its list verbatim: the list already
    // superseded the scalar in v1, so folding the scalar over it would
    // replace the user's real chord. Still no Modifier key.
    void testMigrateZoneSpanModifier_withTriggers_keepsList()
    {
        IsolatedConfigGuard guard;
        writeIniFile(ConfigMigration::legacyConfigFilePath(),
                     QStringLiteral("[Activation]\n"
                                    "ZoneSpanModifier=4\n"
                                    "ZoneSpanTriggers=[{\"modifier\":3,\"mouseButton\":1}]\n"));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        const QJsonObject zoneSpan = readJsonConfig(ConfigDefaults::configFilePath())
                                         .value(QStringLiteral("Snapping"))
                                         .toObject()
                                         .value(QStringLiteral("Behavior"))
                                         .toObject()
                                         .value(QStringLiteral("ZoneSpan"))
                                         .toObject();
        const QJsonArray triggers = zoneSpan.value(ConfigDefaults::triggersKey()).toArray();
        QCOMPARE(triggers.size(), 1);
        const QJsonObject entry = triggers.first().toObject();
        QCOMPARE(entry.value(ConfigDefaults::triggerModifierField()).toInt(-1), static_cast<int>(DragModifier::Alt));
        QCOMPARE(entry.value(ConfigDefaults::triggerMouseButtonField()).toInt(-1), 1);
        QVERIFY(!zoneSpan.contains(ConfigDefaults::modifierKey()));
    }

    // =========================================================================
    // Idempotency
    // =========================================================================

    void testMigrationDoesNotRunTwice()
    {
        IsolatedConfigGuard guard;
        writeIniFile(ConfigMigration::legacyConfigFilePath(),
                     QStringLiteral("[Activation]\n"
                                    "SnappingEnabled=true\n"));

        QVERIFY(ConfigMigration::ensureJsonConfig());
        QVERIFY(QFile::exists(ConfigDefaults::configFilePath()));

        // Second call should be a no-op
        QVERIFY(ConfigMigration::ensureJsonConfig());
    }

    // =========================================================================
    // Round-trip with PhosphorConfig::JsonBackend
    // =========================================================================

    // =========================================================================
    // v1 JSON migration (not from INI)
    // =========================================================================

    void testV1JsonMigration_withActualData()
    {
        IsolatedConfigGuard guard;
        // Create a v1 JSON config with actual data (not just _version:1)
        QJsonObject root;
        root[QStringLiteral("_version")] = 1;

        QJsonObject activation;
        activation[QStringLiteral("SnappingEnabled")] = true;
        activation[QStringLiteral("ToggleActivation")] = false;
        root[QStringLiteral("Activation")] = activation;

        QJsonObject display;
        display[QStringLiteral("ShowOnAllMonitors")] = true;
        root[QStringLiteral("Display")] = display;

        QJsonObject editor;
        editor[QStringLiteral("EditorDuplicateShortcut")] = QStringLiteral("Ctrl+D");
        editor[QStringLiteral("GridSnappingEnabled")] = true;
        editor[QStringLiteral("FillOnDropEnabled")] = false;
        root[QStringLiteral("Editor")] = editor;

        // Write the v1 JSON to disk
        QDir().mkpath(QFileInfo(ConfigDefaults::configFilePath()).absolutePath());
        QVERIFY(PhosphorConfig::JsonBackend::writeJsonAtomically(ConfigDefaults::configFilePath(), root));

        // Run migration
        QVERIFY(ConfigMigration::ensureJsonConfig());

        // Verify v2 structure
        QJsonObject migrated = readJsonConfig(ConfigDefaults::configFilePath());
        QCOMPARE(migrated.value(QStringLiteral("_version")).toInt(), PlasmaZones::ConfigSchemaVersion);

        // Activation → Snapping.Behavior + Snapping (Enabled)
        QJsonObject snapping = migrated.value(QStringLiteral("Snapping")).toObject();
        QCOMPARE(snapping.value(QStringLiteral("Enabled")).toBool(), true);
        QJsonObject behavior = snapping.value(QStringLiteral("Behavior")).toObject();
        QCOMPARE(behavior.value(QStringLiteral("ToggleActivation")).toBool(), false);

        // Display → Snapping.Behavior.Display
        QJsonObject behaviorDisplay = behavior.value(QStringLiteral("Display")).toObject();
        QCOMPARE(behaviorDisplay.value(QStringLiteral("ShowOnAllMonitors")).toBool(), true);

        // Editor → Editor.Shortcuts + Editor.Snapping + Editor.FillOnDrop
        QJsonObject editorMigrated = migrated.value(QStringLiteral("Editor")).toObject();
        QJsonObject editorShortcuts = editorMigrated.value(QStringLiteral("Shortcuts")).toObject();
        QCOMPARE(editorShortcuts.value(QStringLiteral("Duplicate")).toString(), QStringLiteral("Ctrl+D"));
        QJsonObject editorSnapping = editorMigrated.value(QStringLiteral("Snapping")).toObject();
        QCOMPARE(editorSnapping.value(QStringLiteral("GridEnabled")).toBool(), true);
        QJsonObject editorFillOnDrop = editorMigrated.value(QStringLiteral("FillOnDrop")).toObject();
        QCOMPARE(editorFillOnDrop.value(QStringLiteral("Enabled")).toBool(), false);

        // v1 groups should be removed
        QVERIFY(!migrated.contains(QStringLiteral("Activation")));
        QVERIFY(!migrated.contains(QStringLiteral("Display")));
    }

    void testDoubleMigration_idempotent()
    {
        IsolatedConfigGuard guard;
        // Create v1 JSON, migrate once, migrate again — should be unchanged
        QJsonObject root;
        root[QStringLiteral("_version")] = 1;
        QJsonObject activation;
        activation[QStringLiteral("SnappingEnabled")] = true;
        root[QStringLiteral("Activation")] = activation;

        QDir().mkpath(QFileInfo(ConfigDefaults::configFilePath()).absolutePath());
        QVERIFY(PhosphorConfig::JsonBackend::writeJsonAtomically(ConfigDefaults::configFilePath(), root));

        // First migration
        QVERIFY(ConfigMigration::ensureJsonConfig());
        QJsonObject afterFirst = readJsonConfig(ConfigDefaults::configFilePath());

        // Second migration — should be a no-op
        QVERIFY(ConfigMigration::ensureJsonConfig());
        QJsonObject afterSecond = readJsonConfig(ConfigDefaults::configFilePath());

        QCOMPARE(afterFirst, afterSecond);
    }

    void testMigrateShortcuts_v1ToV2()
    {
        IsolatedConfigGuard guard;
        QJsonObject root;
        root[QStringLiteral("_version")] = 1;

        QJsonObject globalShortcuts;
        globalShortcuts[QStringLiteral("OpenEditorShortcut")] = QStringLiteral("Meta+E");
        globalShortcuts[QStringLiteral("NextLayoutShortcut")] = QStringLiteral("Meta+N");
        root[QStringLiteral("GlobalShortcuts")] = globalShortcuts;

        QJsonObject autotileShortcuts;
        autotileShortcuts[QStringLiteral("ToggleShortcut")] = QStringLiteral("Meta+T");
        root[QStringLiteral("AutotileShortcuts")] = autotileShortcuts;

        QDir().mkpath(QFileInfo(ConfigDefaults::configFilePath()).absolutePath());
        QVERIFY(PhosphorConfig::JsonBackend::writeJsonAtomically(ConfigDefaults::configFilePath(), root));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        QJsonObject migrated = readJsonConfig(ConfigDefaults::configFilePath());
        QJsonObject shortcuts = migrated.value(QStringLiteral("Shortcuts")).toObject();
        QJsonObject global = shortcuts.value(QStringLiteral("Global")).toObject();
        QCOMPARE(global.value(QStringLiteral("OpenEditor")).toString(), QStringLiteral("Meta+E"));
        QCOMPARE(global.value(QStringLiteral("NextLayout")).toString(), QStringLiteral("Meta+N"));

        QJsonObject tiling = shortcuts.value(QStringLiteral("Tiling")).toObject();
        QCOMPARE(tiling.value(QStringLiteral("Toggle")).toString(), QStringLiteral("Meta+T"));

        // v1 groups should be removed
        QVERIFY(!migrated.contains(QStringLiteral("GlobalShortcuts")));
        QVERIFY(!migrated.contains(QStringLiteral("AutotileShortcuts")));
    }

    void testV1JsonMigration_preservesPerScreenGroups()
    {
        IsolatedConfigGuard guard;
        // Create a v1 JSON config with PerScreen data — migration must preserve it
        QJsonObject root;
        root[QStringLiteral("_version")] = 1;

        QJsonObject activation;
        activation[QStringLiteral("SnappingEnabled")] = true;
        root[QStringLiteral("Activation")] = activation;

        QJsonObject perScreen;
        QJsonObject zsCategory;
        QJsonObject edp;
        edp[QStringLiteral("Position")] = 3;
        edp[QStringLiteral("MaxRows")] = 5;
        zsCategory[QStringLiteral("eDP-1")] = edp;
        perScreen[QStringLiteral("ZoneSelector")] = zsCategory;
        root[QStringLiteral("PerScreen")] = perScreen;

        QDir().mkpath(QFileInfo(ConfigDefaults::configFilePath()).absolutePath());
        QVERIFY(PhosphorConfig::JsonBackend::writeJsonAtomically(ConfigDefaults::configFilePath(), root));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        QJsonObject migrated = readJsonConfig(ConfigDefaults::configFilePath());
        QCOMPARE(migrated.value(QStringLiteral("_version")).toInt(), PlasmaZones::ConfigSchemaVersion);

        // PerScreen data must survive migration untouched
        QJsonObject migratedPerScreen = migrated.value(QStringLiteral("PerScreen")).toObject();
        QJsonObject migratedZs = migratedPerScreen.value(QStringLiteral("ZoneSelector")).toObject();
        QJsonObject migratedEdp = migratedZs.value(QStringLiteral("eDP-1")).toObject();
        QCOMPARE(migratedEdp.value(QStringLiteral("Position")).toInt(), 3);
        QCOMPARE(migratedEdp.value(QStringLiteral("MaxRows")).toInt(), 5);

        // v1 groups should still be removed
        QVERIFY(!migrated.contains(QStringLiteral("Activation")));
    }

    // =========================================================================
    // Round-trip with PhosphorConfig::JsonBackend
    // =========================================================================

    void testV1JsonMigration_unifiedSnapInterval()
    {
        IsolatedConfigGuard guard;
        // v1 config with only SnapInterval (no per-axis SnapIntervalX/Y).
        // Migration must propagate Interval → IntervalX and IntervalY so the
        // v2 load code (which reads IntervalX/IntervalY directly) picks it up.
        QJsonObject root;
        root[QStringLiteral("_version")] = 1;

        QJsonObject editor;
        editor[QStringLiteral("SnapInterval")] = 0.05;
        root[QStringLiteral("Editor")] = editor;

        QDir().mkpath(QFileInfo(ConfigDefaults::configFilePath()).absolutePath());
        QVERIFY(PhosphorConfig::JsonBackend::writeJsonAtomically(ConfigDefaults::configFilePath(), root));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        QJsonObject migrated = readJsonConfig(ConfigDefaults::configFilePath());
        QJsonObject editorMigrated = migrated.value(QStringLiteral("Editor")).toObject();
        QJsonObject editorSnapping = editorMigrated.value(QStringLiteral("Snapping")).toObject();
        QCOMPARE(editorSnapping.value(QStringLiteral("IntervalX")).toDouble(), 0.05);
        QCOMPARE(editorSnapping.value(QStringLiteral("IntervalY")).toDouble(), 0.05);
    }

    void testV1JsonMigration_perAxisSnapIntervalPreserved()
    {
        IsolatedConfigGuard guard;
        // v1 config with both SnapInterval and per-axis overrides.
        // The per-axis values should take priority over the unified one.
        QJsonObject root;
        root[QStringLiteral("_version")] = 1;

        QJsonObject editor;
        editor[QStringLiteral("SnapInterval")] = 0.05;
        editor[QStringLiteral("SnapIntervalX")] = 0.1;
        editor[QStringLiteral("SnapIntervalY")] = 0.2;
        root[QStringLiteral("Editor")] = editor;

        QDir().mkpath(QFileInfo(ConfigDefaults::configFilePath()).absolutePath());
        QVERIFY(PhosphorConfig::JsonBackend::writeJsonAtomically(ConfigDefaults::configFilePath(), root));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        QJsonObject migrated = readJsonConfig(ConfigDefaults::configFilePath());
        QJsonObject editorMigrated = migrated.value(QStringLiteral("Editor")).toObject();
        QJsonObject editorSnapping = editorMigrated.value(QStringLiteral("Snapping")).toObject();
        QCOMPARE(editorSnapping.value(QStringLiteral("IntervalX")).toDouble(), 0.1);
        QCOMPARE(editorSnapping.value(QStringLiteral("IntervalY")).toDouble(), 0.2);
    }

    void testMigrationChain_versionZeroTreatedAsV1()
    {
        IsolatedConfigGuard guard;
        // A hand-edited config with _version: 0 should still get migrated
        QJsonObject root;
        root[QStringLiteral("_version")] = 0;

        QJsonObject activation;
        activation[QStringLiteral("SnappingEnabled")] = true;
        root[QStringLiteral("Activation")] = activation;

        QDir().mkpath(QFileInfo(ConfigDefaults::configFilePath()).absolutePath());
        QVERIFY(PhosphorConfig::JsonBackend::writeJsonAtomically(ConfigDefaults::configFilePath(), root));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        QJsonObject migrated = readJsonConfig(ConfigDefaults::configFilePath());
        QCOMPARE(migrated.value(QStringLiteral("_version")).toInt(), PlasmaZones::ConfigSchemaVersion);

        // Should have migrated Activation → Snapping
        QJsonObject snapping = migrated.value(QStringLiteral("Snapping")).toObject();
        QCOMPARE(snapping.value(QStringLiteral("Enabled")).toBool(), true);
        QVERIFY(!migrated.contains(QStringLiteral("Activation")));
    }

    void testMigrateV1ToV2_windowTrackingExtractedToSessionJson()
    {
        IsolatedConfigGuard guard;
        QJsonObject root;
        root[QStringLiteral("_version")] = 1;

        // Simulate a v1 config with WindowTracking data (ephemeral session state)
        QJsonObject windowTracking;
        windowTracking[QStringLiteral("ActiveLayoutId")] = QStringLiteral("test-layout-id");
        QJsonObject assignments;
        assignments[QStringLiteral("0x12345")] = QStringLiteral("zone-uuid-1");
        windowTracking[QStringLiteral("WindowZoneAssignmentsFull")] = assignments;
        root[ConfigDefaults::windowTrackingGroup()] = windowTracking;

        // Also add a normal settings group to ensure it stays in config.json
        QJsonObject activation;
        activation[QStringLiteral("SnappingEnabled")] = true;
        root[QStringLiteral("Activation")] = activation;

        QDir().mkpath(QFileInfo(ConfigDefaults::configFilePath()).absolutePath());
        QVERIFY(PhosphorConfig::JsonBackend::writeJsonAtomically(ConfigDefaults::configFilePath(), root));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        // WindowTracking should be removed from config.json
        QJsonObject migrated = readJsonConfig(ConfigDefaults::configFilePath());
        QVERIFY(!migrated.contains(ConfigDefaults::windowTrackingGroup()));

        // session.json should exist with the WindowTracking group
        QVERIFY(QFile::exists(ConfigDefaults::sessionFilePath()));
        QJsonObject session = readJsonConfig(ConfigDefaults::sessionFilePath());
        QVERIFY(session.contains(ConfigDefaults::windowTrackingGroup()));
        QJsonObject sessionWt = session.value(ConfigDefaults::windowTrackingGroup()).toObject();
        QCOMPARE(sessionWt.value(QStringLiteral("ActiveLayoutId")).toString(), QStringLiteral("test-layout-id"));
        QJsonObject sessionAssignments = sessionWt.value(QStringLiteral("WindowZoneAssignmentsFull")).toObject();
        QCOMPARE(sessionAssignments.value(QStringLiteral("0x12345")).toString(), QStringLiteral("zone-uuid-1"));
    }

    void testMigrateV1ToV2_noWindowTracking_noSessionJson()
    {
        IsolatedConfigGuard guard;
        QJsonObject root;
        root[QStringLiteral("_version")] = 1;

        // v1 config without WindowTracking — session.json should NOT be created
        QJsonObject activation;
        activation[QStringLiteral("SnappingEnabled")] = true;
        root[QStringLiteral("Activation")] = activation;

        QDir().mkpath(QFileInfo(ConfigDefaults::configFilePath()).absolutePath());
        QVERIFY(PhosphorConfig::JsonBackend::writeJsonAtomically(ConfigDefaults::configFilePath(), root));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        QVERIFY(!QFile::exists(ConfigDefaults::sessionFilePath()));
    }

    void testINIColorHeuristic_preservesNonColorIntLists()
    {
        // iniMapToJson has a heuristic: 3 or 4 comma-separated ints in 0..255
        // are treated as an r,g,b[,a] color and converted to hex. The
        // docstring explicitly calls out this assumption; guard against a
        // future setting whose wire format happens to fit the pattern but
        // isn't a color. For now the only such shape in the config tree is
        // trigger lists (which are JSON, not comma-separated), but this
        // test locks the behavior so a regression surfaces loudly.
        IsolatedConfigGuard guard;
        writeIniFile(ConfigMigration::legacyConfigFilePath(),
                     QStringLiteral("[Appearance]\n"
                                    // OFF so the v5→v6 step keeps the pinned color and the
                                    // heuristic's hex output stays observable in the final config
                                    // (with the palette owning it, the value would end as the
                                    // sentinel and the fixture line would reach no assertion).
                                    "UseSystemColors=false\n"
                                    "HighlightColor=82,148,226,255\n"
                                    "\n"
                                    "[Ordering]\n"
                                    // NOT a color: just a comma list of small
                                    // ints (e.g. a layout order by index).
                                    // Must round-trip as a string, not a hex.
                                    "SnappingLayoutOrder=1,2,3\n"));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        QJsonObject root = readJsonConfig(ConfigDefaults::configFilePath());
        QJsonObject ordering = root.value(QStringLiteral("Ordering")).toObject();
        const QJsonValue order = ordering.value(QStringLiteral("SnappingLayoutOrder"));
        QVERIFY2(order.isString(),
                 "Non-color int list must remain a string after migration — "
                 "color heuristic over-fired on comma-separated small ints.");
        QCOMPARE(order.toString(), QStringLiteral("1,2,3"));
        // The positive half of the heuristic: the comma quartet converted to
        // hex at the INI step and survived the chain as a pinned color.
        const QJsonObject colors = root.value(QStringLiteral("Snapping"))
                                       .toObject()
                                       .value(QStringLiteral("Zones"))
                                       .toObject()
                                       .value(QStringLiteral("Colors"))
                                       .toObject();
        QCOMPARE(colors.value(QStringLiteral("Highlight")).toString(), QStringLiteral("#ff5294e2"));
    }

    void testSchemaCoversEveryMigrationDestinationKey()
    {
        // Cross-check: every leaf key that migrateV1ToV2 writes into the v2
        // tree must be declared in the v2 settings schema. Catches silent
        // drift between the migration's destination names and the live
        // schema — e.g. if someone renames a key in ConfigDefaults and only
        // updates one side, this test surfaces the mismatch at build time
        // instead of at user-config-load time.
        //
        // The schema uses dot-path group names ("Snapping.Behavior.ZoneSpan")
        // while migrateV1ToV2 produces nested JSON objects. Flatten both to
        // a QSet<QString> of "Group.Path/Key" entries for comparison.
        IsolatedConfigGuard guard;

        // Use an INI covering every v1 group the migration handles. The
        // exact values don't matter — we only care about which destination
        // keys get produced.
        writeIniFile(ConfigMigration::legacyConfigFilePath(),
                     QStringLiteral("[Activation]\n"
                                    "SnappingEnabled=true\n"
                                    "DragActivationTriggers=[{\"modifier\":2,\"mouseButton\":0}]\n"
                                    "ToggleActivation=false\n"
                                    "ZoneSpanEnabled=true\n"
                                    "ZoneSpanModifier=4\n"
                                    "ZoneSpanTriggers=[]\n"
                                    "SnapAssistFeatureEnabled=true\n"
                                    "SnapAssistEnabled=false\n"
                                    "SnapAssistTriggers=[]\n"
                                    "\n"
                                    "[Display]\n"
                                    "ShowOnAllMonitors=true\n"
                                    "DisabledMonitors=a\n"
                                    "DisabledDesktops=b\n"
                                    "DisabledActivities=c\n"
                                    "ShowNumbers=true\n"
                                    "FlashOnSwitch=true\n"
                                    "ShowOsdOnLayoutSwitch=true\n"
                                    "ShowNavigationOsd=true\n"
                                    "OsdStyle=0\n"
                                    "OverlayDisplayMode=0\n"
                                    "\n"
                                    "[Behavior]\n"
                                    "FilterLayoutsByAspectRatio=true\n"
                                    "KeepOnResolutionChange=true\n"
                                    "MoveNewToLastZone=true\n"
                                    "RestoreSizeOnUnsnap=true\n"
                                    "StickyWindowHandling=0\n"
                                    "RestoreWindowsToZonesOnLogin=true\n"
                                    "DefaultLayoutId=\n"
                                    "\n"
                                    "[Appearance]\n"
                                    // Retired blur toggle, in its actual v1 home ([Appearance]). The
                                    // migration never copies it, and the drop is structural — every v1
                                    // group is removed wholesale — so the schema-coverage assertion
                                    // pins that it never surfaces as an undeclared v2 destination key.
                                    "EnableBlur=true\n"
                                    // OFF, not on: with UseSystemColors=true the v5→v6 step converts
                                    // the three color keys to the sentinel, silently dropping them
                                    // from the schema-coverage assertion's `produced` set — the
                                    // sibling fixtures flipped to false for the same reason.
                                    "UseSystemColors=false\n"
                                    "HighlightColor=1,2,3,255\n"
                                    "InactiveColor=4,5,6,255\n"
                                    "BorderColor=7,8,9,255\n"
                                    "ActiveOpacity=0.1\n"
                                    "InactiveOpacity=0.2\n"
                                    "BorderWidth=1\n"
                                    "BorderRadius=2\n"
                                    "LabelFontColor=0,0,0,255\n"
                                    "LabelFontFamily=Sans\n"
                                    "LabelFontSizeScale=1.0\n"
                                    "LabelFontWeight=50\n"
                                    "LabelFontItalic=false\n"
                                    "LabelFontUnderline=false\n"
                                    "LabelFontStrikeout=false\n"
                                    "\n"
                                    "[Zones]\n"
                                    "Padding=4\n"
                                    "OuterGap=8\n"
                                    "UsePerSideOuterGap=false\n"
                                    "OuterGapTop=1\n"
                                    "OuterGapBottom=2\n"
                                    "OuterGapLeft=3\n"
                                    "OuterGapRight=4\n"
                                    "AdjacentThreshold=5\n"
                                    "PollIntervalMs=100\n"
                                    "MinimumZoneSizePx=50\n"
                                    "MinimumZoneDisplaySizePx=60\n"
                                    "\n"
                                    "[Exclusions]\n"
                                    // Retired global transient toggle. The migration never copies it,
                                    // so the schema-coverage assertion pins that it never surfaces as
                                    // an undeclared v2 destination key.
                                    "ExcludeTransientWindows=true\n"
                                    "MinimumWindowWidth=100\n"
                                    "MinimumWindowHeight=100\n"
                                    "Applications=a\n"
                                    "WindowClasses=b\n"
                                    "\n"
                                    "[ZoneSelector]\n"
                                    "Enabled=true\n"
                                    "TriggerDistance=20\n"
                                    "Position=0\n"
                                    "LayoutMode=0\n"
                                    "PreviewWidth=100\n"
                                    "PreviewHeight=100\n"
                                    "PreviewLockAspect=true\n"
                                    "GridColumns=2\n"
                                    "SizeMode=0\n"
                                    "MaxRows=5\n"
                                    "\n"
                                    "[Autotiling]\n"
                                    "AutotileEnabled=true\n"
                                    "DefaultAutotileAlgorithm=bsp\n"
                                    "AutotileSplitRatio=0.5\n"
                                    "AutotileSplitRatioStep=0.05\n"
                                    "AutotileMasterCount=1\n"
                                    "AutotileMaxWindows=8\n"
                                    "AutotileInsertPosition=0\n"
                                    "AutotileFocusNewWindows=true\n"
                                    "AutotileFocusFollowsMouse=false\n"
                                    "AutotileRespectMinimumSize=true\n"
                                    "AutotileStickyWindowHandling=0\n"
                                    "LockedScreens=\n"
                                    "AutotileUseSystemBorderColors=false\n"
                                    "AutotileBorderColor=1,2,3,255\n"
                                    "AutotileInactiveBorderColor=4,5,6,255\n"
                                    "AutotileHideTitleBars=false\n"
                                    "AutotileShowBorder=true\n"
                                    "AutotileBorderWidth=1\n"
                                    "AutotileBorderRadius=1\n"
                                    "AutotileInnerGap=4\n"
                                    "AutotileOuterGap=4\n"
                                    "AutotileUsePerSideOuterGap=false\n"
                                    "AutotileOuterGapTop=1\n"
                                    "AutotileOuterGapBottom=1\n"
                                    "AutotileOuterGapLeft=1\n"
                                    "AutotileOuterGapRight=1\n"
                                    "AutotileSmartGaps=false\n"
                                    "\n"
                                    "[AutotileShortcuts]\n"
                                    "ToggleShortcut=Meta+T\n"
                                    "FocusMasterShortcut=Meta+M\n"
                                    "SwapMasterShortcut=Meta+S\n"
                                    "IncMasterRatioShortcut=Meta+L\n"
                                    "DecMasterRatioShortcut=Meta+H\n"
                                    "IncMasterCountShortcut=Meta+I\n"
                                    "DecMasterCountShortcut=Meta+D\n"
                                    "RetileShortcut=Meta+R\n"
                                    "\n"
                                    "[Animations]\n"
                                    "AnimationsEnabled=true\n"
                                    "AnimationDuration=200\n"
                                    "AnimationEasingCurve=easeOutCubic\n"
                                    "AnimationMinDistance=10\n"
                                    "AnimationSequenceMode=0\n"
                                    "AnimationStaggerInterval=0\n"
                                    "\n"
                                    "[GlobalShortcuts]\n"
                                    "OpenEditorShortcut=Meta+E\n"
                                    "\n"
                                    "[Editor]\n"
                                    "EditorDuplicateShortcut=Ctrl+D\n"
                                    "EditorSplitHorizontalShortcut=Ctrl+H\n"
                                    "EditorSplitVerticalShortcut=Ctrl+V\n"
                                    "EditorFillShortcut=Ctrl+F\n"
                                    "GridSnappingEnabled=true\n"
                                    "EdgeSnappingEnabled=true\n"
                                    "SnapIntervalX=0.05\n"
                                    "SnapIntervalY=0.05\n"
                                    "SnapOverrideModifier=67108864\n"
                                    "FillOnDropEnabled=false\n"
                                    "FillOnDropModifier=0\n"
                                    "\n"
                                    "[Ordering]\n"
                                    "SnappingLayoutOrder=a,b\n"
                                    "TilingAlgorithmOrder=a,b\n"
                                    "\n"
                                    "[Rendering]\n"
                                    "RenderingBackend=vulkan\n"
                                    "\n"
                                    "[Shaders]\n"
                                    "EnableShaderEffects=true\n"
                                    "ShaderFrameRate=60\n"
                                    "EnableAudioVisualizer=false\n"
                                    "AudioSpectrumBarCount=32\n"));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        const QJsonObject root = readJsonConfig(ConfigDefaults::configFilePath());

        // Build the set of declared "Group.Path/Key" pairs from the schema.
        const PhosphorConfig::Schema schema = buildSettingsSchema();
        QSet<QString> declared;
        for (auto it = schema.groups.constBegin(); it != schema.groups.constEnd(); ++it) {
            for (const PhosphorConfig::KeyDef& def : it.value()) {
                declared.insert(it.key() + QLatin1Char('/') + def.key);
            }
        }

        // Walk the migrated JSON tree, collecting every leaf as
        // "Group.Path/Key". Migration-only reserved keys (_version,
        // PerScreen container — resolver-owned) are filtered out.
        //
        // An object is a leaf, not a sub-group, when the schema declares it
        // as a key: a structured (QVariantMap) value such as
        // Animations/Profile, which the chain ends with as a native object
        // (migrateV8ToV9). Descending into it would report its fields as
        // undeclared keys.
        //
        // Some root keys live outside the schema by design:
        //   - Updates: managed outside Settings.
        QSet<QString> produced;
        QStringList stack; // path prefix as dot-path segments
        std::function<void(const QJsonObject&)> collect = [&](const QJsonObject& obj) {
            for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
                const QString leafPath = stack.join(QLatin1Char('.')) + QLatin1Char('/') + it.key();
                if (it.value().isObject() && !declared.contains(leafPath)) {
                    stack.append(it.key());
                    collect(it.value().toObject());
                    stack.removeLast();
                } else {
                    produced.insert(leafPath);
                }
            }
        };
        // Skip reserved root keys and non-schema top-level groups.
        const QSet<QString> skipRoots = {
            QStringLiteral("_version"), QStringLiteral("PerScreen"),      QStringLiteral("General"),
            QStringLiteral("Updates"),  QStringLiteral("WindowTracking"),
        };
        for (auto it = root.constBegin(); it != root.constEnd(); ++it) {
            if (skipRoots.contains(it.key())) {
                continue;
            }
            if (it.value().isObject()) {
                stack.append(it.key());
                collect(it.value().toObject());
                stack.removeLast();
            }
        }

        // Every produced key must exist in the schema.
        QStringList missing;
        for (const QString& key : std::as_const(produced)) {
            if (!declared.contains(key)) {
                missing.append(key);
            }
        }
        if (!missing.isEmpty()) {
            missing.sort();
            QFAIL(qPrintable(QStringLiteral("Migration produces keys that aren't declared in buildSettingsSchema() "
                                            "— schema/migration drift:\n  ")
                             + missing.join(QStringLiteral("\n  "))));
        }
    }

    void testMigratedConfigReadableByBackend()
    {
        IsolatedConfigGuard guard;
        writeIniFile(ConfigMigration::legacyConfigFilePath(),
                     // UseSystemColors=false pins the highlight as a USER pick:
                     // the v5→v6 color conversion keeps pinned colors but
                     // drops palette-following ones, and an absent
                     // UseSystemColors defaulted to following.
                     QStringLiteral("[Activation]\n"
                                    "SnappingEnabled=true\n"
                                    "\n"
                                    "[Appearance]\n"
                                    "UseSystemColors=false\n"
                                    "HighlightColor=82,148,226,255\n"
                                    "ActiveOpacity=0.3\n"));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        auto backend = PlasmaZones::createDefaultConfigBackend();
        {
            auto g = backend->group(QStringLiteral("Snapping"));
            QCOMPARE(g->readBool(QStringLiteral("Enabled")), true);
        }
        {
            // Zone-overlay groups land under Snapping.Zones.* after the v3→v4 rename.
            auto g = backend->group(QStringLiteral("Snapping.Zones.Colors"));
            QColor c = g->readColor(QStringLiteral("Highlight"));
            QCOMPARE(c.red(), 82);
            QCOMPARE(c.green(), 148);
            QCOMPARE(c.blue(), 226);
        }
        {
            auto g = backend->group(QStringLiteral("Snapping.Zones.Opacity"));
            QCOMPARE(g->readDouble(QStringLiteral("Active")), 0.3);
        }
    }

    /// A config stamped with a version GREATER than the current
    /// ConfigSchemaVersion must not trigger any downgrade logic — the
    /// migration runner short-circuits and leaves the blob untouched.
    /// Guards against a newer client writing the file and an older
    /// client destroying or rewriting unknown-future-schema fields.
    void testMigrationForwardCompat_versionGreaterThanTarget()
    {
        IsolatedConfigGuard guard;

        // Build a config stamped with a version well above the current
        // schema. Include a handful of arbitrary keys that aren't in
        // any known schema — if the migration runner fires, it will
        // leave fingerprints on the output by either reshuffling or
        // dropping these keys.
        QJsonObject root;
        root[QStringLiteral("_version")] = 999;
        root[QStringLiteral("SomeFutureGroup")] = QJsonObject{
            {QStringLiteral("FutureKey"), QStringLiteral("future-value")},
        };
        root[QStringLiteral("UnrelatedKey")] = 42;

        QDir().mkpath(QFileInfo(ConfigDefaults::configFilePath()).absolutePath());
        QVERIFY(PhosphorConfig::JsonBackend::writeJsonAtomically(ConfigDefaults::configFilePath(), root));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        const QJsonObject after = readJsonConfig(ConfigDefaults::configFilePath());
        // No migration ran — every field (including the version stamp)
        // is preserved byte-for-byte.
        QCOMPARE(after, root);
    }

    // =========================================================================
    // rules.json fix-ups on the cleanup path
    // =========================================================================

    /// The managed appearance baseline rules an older build seeded into
    /// rules.json are stripped on start-up. A user rule survives, and so does
    /// an UNMANAGED rule that carries one of the baseline ids, because only
    /// the seeded rows are ours to remove. A second run is a clean no-op.
    void testCleanup_stripsManagedAppearanceBaselineRules()
    {
        IsolatedConfigGuard guard;
        // The frozen ids, spelled here independently of the code under test.
        const QUuid border(QStringLiteral("{0a5e1b00-0000-4000-8000-000000000002}"));
        const QUuid titleBar(QStringLiteral("{0a5e1b00-0000-4000-8000-000000000003}"));
        const QUuid gap(QStringLiteral("{0a5e1b00-0000-4000-8000-000000000004}"));

        const auto ruleWith = [](const QUuid& id, const QString& name, bool managed) {
            PhosphorRules::Rule rule;
            rule.id = id;
            rule.name = name;
            rule.managed = managed;
            rule.actions.append(PhosphorRules::RuleAction{QString(PhosphorEngineRules::ActionType::Exclude), {}});
            return rule;
        };
        const QUuid user = QUuid::createUuid();
        PhosphorRules::RuleSet seeded;
        QCOMPARE(seeded.setRules({ruleWith(border, QStringLiteral("Border"), true),
                                  ruleWith(titleBar, QStringLiteral("Title bar"), true),
                                  ruleWith(gap, QStringLiteral("Hand-made"), false),
                                  ruleWith(user, QStringLiteral("Mine"), false)}),
                 4);
        QDir().mkpath(QFileInfo(ConfigDefaults::rulesFilePath()).absolutePath());
        QVERIFY(seeded.saveToFile(ConfigDefaults::rulesFilePath()));

        QDir().mkpath(QFileInfo(ConfigDefaults::configFilePath()).absolutePath());
        QVERIFY(PhosphorConfig::JsonBackend::writeJsonAtomically(
            ConfigDefaults::configFilePath(),
            QJsonObject{{QStringLiteral("_version"), PlasmaZones::ConfigSchemaVersion}}));

        QVERIFY(ConfigMigration::ensureJsonConfig());

        const auto after = PhosphorRules::RuleSet::loadFromFile(ConfigDefaults::rulesFilePath());
        QVERIFY(after.has_value());
        QVERIFY(!after->ruleById(border).has_value());
        QVERIFY(!after->ruleById(titleBar).has_value());
        QVERIFY(after->ruleById(gap).has_value());
        QVERIFY(after->ruleById(user).has_value());
        QCOMPARE(after->rules().size(), 2);

        // Nothing left to strip: the second pass reports success and leaves
        // the file as the first one wrote it.
        QFile rulesFile(ConfigDefaults::rulesFilePath());
        QVERIFY(rulesFile.open(QIODevice::ReadOnly));
        const QByteArray firstPass = rulesFile.readAll();
        rulesFile.close();
        QVERIFY(ConfigMigration::stripManagedAppearanceBaselineRules(ConfigDefaults::configFilePath()));
        QVERIFY(rulesFile.open(QIODevice::ReadOnly));
        QCOMPARE(rulesFile.readAll(), firstPass);
    }

    /// A curve stored on a timing action moves onto a curve action for the
    /// same event. Written as raw JSON with the key spellings spelled out here,
    /// because the rule types can no longer hold a timing curve. The store
    /// also carries a managed baseline rule and a rule on a retired event, so
    /// the RuleSet fix-ups rewrite the file in the same start. Had they run
    /// first, every timing action still carrying a curve would have been
    /// dropped on that round-trip.
    void testCleanup_splitsTimingActionCurves()
    {
        IsolatedConfigGuard guard;
        const auto action = [](const QString& type, const QString& event, const QJsonObject& extra = {}) {
            QJsonObject a = extra;
            a.insert(QStringLiteral("type"), type);
            a.insert(QStringLiteral("event"), event);
            return a;
        };
        const QString timing = QStringLiteral("overrideAnimationTiming");
        const QString curve = QStringLiteral("overrideAnimationCurve");
        const QString shader = QStringLiteral("overrideAnimationShader");
        const QString open = QStringLiteral("window.appearance.open");
        const QString close = QStringLiteral("window.appearance.close");
        const QJsonObject match =
            PhosphorRules::MatchExpression::makeLeaf(PhosphorRules::Field::WindowClass,
                                                     PhosphorRules::Operator::Contains, QStringLiteral("kitty"))
                .toJson();
        const auto rule = [&match](const QUuid& id, const QJsonArray& actions, bool managed = false) {
            QJsonObject r{{QStringLiteral("id"), id.toString()}, {QStringLiteral("name"), QStringLiteral("rule")},
                          {QStringLiteral("enabled"), true},     {QStringLiteral("priority"), 150},
                          {QStringLiteral("match"), match},      {QStringLiteral("actions"), actions}};
            if (managed) {
                r.insert(QStringLiteral("managed"), true);
            }
            return r;
        };

        // Timing with a duration and a curve: the curve gets its own action.
        const QUuid moved = QUuid::createUuid();
        // A curve action for the event already there wins over the timing curve.
        const QUuid existingWins = QUuid::createUuid();
        // A curve action for the event with no curve takes the timing curve,
        // which is the one the compositor fell back to.
        const QUuid emptyFilled = QUuid::createUuid();
        // A curve-only timing action stays, empty of a duration.
        const QUuid curveOnly = QUuid::createUuid();
        // An empty curve was "inherit": dropped, with no curve action made.
        const QUuid emptyCurve = QUuid::createUuid();
        // No curve anywhere: left exactly as it was.
        const QUuid untouched = QUuid::createUuid();
        // A retired event, so the rename fix-up rewrites the store too.
        const QUuid retiredEvent = QUuid::createUuid();
        const QUuid baseline(QStringLiteral("{0a5e1b00-0000-4000-8000-000000000002}"));

        const QJsonArray untouchedActions{
            action(timing, open, {{QStringLiteral("durationMs"), 150}}),
            action(shader, open, {{QStringLiteral("effectId"), QStringLiteral("dissolve")}})};
        QJsonArray rules{
            rule(moved,
                 {action(
                      timing, open,
                      {{QStringLiteral("durationMs"), 200}, {QStringLiteral("curve"), QStringLiteral("0.4,0,0.2,1")}}),
                  action(shader, open, {{QStringLiteral("effectId"), QStringLiteral("dissolve")}})}),
            rule(existingWins,
                 {action(curve, close, {{QStringLiteral("curve"), QStringLiteral("ease")}}),
                  action(timing, close,
                         {{QStringLiteral("durationMs"), 300},
                          {QStringLiteral("curve"), QStringLiteral("0.9,0,0.1,1")}})}),
            rule(emptyFilled,
                 {action(timing, open, {{QStringLiteral("curve"), QStringLiteral("spring:14,0.6")}}),
                  action(curve, open)}),
            rule(curveOnly, {action(timing, close, {{QStringLiteral("curve"), QStringLiteral("spring:10,0.5")}})}),
            rule(emptyCurve,
                 {action(timing, open, {{QStringLiteral("durationMs"), 120}, {QStringLiteral("curve"), QString()}})}),
            rule(untouched, untouchedActions),
            rule(retiredEvent,
                 {action(timing, QStringLiteral("window.movement.snapIn"),
                         {{QStringLiteral("durationMs"), 250}, {QStringLiteral("curve"), QStringLiteral("ease")}})}),
            rule(baseline, {QJsonObject{{QStringLiteral("type"), QStringLiteral("exclude")}}}, true),
        };
        QDir().mkpath(QFileInfo(ConfigDefaults::rulesFilePath()).absolutePath());
        QVERIFY(PhosphorConfig::JsonBackend::writeJsonAtomically(
            ConfigDefaults::rulesFilePath(),
            QJsonObject{{QStringLiteral("_version"), 4}, {QStringLiteral("rules"), rules}}));
        QDir().mkpath(QFileInfo(ConfigDefaults::configFilePath()).absolutePath());
        QVERIFY(PhosphorConfig::JsonBackend::writeJsonAtomically(
            ConfigDefaults::configFilePath(),
            QJsonObject{{QStringLiteral("_version"), PlasmaZones::ConfigSchemaVersion}}));

        // No load of the store reads a timing action that still carries its
        // curve: the split runs before the "already converted" probe, so no
        // log says that a curve is dropped while the split keeps it.
        QTest::failOnWarning(QRegularExpression(QStringLiteral("unexpected key.*curve")));
        QVERIFY(ConfigMigration::ensureJsonConfig());

        QHash<QString, QJsonArray> actionsById;
        for (const QJsonValue& v :
             readJsonConfig(ConfigDefaults::rulesFilePath()).value(QStringLiteral("rules")).toArray()) {
            const QJsonObject r = v.toObject();
            actionsById.insert(r.value(QStringLiteral("id")).toString(), r.value(QStringLiteral("actions")).toArray());
        }
        // The baseline strip ran in the same start, so the RuleSet fix-ups did
        // round-trip the file after the split.
        QVERIFY(!actionsById.contains(baseline.toString()));
        QCOMPARE(actionsById.size(), 7);

        QCOMPARE(actionsById.value(moved.toString()),
                 (QJsonArray{action(timing, open, {{QStringLiteral("durationMs"), 200}}),
                             action(curve, open, {{QStringLiteral("curve"), QStringLiteral("0.4,0,0.2,1")}}),
                             action(shader, open, {{QStringLiteral("effectId"), QStringLiteral("dissolve")}})}));
        QCOMPARE(actionsById.value(existingWins.toString()),
                 (QJsonArray{action(curve, close, {{QStringLiteral("curve"), QStringLiteral("ease")}}),
                             action(timing, close, {{QStringLiteral("durationMs"), 300}})}));
        QCOMPARE(actionsById.value(emptyFilled.toString()),
                 (QJsonArray{action(timing, open),
                             action(curve, open, {{QStringLiteral("curve"), QStringLiteral("spring:14,0.6")}})}));
        QCOMPARE(actionsById.value(curveOnly.toString()),
                 (QJsonArray{action(timing, close),
                             action(curve, close, {{QStringLiteral("curve"), QStringLiteral("spring:10,0.5")}})}));
        QCOMPARE(actionsById.value(emptyCurve.toString()),
                 (QJsonArray{action(timing, open, {{QStringLiteral("durationMs"), 120}})}));
        QCOMPARE(actionsById.value(untouched.toString()), untouchedActions);
        const QString placeIn = QStringLiteral("window.movement.placeIn");
        QCOMPARE(actionsById.value(retiredEvent.toString()),
                 (QJsonArray{action(timing, placeIn, {{QStringLiteral("durationMs"), 250}}),
                             action(curve, placeIn, {{QStringLiteral("curve"), QStringLiteral("ease")}})}));

        // Every rewritten rule loads with all of its actions.
        const auto loaded = PhosphorRules::RuleSet::loadFromFile(ConfigDefaults::rulesFilePath());
        QVERIFY(loaded.has_value());
        QCOMPARE(loaded->rules().size(), 7);
        for (const PhosphorRules::Rule& r : loaded->rules()) {
            QCOMPARE(r.actions.size(), actionsById.value(r.id.toString()).size());
        }

        // Nothing left to split: a second pass reports success and leaves the
        // file as the first one wrote it.
        QFile rulesFile(ConfigDefaults::rulesFilePath());
        QVERIFY(rulesFile.open(QIODevice::ReadOnly));
        const QByteArray firstPass = rulesFile.readAll();
        rulesFile.close();
        QVERIFY(ConfigMigration::splitTimingActionCurves(ConfigDefaults::configFilePath()));
        QVERIFY(rulesFile.open(QIODevice::ReadOnly));
        QCOMPARE(rulesFile.readAll(), firstPass);
    }

    /// A timing action whose curve already failed to load (not a string) is
    /// left exactly as found rather than repaired into one that loads, and a
    /// store with no timing curves is not written at all.
    void testCleanup_splitTimingActionCurvesLeavesUnloadableCurveAlone()
    {
        IsolatedConfigGuard guard;
        const QJsonObject match =
            PhosphorRules::MatchExpression::makeLeaf(PhosphorRules::Field::WindowClass,
                                                     PhosphorRules::Operator::Contains, QStringLiteral("kitty"))
                .toJson();
        const QJsonObject store{
            {QStringLiteral("_version"), 4},
            {QStringLiteral("rules"),
             QJsonArray{QJsonObject{
                 {QStringLiteral("id"), QUuid::createUuid().toString()},
                 {QStringLiteral("match"), match},
                 {QStringLiteral("actions"),
                  QJsonArray{QJsonObject{{QStringLiteral("type"), QStringLiteral("overrideAnimationTiming")},
                                         {QStringLiteral("event"), QStringLiteral("window.appearance.open")},
                                         {QStringLiteral("durationMs"), 200},
                                         {QStringLiteral("curve"), 7}}}}}}}};
        QDir().mkpath(QFileInfo(ConfigDefaults::rulesFilePath()).absolutePath());
        QVERIFY(PhosphorConfig::JsonBackend::writeJsonAtomically(ConfigDefaults::rulesFilePath(), store));
        QDir().mkpath(QFileInfo(ConfigDefaults::configFilePath()).absolutePath());
        QVERIFY(PhosphorConfig::JsonBackend::writeJsonAtomically(
            ConfigDefaults::configFilePath(),
            QJsonObject{{QStringLiteral("_version"), PlasmaZones::ConfigSchemaVersion}}));

        QFile rulesFile(ConfigDefaults::rulesFilePath());
        QVERIFY(rulesFile.open(QIODevice::ReadOnly));
        const QByteArray before = rulesFile.readAll();
        rulesFile.close();
        QVERIFY(ConfigMigration::splitTimingActionCurves(ConfigDefaults::configFilePath()));
        QVERIFY(rulesFile.open(QIODevice::ReadOnly));
        QCOMPARE(rulesFile.readAll(), before);
    }
};

QTEST_MAIN(TestConfigMigration)
#include "test_configmigration.moc"
