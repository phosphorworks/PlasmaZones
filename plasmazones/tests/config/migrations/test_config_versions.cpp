// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/// What a config.json of each kind does at a start, at a reload while the program runs, at a save, and at the next
/// start. Each row goes through all four steps.

#include "common/engineruntimenamespace.h"
#include "config/configmigration.h"
#include "helpers/IsolatedConfigGuard.h"

#include <PhosphorEngineRuntime/ConfigBackends.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/ConfigMigrationHost.h>
#include <PhosphorEngineRuntime/Settings.h>
#include <PhosphorEngineRuntime/SettingsSchema.h>
#include <PhosphorPaths/SuiteDirectories.h>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopeGuard>
#include <QtTest>

#include <memory>
#include <ranges>

using namespace PlasmaZones;
using PhosphorEngineRuntime::Settings;
using PlasmaZones::TestHelpers::IsolatedConfigGuard;

namespace ConfigVersionsTest {

/// One setting of each of four root groups. Version 1 also has groups named Animations, Shaders and Editor.
struct Values
{
    bool onAllMonitors = false;
    int duration = 0;
    int frameRate = 0;
    QString duplicate;

    bool operator==(const Values&) const = default;
};

Values valuesOf(const Settings& settings)
{
    return {settings.showZonesOnAllMonitors(), settings.animationDuration(), settings.shaderFrameRate(),
            settings.editorDuplicateShortcut()};
}

void apply(Settings& settings, const Values& values)
{
    settings.setShowZonesOnAllMonitors(values.onAllMonitors);
    settings.setAnimationDuration(values.duration);
    settings.setShaderFrameRate(values.frameRate);
    settings.setEditorDuplicateShortcut(values.duplicate);
}

QJsonObject readConfig()
{
    QFile file(ConfigDefaults::configFilePath());
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

bool writeConfig(const QJsonObject& root)
{
    const QString path = ConfigDefaults::configFilePath();
    const QByteArray bytes = QJsonDocument(root).toJson();
    QFile file(path);
    return QDir().mkpath(QFileInfo(path).absolutePath()) && file.open(QIODevice::WriteOnly)
        && file.write(bytes) == bytes.size();
}

/// The file of the current version that a save of @p values makes.
QJsonObject currentConfig(const Values& values)
{
    const IsolatedConfigGuard guard;
    Settings settings;
    apply(settings, values);
    return settings.save() ? readConfig() : QJsonObject();
}

/// The same settings under the names of version 1.
QJsonObject versionOneConfig(const Values& values)
{
    return {{QStringLiteral("_version"), 1},
            {QStringLiteral("Display"), QJsonObject{{QStringLiteral("ShowOnAllMonitors"), values.onAllMonitors}}},
            {QStringLiteral("Animations"), QJsonObject{{QStringLiteral("AnimationDuration"), values.duration}}},
            {QStringLiteral("Shaders"), QJsonObject{{QStringLiteral("ShaderFrameRate"), values.frameRate}}},
            {QStringLiteral("Editor"), QJsonObject{{QStringLiteral("EditorDuplicateShortcut"), values.duplicate}}}};
}

} // namespace ConfigVersionsTest

using namespace ConfigVersionsTest;

class TestConfigVersions : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    /// Each setting of the current version alone makes a current file. A step that renames one must not see it as old.
    void eachCurrentNameIsCurrent()
    {
        const PhosphorConfig::Schema& schema = PhosphorEngineRuntime::cachedSettingsSchema();
        QVERIFY(!schema.groups.isEmpty());
        for (auto group = schema.groups.constBegin(); group != schema.groups.constEnd(); ++group) {
            for (const PhosphorConfig::KeyDef& key : group.value()) {
                QJsonObject root{{key.key, QJsonValue::fromVariant(key.defaultValue)}};
                const QStringList segments = group.key().split(QLatin1Char('.'));
                for (const QString& segment : segments | std::views::reverse) {
                    root = QJsonObject{{segment, root}};
                }
                QVERIFY2(ConfigMigration::isCurrentWithoutVersion(root),
                         qPrintable(group.key() + QLatin1Char('/') + key.key));
            }
        }
        // The settings of one screen, also with a value that an old version had as its default.
        for (const auto& [category, name, value] : std::initializer_list<std::tuple<QString, QString, QJsonValue>>{
                 {QStringLiteral("Autotile"), QStringLiteral("AutotileInnerGap"), 8},
                 {QStringLiteral("Autotile"), QStringLiteral("AutotileOuterGap"), 8},
                 {QStringLiteral("Autotile"), QStringLiteral("AutotileUsePerSideOuterGap"), false},
                 {QStringLiteral("ZoneSelector"), QStringLiteral("Position"), 1}}) {
            QVERIFY2(
                ConfigMigration::isCurrentWithoutVersion(
                    {{QStringLiteral("PerScreen"),
                      QJsonObject{{category, QJsonObject{{QStringLiteral("DP-1"), QJsonObject{{name, value}}}}}}}}),
                qPrintable(name));
        }
        QVERIFY(ConfigMigration::isCurrentWithoutVersion({{QStringLiteral("VirtualScreen:DP-1"), QJsonObject()}}));
    }

