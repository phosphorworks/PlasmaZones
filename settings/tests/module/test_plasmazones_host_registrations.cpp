// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_plasmazones_host_registrations.cpp
 * @brief What PlasmaZones gives the settings modules through the host
 *        contracts of the engine runtime.
 *
 * The contracts are the config history (ConfigMigrationHost) and the
 * placement settings host (PlacementSettingsHost).
 *
 * The hooks of the config history run on fixtures: a profile delta, an
 * imported config file of an old version, and an imported INI file. The
 * placement settings host has the lattice of the move preview, the
 * prerequisite of dynamic workspaces and the KZones import source.
 */

#include "common/engineruntimenamespace.h"
#include "common/hostsettings.h"
#include "common/watchpath.h"
#include "common/workspacesprerequisite.h"
#include "config/configmigration.h"
#include "helpers/IsolatedConfigGuard.h"
#include "plasmazonesplacementhost.h"

#include <PhosphorConfig/HostDirectory.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/ConfigKeys.h>
#include <PhosphorEngineRuntime/ConfigMigrationHost.h>
#include <PhosphorEngineRuntime/PlacementSettingsHost.h>
#include <PhosphorEngineRuntime/Settings.h>
#include <PhosphorIpc/IpcRouter.h>

#include <cstdio>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace PlasmaZones;
using PlasmaZones::TestHelpers::IsolatedConfigGuard;

namespace {

QJsonObject readObject(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QJsonDocument::fromJson(file.readAll()).object();
}

bool writeText(const QString& path, const QByteArray& text)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(text) == text.size();
}

/// A v5 delta that overrides a zone color with the system palette off, and
/// a label font with its color.
QJsonObject v5ZoneColorsDelta()
{
    const QJsonObject colors{{QStringLiteral("UseSystem"), false},
                             {QStringLiteral("Highlight"), QStringLiteral("#ffaa0000")}};
    const QJsonObject labels{{QStringLiteral("FontColor"), QStringLiteral("#ff00ff00")},
                             {QStringLiteral("FontFamily"), QStringLiteral("Noto Sans")}};
    const QJsonObject zones{{QStringLiteral("Colors"), colors}, {QStringLiteral("Labels"), labels}};
    return {{ConfigKeys::versionKey(), 5}, {QStringLiteral("Snapping"), QJsonObject{{QStringLiteral("Zones"), zones}}}};
}

QJsonObject zonesGroup(const QJsonObject& root, const QString& name)
{
    return root.value(QStringLiteral("Snapping"))
        .toObject()
        .value(QStringLiteral("Zones"))
        .toObject()
        .value(name)
        .toObject();
}

/// Whether @p node holds, at any depth, a match leaf on the app id of the
/// window with the pattern @p appId.
bool holdsAppIdLeaf(const QJsonValue& node, const QString& appId)
{
    if (node.isArray()) {
        for (const QJsonValue& child : node.toArray()) {
            if (holdsAppIdLeaf(child, appId)) {
                return true;
            }
        }
        return false;
    }
    const QJsonObject object = node.toObject();
    if (object.value(QLatin1String("field")).toString() == QLatin1String("appId")
        && object.value(QLatin1String("op")).toString() == QLatin1String("appIdMatches")
        && object.value(QLatin1String("value")).toString() == appId) {
        return true;
    }
    for (auto it = object.constBegin(); it != object.constEnd(); ++it) {
        if ((it->isObject() || it->isArray()) && holdsAppIdLeaf(*it, appId)) {
            return true;
        }
    }
    return false;
}

/// Whether the rule store holds a rule that excludes the application
/// @p appId and does nothing else.
bool rulesExclude(const QString& appId)
{
    const QJsonArray rules = readObject(ConfigDefaults::rulesFilePath()).value(QLatin1String("rules")).toArray();
    for (const QJsonValue& value : rules) {
        const QJsonObject rule = value.toObject();
        const QJsonArray actions = rule.value(QLatin1String("actions")).toArray();
        if (actions.size() == 1
            && actions.first().toObject().value(QLatin1String("type")).toString() == QLatin1String("exclude")
            && holdsAppIdLeaf(rule.value(QLatin1String("match")), appId)) {
            return true;
        }
    }
    return false;
}

} // namespace

