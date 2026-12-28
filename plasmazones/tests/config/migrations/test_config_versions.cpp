// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/// What a config.json of each kind does at a start, at a reload while the program runs, at a save, and at the next
/// start. Each row goes through all four steps.

#include "common/engineruntimenamespace.h"
#include "config/configmigration.h"
#include "helpers/IsolatedConfigGuard.h"

#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/Settings.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

#include <memory>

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
        // Nothing tells it from a file of version 1, which has other keys in the groups of the same name.
        row("no version by hand, start", "handmade", "start",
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
        // A save must write the version, or the next start takes the file for version 1.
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
        if (kind == QLatin1String("handmade") || isFailed) {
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