    /// A real file of each old version is no current file when its version line is gone.
    void eachOldFileIsOld()
    {
        const QDir golden(QStringLiteral(PZ_CONFIG_MIGRATION_GOLDEN_DIR));
        int files = 0;
        QDirIterator it(golden.path(), {QStringLiteral("config.json")}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            QFile file(it.next());
            if (!file.fileName().contains(QLatin1String("/input/"))) {
                continue;
            }
            QVERIFY(file.open(QIODevice::ReadOnly));
            QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
            QVERIFY(!root.isEmpty());
            root.remove(QStringLiteral("_version"));
            QVERIFY2(!ConfigMigration::isCurrentWithoutVersion(root), qPrintable(file.fileName()));
            ++files;
        }
        QCOMPARE_GE(files, 8);
    }

    /// The names that the steps change, one for each step that changes any, beside a current one.
    void aNameOfAnOldVersionIsOld_data()
    {
        QTest::addColumn<QByteArray>("old");
        QTest::newRow("1") << QByteArray(R"({"Editor": {"EditorDuplicateShortcut": "Ctrl+D"}})");
        QTest::newRow("2") << QByteArray(R"({"Snapping": {"Behavior": {"Display": {"DisabledMonitors": "DP-9"}}}})");
        QTest::newRow("3") << QByteArray(R"({"Display": {"snappingDisabledMonitors": "DP-9"}})");
        QTest::newRow("4") << QByteArray(R"({"Snapping": {"Gaps": {"Inner": 4}}})");
        QTest::newRow("4, one screen") << QByteArray(R"({"PerScreen": {"Snapping": {"DP-1": {"ZonePadding": 4}}}})");
        QTest::newRow("5") << QByteArray(R"({"Snapping": {"Zones": {"Colors": {"UseSystem": false}}}})");
        QTest::newRow("6") << QByteArray(
            R"({"Animations": {"ShaderProfileTree": {"overrides": [{"path": "window.movement.snapIn"}]}}})");
        QTest::newRow("8") << QByteArray(R"({"Snapping": {"Behavior": {"Triggers": "[]"}}})");
        QTest::newRow("9") << QByteArray(R"({"Rendering": {"Backend": "vulkan"}})");
        QTest::newRow("11") << QByteArray(R"({"Snapping": {"Effects": {"OsdStyle": 0}}})");
        QTest::newRow("a conversion that did not end") << QByteArray(R"({"_v4DisableStash": {}})");
        QTest::newRow("no name") << QByteArray("{}");
    }
    void aNameOfAnOldVersionIsOld()
    {
        QFETCH(const QByteArray, old);
        QJsonObject root = QJsonDocument::fromJson(old).object();
        QVERIFY(!ConfigMigration::isCurrentWithoutVersion(root));
        // A current name does not change that.
        if (!root.isEmpty()) {
            root.insert(QStringLiteral("Shaders"), QJsonObject{{QStringLiteral("FrameRate"), 47}});
            QVERIFY(!ConfigMigration::isCurrentWithoutVersion(root));
        }
    }

    /// The assignments of an old version wait beside a file that the user wrote by hand. Both survive.
    void oldAssignmentsBesideACurrentFile()
    {
        const Values inFile{true, 321, 47, QStringLiteral("Ctrl+Alt+Shift+D")};
        QJsonObject config = currentConfig(inFile);
        config.remove(QStringLiteral("_version"));
        const IsolatedConfigGuard guard;
        QVERIFY(writeConfig(config));
        QFile assignments(QFileInfo(ConfigDefaults::rulesFilePath()).absolutePath()
                          + QStringLiteral("/assignments.json"));
        QVERIFY(assignments.open(QIODevice::WriteOnly));
        QVERIFY(assignments.write(R"({"Assignment:DP-2": {"Mode": 1, "TilingAlgorithm": "bsp"}})") > 0);
        assignments.close();

        const Settings settings;
        QCOMPARE(valuesOf(settings), inFile);
        QFile rules(ConfigDefaults::rulesFilePath());
        QVERIFY(rules.open(QIODevice::ReadOnly));
        QVERIFY(rules.readAll().contains("DP-2"));
    }

    /// The settings app edits the files of two hosts. The old file of PlasmaZones is converted. The file of the other
    /// host has version 1: it applies, a save works, and it keeps its version. The order makes no difference. This
    /// guards the engine pin, which keeps a version for each file.
    void fileOfAnotherHostKeepsItsVersion_data()
    {
        QTest::addColumn<bool>("isOwnFirst");
        QTest::newRow("PlasmaZones first") << true;
        QTest::newRow("the other host first") << false;
    }