class TestPlasmaZonesHostRegistrations : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        initPlasmaZonesHost();
        installPlasmaZonesPlacementSettingsHost();
    }

    /// Every hook of the config history is installed, with the versions of
    /// PlasmaZones.
    void configMigrationHost_isInstalled()
    {
        const ConfigMigrationHost& host = configMigrationHost();
        QCOMPARE(host.schemaVersion, ConfigSchemaVersion);
        QVERIFY(host.ensureConfig != nullptr);
        QCOMPARE(host.oldestProfileVersion, 5);
        QCOMPARE(host.oldestImportOverRules, 4);
        QVERIFY(host.migrateProfile != nullptr);
        QVERIFY(host.quarantineCopies != nullptr);
        QVERIFY(host.migrateImportedConfig != nullptr);
        QVERIFY(host.convertLegacyConfig != nullptr);
    }

    /// A pre-v6 child profile loses its zone colors, whose meaning depends on
    /// its parents, and keeps the rest. It ends at the current version.
    void migrateProfile_dropsTheZoneColorsOfAPreV6Child()
    {
        QJsonObject delta = v5ZoneColorsDelta();
        QVERIFY(configMigrationHost().migrateProfile(delta, true));
        QCOMPARE(delta.value(ConfigKeys::versionKey()).toInt(), ConfigSchemaVersion);
        QVERIFY(!zonesGroup(delta, QStringLiteral("Colors")).contains(QStringLiteral("Highlight")));
        QVERIFY(!zonesGroup(delta, QStringLiteral("Labels")).contains(QStringLiteral("FontColor")));
        QCOMPARE(zonesGroup(delta, QStringLiteral("Labels")).value(QStringLiteral("FontFamily")).toString(),
                 QStringLiteral("Noto Sans"));
    }

    /// A root profile holds its whole state, so its colors go through the
    /// chain. A pick made with the palette off stays.
    void migrateProfile_keepsTheZoneColorsOfARoot()
    {
        QJsonObject delta = v5ZoneColorsDelta();
        QVERIFY(configMigrationHost().migrateProfile(delta, false));
        QCOMPARE(delta.value(ConfigKeys::versionKey()).toInt(), ConfigSchemaVersion);
        QCOMPARE(zonesGroup(delta, QStringLiteral("Colors")).value(QStringLiteral("Highlight")).toString(),
                 QStringLiteral("#ffaa0000"));
    }

    /// An imported v3 config file goes through the chain and the v4 finalize
    /// pass. The exclusions become rules, and the file ends at the current
    /// version with no stash left.
    void migrateImportedConfig_bringsAV3FileUp()
    {
        IsolatedConfigGuard guard;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("imported.json"));
        const QJsonObject v3{{ConfigKeys::versionKey(), 3},
                             {QStringLiteral("Exclusions"),
                              QJsonObject{{QStringLiteral("Applications"), QStringLiteral("org.example.Imported")}}}};
        QVERIFY(writeText(path, QJsonDocument(v3).toJson()));

        QVERIFY(configMigrationHost().migrateImportedConfig(path));

        const QJsonObject migrated = readObject(path);
        QCOMPARE(migrated.value(ConfigKeys::versionKey()).toInt(), ConfigSchemaVersion);
        QVERIFY(!migrated.contains(QStringLiteral("Exclusions")));
        for (auto it = migrated.constBegin(); it != migrated.constEnd(); ++it) {
            QVERIFY2(!it.key().startsWith(QLatin1String("_v4")), qPrintable(it.key()));
        }
        QVERIFY(rulesExclude(QStringLiteral("org.example.Imported")));
    }

    /// A profile stores only what differs from its parent. A child that shows
    /// the displays writes the switch, so that it wins over a parent with none.
    void migrateProfile_turnsTheDisplayStyleIntoASwitch()
    {
        for (const bool shown : {false, true}) {
            const QJsonObject effects{{QStringLiteral("OsdStyle"), shown ? 1 : 0}};
            QJsonObject delta{{ConfigKeys::versionKey(), 11},
                              {QStringLiteral("Snapping"), QJsonObject{{QStringLiteral("Effects"), effects}}}};
            QVERIFY(configMigrationHost().migrateProfile(delta, true));
            QCOMPARE(delta.value(QStringLiteral("Snapping")).toObject().value(QStringLiteral("Effects")).toObject(),
                     (QJsonObject{{QStringLiteral("ShowOsd"), shown}}));
        }
    }

    /// An imported v11 file with the display style "None" keeps the displays off.
    void migrateImportedConfig_keepsTheDisplaysOff()
    {
        IsolatedConfigGuard guard;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("imported.json"));
        const QJsonObject effects{{QStringLiteral("OsdStyle"), 0}};
        const QJsonObject v11{{ConfigKeys::versionKey(), 11},
                              {QStringLiteral("Snapping"), QJsonObject{{QStringLiteral("Effects"), effects}}}};
        QVERIFY(writeText(path, QJsonDocument(v11).toJson()));

        QVERIFY(configMigrationHost().migrateImportedConfig(path));

        const QJsonObject snapping = readObject(path).value(QStringLiteral("Snapping")).toObject();
        QCOMPARE(snapping.value(QStringLiteral("Effects")).toObject(),
                 (QJsonObject{{QStringLiteral("ShowOsd"), false}}));
    }

    /// An imported INI file becomes a JSON config file at the current
    /// version, with its exclusions as rules.
    void convertLegacyConfig_convertsAnIniFile()
    {
        IsolatedConfigGuard guard;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString source = dir.filePath(QStringLiteral("imported.ini"));
        const QString target = dir.filePath(QStringLiteral("config.json"));
        QVERIFY(writeText(source, "[Exclusions]\nApplications=org.example.Legacy\n"));

        QVERIFY(configMigrationHost().convertLegacyConfig(source, target));

        const QJsonObject converted = readObject(target);
        QCOMPARE(converted.value(ConfigKeys::versionKey()).toInt(), ConfigSchemaVersion);
        QVERIFY(!converted.contains(QStringLiteral("Exclusions")));
        QVERIFY(rulesExclude(QStringLiteral("org.example.Legacy")));
    }

    /// The lattice of the move preview has 4 x 4 nodes, at rest after a
    /// reset, and deflected when the frame moves.
    void placementHost_hasTheMoveLattice()
    {
        const PlacementSettingsHost& host = placementSettingsHost();
        QVERIFY(host.createMoveLattice != nullptr);
        const std::unique_ptr<IMoveLattice> lattice = host.createMoveLattice();
        QVERIFY(lattice);
        const QRectF frame(0, 0, 400, 300);
        lattice->reset(frame, QPointF(200, 20));
        const QVector<QVector2D> rest = lattice->step(frame, 0);
        QCOMPARE(rest.size(), 16);
        bool moved = false;
        for (int i = 0; i < 10; ++i) {
            for (const QVector2D& offset : lattice->step(frame.translated(40.0 * (i + 1), 0), 16)) {
                moved = moved || !qFuzzyIsNull(offset.length());
            }
        }
        QVERIFY(moved);
    }

    /// KZones is the one import source, with its labels and its actions.
    void placementHost_hasTheKZonesImport()
    {
        const QList<LayoutImportSource>& sources = placementSettingsHost().layoutImportSources;
        QCOMPARE(sources.size(), 1);
        const LayoutImportSource& kzones = sources.constFirst();
        QCOMPARE(kzones.id, QStringLiteral("kzones"));
        QCOMPARE(kzones.importLabel, QStringLiteral("Import from KZones"));
        QCOMPARE(kzones.fileLabel, QStringLiteral("Import KZones File…"));
        QCOMPARE(kzones.fileDialogTitle, QStringLiteral("Import KZones Layout File"));
        QCOMPARE(kzones.fileNameFilters.size(), 2);
        QVERIFY(kzones.configAvailable);
        QVERIFY(kzones.importConfig);
        QVERIFY(kzones.importFile);
    }

    /// While a file and its folders do not exist, the nearest folder that
    /// exists is watched. Each step that appears moves the watch closer, and
    /// the file itself is watched once it exists.
    void watchFileOrNearestFolder_followsTheFolders()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString base = QDir(dir.path()).absolutePath();
        const QString file = base + QStringLiteral("/a/b/config.json");
        QFileSystemWatcher watcher;
        watchFileOrNearestFolder(watcher, file);
        QCOMPARE(watcher.directories(), QStringList{base});
        QVERIFY(watcher.files().isEmpty());

        QVERIFY(QDir().mkpath(base + QStringLiteral("/a/b")));
        watchFileOrNearestFolder(watcher, file);
        QCOMPARE(watcher.directories(), QStringList{base + QStringLiteral("/a/b")});

        QVERIFY(writeText(file, "{}"));
        watchFileOrNearestFolder(watcher, file);
        QVERIFY(watcher.directories().isEmpty());
        QCOMPARE(watcher.files(), QStringList{file});

        QVERIFY(QFile::remove(file));
        watchFileOrNearestFolder(watcher, file);
        QCOMPARE(watcher.directories(), QStringList{base + QStringLiteral("/a/b")});
    }

    /// A save that renames a new file over the watched one, before the
    /// watcher reports it, still moves the watch to the new file. A later
    /// change of the new file shows.
    void watchFileOrNearestFolder_followsAFileRenamedOverIt()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = QDir(dir.path()).absoluteFilePath(QStringLiteral("config.json"));
        const QString replacement = QDir(dir.path()).absoluteFilePath(QStringLiteral("config.json.new"));
        QVERIFY(writeText(file, "{}"));
        QFileSystemWatcher watcher;
        watchFileOrNearestFolder(watcher, file);
        QCOMPARE(watcher.files(), QStringList{file});

        // Another process still has the old file open, so the kernel does
        // not report its deletion, and the old watch stays listed.
        QFile oldFile(file);
        QVERIFY(oldFile.open(QIODevice::ReadOnly));
        QVERIFY(writeText(replacement, "{\"a\": 1}"));
        QVERIFY(::rename(QFile::encodeName(replacement).constData(), QFile::encodeName(file).constData()) == 0);
        watchFileOrNearestFolder(watcher, file);
        QCOMPARE(watcher.files(), QStringList{file});

        // Let the events of the rename go by, then change the new file.
        QTest::qWait(100);
        QSignalSpy changed(&watcher, &QFileSystemWatcher::fileChanged);
        watchFileOrNearestFolder(watcher, file);
        QVERIFY(writeText(file, "{\"a\": 2}"));
        QTRY_VERIFY(changed.count() > 0);
    }

    /// Dynamic workspaces need KWin's per-output desktops or the consent.
    /// The watch reports a change of the consent that another writer makes.
    void placementHost_hasTheWorkspacesPrerequisite()
    {
        const PlacementSettingsHost& host = placementSettingsHost();
#ifdef PLASMAZONES_USE_KDE_FRAMEWORKS
        QVERIFY(host.supportsDynamicWorkspaces);
        QVERIFY(host.workspacesPrerequisiteMet != nullptr);
        QVERIFY(host.watchWorkspacesPrerequisite != nullptr);
        IsolatedConfigGuard guard;
        Settings settings;
        // No kwinrc in the test folders, and no consent.
        QVERIFY(!host.workspacesPrerequisiteMet(settings));
        QVERIFY(settings.setHostValue(ConfigDefaults::workspacesBehaviorGroup(), HostSettings::manageKWinPerOutputKey(),
                                      true));
        QVERIFY(host.workspacesPrerequisiteMet(settings));

        QObject context;
        int calls = 0;
        host.watchWorkspacesPrerequisite(&context, [&calls] {
            ++calls;
        });
        WorkspacesPrerequisite::instance().notifyConsentChanged();
        QCOMPARE(calls, 1);
#else
        QVERIFY(!host.supportsDynamicWorkspaces);
        QVERIFY(host.workspacesPrerequisiteMet == nullptr);
#endif
    }

    /// shouldInstallPlasmaZonesPlacementHost() allows isolated descriptor-less
    /// environments, installs when "plasmazones" resolves with a valid
    /// configPath, and fails closed for foreign, unmatched, ambiguous, or
    /// unexpandable resolutions.
    void shouldInstallPlasmaZonesPlacementHost_selectionRules()
    {
        const auto makeDescriptor = [](const QString& id, const QString& name, const QString& socketRole,
                                       const QStringList& desktops) {
            PhosphorConfig::HostDescriptor desc;
            desc.id = id;
            desc.name = name;
            desc.socketRole = socketRole;
            desc.backend = QStringLiteral("json");
            desc.configPath = QStringLiteral("$XDG_CONFIG_HOME/phosphor-works/%1/config.json").arg(id);
            desc.desktops = desktops;
            desc.configVersion = 1;
            return desc;
        };

        const QList<PhosphorConfig::HostDescriptor> descriptors{
            makeDescriptor(QStringLiteral("phosphor"), QStringLiteral("Phosphor"), QStringLiteral("phosphor-placement"),
                           {QStringLiteral("Phosphor")}),
            makeDescriptor(QStringLiteral("plasmazones"), QStringLiteral("PlasmaZones"),
                           QStringLiteral("phosphor-placement"), {QStringLiteral("KDE")}),
        };

        // Empty descriptors (isolated unit tests) install PlasmaZones's host.
        QVERIFY(shouldInstallPlasmaZonesPlacementHost({}, std::nullopt, 0, {QStringLiteral("GNOME")}));

        // Active desktop "KDE" resolves "plasmazones" -> install.
        QVERIFY(shouldInstallPlasmaZonesPlacementHost(descriptors, std::nullopt, 0, {QStringLiteral("KDE")}));

        // Foreign desktop "Phosphor" resolves "phosphor" -> skip.
        QVERIFY(!shouldInstallPlasmaZonesPlacementHost(descriptors, std::nullopt, 0, {QStringLiteral("Phosphor")}));

        // Unmatched desktop "GNOME" resolves no host -> fail closed (skip).
        QVERIFY(!shouldInstallPlasmaZonesPlacementHost(descriptors, std::nullopt, 0, {QStringLiteral("GNOME")}));

        // Ambiguous desktops with no record resolve no host -> fail closed (skip).
        QVERIFY(!shouldInstallPlasmaZonesPlacementHost(descriptors, std::nullopt, 0,
                                                       {QStringLiteral("KDE"), QStringLiteral("Phosphor")}));

        // Unexpandable configPath yields empty resolved path -> fail closed (skip).
        PhosphorConfig::HostDescriptor badPathDesc =
            makeDescriptor(QStringLiteral("plasmazones"), QStringLiteral("PlasmaZones"),
                           QStringLiteral("phosphor-placement"), {QStringLiteral("KDE")});
        badPathDesc.configPath = QStringLiteral("$UNKNOWN_ROOT/plasmazones/config.json");
        QVERIFY(!shouldInstallPlasmaZonesPlacementHost({badPathDesc}, std::nullopt, 0, {QStringLiteral("KDE")}));

        // Running foreign host record wins over KDE desktop -> skip.
        PhosphorConfig::HostRecord phosphorRecord;
        phosphorRecord.host = QStringLiteral("phosphor");
        phosphorRecord.configPath = QStringLiteral("/tmp/phosphor-config.json");
        phosphorRecord.pid = 4242;
        phosphorRecord.written = QDateTime::currentDateTimeUtc();
        QVERIFY(!shouldInstallPlasmaZonesPlacementHost(descriptors, phosphorRecord, 4242, {QStringLiteral("KDE")}));

        // Running PlasmaZones host record wins over foreign desktop -> install.
        PhosphorConfig::HostRecord pzRecord;
        pzRecord.host = QStringLiteral("plasmazones");
        pzRecord.configPath = QStringLiteral("/tmp/plasmazones-config.json");
        pzRecord.pid = 7331;
        pzRecord.written = QDateTime::currentDateTimeUtc();
        QVERIFY(shouldInstallPlasmaZonesPlacementHost(descriptors, pzRecord, 7331, {QStringLiteral("Phosphor")}));
    }

    /// probePlacementSocketPid() returns 0 for non-absolute or absent paths and
    /// returns the server PID via SO_PEERCRED for a live IpcRouter socket.
    /// probePlacementHostPid() probes the recorded host's role first.
    void probePlacementSocketPid_andHostPid()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        QCOMPARE(probePlacementSocketPid(QStringLiteral("relative.sock")), qint64{0});
        QCOMPARE(probePlacementSocketPid(dir.filePath(QStringLiteral("missing.sock"))), qint64{0});

        const QString socketPath = dir.filePath(QStringLiteral("p.sock"));
        PhosphorIpc::IpcRouter router;
        QVERIFY(router.start(socketPath));
        const auto stopRouter = qScopeGuard([&router] {
            router.stop();
        });
        QCOMPARE(probePlacementSocketPid(socketPath), QCoreApplication::applicationPid());

        PhosphorConfig::HostDescriptor descA;
        descA.id = QStringLiteral("phosphor");
        descA.socketRole = QStringLiteral("role-a");
        PhosphorConfig::HostDescriptor descB;
        descB.id = QStringLiteral("plasmazones");
        descB.socketRole = QStringLiteral("role-b");
        PhosphorConfig::HostRecord record;
        record.host = QStringLiteral("plasmazones");
        record.configPath = QStringLiteral("/tmp/pz.json");
        record.pid = QCoreApplication::applicationPid();
        record.written = QDateTime::currentDateTimeUtc();

        QStringList probedRoles;
        const qint64 pid = probePlacementHostPid({descA, descB}, record, [&](const QString& role) {
            probedRoles.append(role);
            return role == QLatin1String("role-a") ? socketPath : dir.filePath(QStringLiteral("absent.sock"));
        });
        QCOMPARE(probedRoles, (QStringList{QStringLiteral("role-b"), QStringLiteral("role-a")}));
        QCOMPARE(pid, QCoreApplication::applicationPid());
    }
};

QTEST_MAIN(TestPlasmaZonesHostRegistrations)
#include "test_plasmazones_host_registrations.moc"