    void fileOfAnotherHostKeepsItsVersion()
    {
        QFETCH(const bool, isOwnFirst);
        const Values own{true, 321, 47, QStringLiteral("Ctrl+Alt+Shift+D")};
        const Values foreign{true, 222, 33, QStringLiteral("Ctrl+Alt+Shift+B")};
        QJsonObject foreignConfig = currentConfig(foreign);
        QVERIFY(!foreignConfig.isEmpty());
        foreignConfig.insert(QStringLiteral("_version"), 1);

        const IsolatedConfigGuard guard;
        QVERIFY(writeConfig(versionOneConfig(own)));
        const QString path = guard.configPath() + QStringLiteral("/phosphor-works/otherhost/config.json");
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write(QJsonDocument(foreignConfig).toJson()) > 0);
        file.close();

        const auto editOwn = [&own] {
            Settings settings;
            QCOMPARE(valuesOf(settings), own);
            settings.setAnimationsEnabled(!settings.animationsEnabled());
            QVERIFY(settings.save());
            QCOMPARE(readConfig().value(QStringLiteral("_version")).toInt(), ConfigSchemaVersion);
        };
        const auto editForeign = [&foreign, &path] {
            const auto backend = PhosphorEngineRuntime::createConfigBackend(path, 1);
            Settings settings(backend.get(), nullptr, nullptr, nullptr);
            QCOMPARE(valuesOf(settings), foreign);
            const bool animations = !settings.animationsEnabled();
            settings.setAnimationsEnabled(animations);
            QVERIFY(settings.save());
            QFile saved(path);
            QVERIFY(saved.open(QIODevice::ReadOnly));
            QCOMPARE(QJsonDocument::fromJson(saved.readAll()).object().value(QStringLiteral("_version")).toInt(), 1);
            const auto again = PhosphorEngineRuntime::createConfigBackend(path, 1);
            const Settings next(again.get(), nullptr, nullptr, nullptr);
            QCOMPARE(valuesOf(next), foreign);
            QCOMPARE(next.animationsEnabled(), animations);
        };
        if (isOwnFirst) {
            editOwn();
        }
        editForeign();
        if (!isOwnFirst) {
            editOwn();
        }
        QCOMPARE(readConfig().value(QStringLiteral("_version")).toInt(), ConfigSchemaVersion);
    }

    /// The engine finds the file of the conversion hooks also in a process with another app directory.
    void theConversionKnowsItsOwnFile()
    {
        const IsolatedConfigGuard guard;
        const QString own = ConfigDefaults::configFilePath();
        const auto restore = qScopeGuard([name = PhosphorPaths::appDirectoryName()] {
            PhosphorPaths::setAppDirectoryName(name);
        });
        PhosphorPaths::setAppDirectoryName(QStringLiteral("otherhost"));
        QCOMPARE_NE(ConfigDefaults::configFilePath(), own);
        QVERIFY(PhosphorEngineRuntime::isMigrationHostConfigPath(own));
        QVERIFY(!PhosphorEngineRuntime::isMigrationHostConfigPath(ConfigDefaults::configFilePath()));
    }

    void eachKindOfFile_data()
    {
        QTest::addColumn<QString>("kind");
        // "start", or "reload" and "first file" while the program runs, with and without a file from before.
        QTest::addColumn<QString>("read");
        QTest::addColumn<QString>("expected");
        const auto row = [](const char* name, const char* kind, const char* read, const char* expected) {
            QTest::newRow(name) << QString::fromLatin1(kind) << QString::fromLatin1(read)
                                << QString::fromLatin1(expected);
        };
        row("old, start", "old", "start", "file, save works, version current, next start file, change kept");
        // No program converts it before the next start, and its own keys would be lost at a save.
        row("old, reload", "old", "reload", "before, save refused, version old, next start file");
        row("no version by hand, start", "handmade", "start",
            "file, save works, version current, next start file, change kept");
        // The version line is gone from an old file. Each one still counts as version 1.
        row("version 1 without its line, start", "old without version", "start",
            "file, save works, version current, next start file, change kept");
        row("version 3 without its line, start", "version 3 name", "start",
            "only Snapping, save works, version current, next start only Snapping, change kept");
        row("names of versions 1 and 12, start", "version 1 name", "start",
            "only Snapping, save works, version current, next start only Snapping, change kept");
        row("no version by hand, reload", "handmade", "reload",
            "file, save works, version current, next start file, change kept");
        row("no version after a failed conversion, start", "failed", "start",
            "defaults, save refused, version none, next start file");
        row("no version after a failed conversion, reload", "failed", "reload",
            "defaults, save refused, version none, next start file");
        row("current, start", "current", "start", "file, save works, version current, next start file, change kept");
        row("current, reload", "current", "reload", "file, save works, version current, next start file, change kept");
        row("old, first file", "old", "first file", "defaults, save refused, version old, next start file");
        // A save writes the version.
        row("no version by hand, first file", "handmade", "first file",
            "file, save works, version current, next start file, change kept");
        row("current, first file", "current", "first file",
            "file, save works, version current, next start file, change kept");
    }

    void eachKindOfFile()
    {
        QFETCH(const QString, kind);
        QFETCH(const QString, read);
        QFETCH(const QString, expected);

        Values defaults;
        {
            const IsolatedConfigGuard guard;
            defaults = valuesOf(Settings());
        }
        const Values inFile{!defaults.onAllMonitors, 321, 47, QStringLiteral("Ctrl+Alt+Shift+D")};
        const Values before{defaults.onAllMonitors, 222, 33, QStringLiteral("Ctrl+Alt+Shift+B")};
        const auto tell = [&](const Settings& settings) -> QString {
            const Values now = valuesOf(settings);
            if (now == inFile) {
                return QStringLiteral("file");
            }
            if (now == before) {
                return QStringLiteral("before");
            }
            if (now == defaults) {
                return QStringLiteral("defaults");
            }
            QStringList groups;
            if (now.onAllMonitors == inFile.onAllMonitors) {
                groups.append(QStringLiteral("Snapping"));
            }
            if (now.duration == inFile.duration) {
                groups.append(QStringLiteral("Animations"));
            }
            if (now.frameRate == inFile.frameRate) {
                groups.append(QStringLiteral("Shaders"));
            }
            if (now.duplicate == inFile.duplicate) {
                groups.append(QStringLiteral("Editor"));
            }
            return QStringLiteral("only ") + groups.join(QLatin1Char('+'));
        };

        const QJsonObject current = currentConfig(inFile);
        const QJsonObject running = currentConfig(before);
        QVERIFY(!current.isEmpty() && !running.isEmpty());
        const bool isFailed = kind == QLatin1String("failed");
        QJsonObject config = kind == QLatin1String("old") || isFailed ? versionOneConfig(inFile) : current;
        if (kind == QLatin1String("old without version")) {
            config = versionOneConfig(inFile);
        } else if (kind == QLatin1String("version 3 name")) {
            config.insert(QStringLiteral("Display"),
                          QJsonObject{{QStringLiteral("snappingDisabledMonitors"), QStringLiteral("DP-9")}});
        } else if (kind == QLatin1String("version 1 name")) {
            config.insert(QStringLiteral("Display"),
                          QJsonObject{{QStringLiteral("ShowOnAllMonitors"), inFile.onAllMonitors}});
        }
        if (kind != QLatin1String("old") && kind != QLatin1String("current")) {
            config.remove(QStringLiteral("_version"));
        }
        if (isFailed) {
            config.insert(QStringLiteral("WindowTracking"),
                          QJsonObject{{QStringLiteral("Last"), QStringLiteral("one")}});
        }

        const IsolatedConfigGuard guard;
        // The step to version 2 moves WindowTracking to session.json, and cannot write it.
        const QString blocked = ConfigDefaults::sessionFilePath();
        QVERIFY(!isFailed || QDir().mkpath(blocked));
        // The conversion that failed was at the start, so its file is there then.
        const bool isStart = read == QLatin1String("start");
        if (isStart || isFailed) {
            QVERIFY(writeConfig(config));
        } else if (read == QLatin1String("reload")) {
            QVERIFY(writeConfig(running));
        }
        auto program = std::make_unique<Settings>();
        if (!isStart) {
            QVERIFY(writeConfig(config));
            program->load();
        }
        QString seen = tell(*program);

        const bool animations = !program->animationsEnabled();
        program->setAnimationsEnabled(animations);
        const bool isSaved = program->save();
        const QJsonValue version = readConfig().value(QStringLiteral("_version"));
        seen += QStringLiteral(", save %1, version %2")
                    .arg(isSaved ? QStringLiteral("works") : QStringLiteral("refused"),
                         version.isUndefined()                        ? QStringLiteral("none")
                             : version.toInt() == ConfigSchemaVersion ? QStringLiteral("current")
                                                                      : QStringLiteral("old"));
        program.reset();

        QVERIFY(!isFailed || QDir().rmdir(blocked));
        ConfigMigration::resetMigrationGuardForTesting();
        const Settings next;
        seen += QStringLiteral(", next start ") + tell(next);
        if (isSaved) {
            seen += next.animationsEnabled() == animations ? QStringLiteral(", change kept")
                                                           : QStringLiteral(", change lost");
        }
        QCOMPARE(seen, expected);
    }
};

QTEST_MAIN(TestConfigVersions)
#include "test_config_versions.moc"
