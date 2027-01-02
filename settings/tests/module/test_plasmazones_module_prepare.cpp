// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_plasmazones_module_prepare.cpp
 * @brief End-to-end tests of PlasmaZonesModule::prepare() inside a neutral host
 *        process (`PhosphorPaths::setAppDirectoryName("neutral-facet-test")`).
 *
 * Proves that a neutral Facet process that never calls initPlasmaZonesHost(),
 * ConfigMigration::ensureJsonConfig(), or setPlacementSettingsHost() can start
 * ModuleHost and:
 *   1. Run PlasmaZonesModule::prepare() before placement loads.
 *   2. Migrate a realistic PlasmaZones 3.x INI config (plasmazonesrc) into
 *      `<XDG_CONFIG_HOME>/phosphor-works/plasmazones/config.json` and
 *      `rules.json` WITHOUT mutating PhosphorPaths::appDirectoryName().
 *   3. Install PlasmaZones' PlacementSettingsHost capabilities.
 *   4. Let `placement` discover PlasmaZones via HostDirectory and read the
 *      migrated 3.x settings.
 *   5. Resolve all legacy 3.x page and extension-anchor aliases through
 *      ModuleHost::resolvePageAlias().
 *   6. Provide live keyboard shortcut references and embedded release notes
 *      through ModuleHost and ModuleReleaseNotes.
 *   7. Load DaemonHeaderControl.qml cleanly with zero QML warnings.
 *   8. Leave a pre-installed foreign PlacementSettingsHost untouched when
 *      HostDirectory("placement") resolves a foreign host (via desktop match
 *      or SO_PEERCRED running-host probe).
 */

#include "common/engineruntimenamespace.h"
#include "common/hostsettings.h"
#include "config/configmigration.h"
#include "helpers/IsolatedConfigGuard.h"
#include "version.h"

#include <PhosphorConfig/HostDirectory.h>
#include <PhosphorConfig/IBackend.h>
#include <PhosphorConfig/JsonBackend.h>
#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ModuleHost.h>
#include <PhosphorControl/ModuleMetadata.h>
#include <PhosphorControl/ModuleReleaseNotes.h>
#include <PhosphorControl/Notice.h>
#include <PhosphorControl/PageController.h>
#include <PhosphorControl/PageRegistry.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/ConfigKeys.h>
#include <PhosphorEngineRuntime/ConfigMigrationHost.h>
#include <PhosphorEngineRuntime/PlacementSettingsHost.h>
#include <PhosphorIpc/IpcRouter.h>
#include <PhosphorPaths/QmlRuntime.h>
#include <PhosphorPaths/SuiteDirectories.h>
#include <PhosphorPlacementControlCore/PlacementControlSession.h>
#include <PhosphorPlacementControlCore/PlacementHostResolver.h>
#include <PhosphorRegistry/PluginCatalog.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QProcessEnvironment>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlError>
#include <QQmlPropertyMap>
#include <QQuickItem>
#include <QQuickStyle>
#include <QScopeGuard>
#include <QSet>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include <cstdio>
#include <memory>
#include <utility>

#include <sys/stat.h>
#include <unistd.h>

using namespace PlasmaZones;
using PlasmaZones::TestHelpers::IsolatedConfigGuard;

namespace {

constexpr QLatin1StringView kNeutralAppDir("neutral-facet-test");
constexpr const char* kForeignHostChildCaseEnv = "PLASMAZONES_PREPARE_FOREIGN_CHILD_CASE";

QString readSource(const char* relativePath)
{
    QFile file(QStringLiteral(P_SOURCE_DIR "/") + QLatin1String(relativePath));
    if (!file.open(QIODevice::ReadOnly)) {
        return QString();
    }
    return QString::fromUtf8(file.readAll());
}

QJsonObject readJsonObject(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QJsonDocument::fromJson(file.readAll()).object();
}

bool stagePlugin(const QString& source, const QString& target)
{
    const bool placed = ::link(QFile::encodeName(source).constData(), QFile::encodeName(target).constData()) == 0
        || QFile::copy(source, target);
    if (!placed) {
        return false;
    }
    const QFileDevice::Permissions mode = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
        | QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther;
    return QFile::setPermissions(target, mode);
}

QString stagedPluginsDir()
{
    static QTemporaryDir staging(QStringLiteral(P_MODULE_STAGING_DIR "/prepare-plugins-XXXXXX"));
    static const QString dir = [] {
        QDir().mkpath(QStringLiteral(P_MODULE_STAGING_DIR));
        if (!staging.isValid()) {
            return QString();
        }
        const QString controlDir = staging.filePath(QStringLiteral("control"));
        if (!QDir().mkpath(controlDir)) {
            return QString();
        }
        const QFileDevice::Permissions mode = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
            | QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther;
        QFile::setPermissions(controlDir, mode);
        if (!stagePlugin(QStringLiteral(P_PLASMAZONES_MODULE_PLUGIN), controlDir + QStringLiteral("/plasmazones.so"))
            || !stagePlugin(QStringLiteral(P_PLACEMENT_MODULE_PLUGIN), controlDir + QStringLiteral("/placement.so"))) {
            return QString();
        }
        return controlDir;
    }();
    return dir;
}

/// Scoped environment variable setter that restores the prior state on exit.
class ScopedEnvVar
{
public:
    ScopedEnvVar(const char* name, const QByteArray& value)
        : m_name(name)
        , m_hadPrior(qEnvironmentVariableIsSet(name))
        , m_prior(m_hadPrior ? qgetenv(name) : QByteArray())
    {
        qputenv(m_name, value);
    }

    ~ScopedEnvVar()
    {
        if (m_hadPrior) {
            qputenv(m_name, m_prior);
        } else {
            qunsetenv(m_name);
        }
    }

    ScopedEnvVar(const ScopedEnvVar&) = delete;
    ScopedEnvVar& operator=(const ScopedEnvVar&) = delete;

private:
    const char* m_name;
    bool m_hadPrior;
    QByteArray m_prior;
};

} // namespace

class TestPlasmaZonesModulePrepare : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        // Neutral-host test executable opts out of pz_test_app_directory_name
        // and NEVER calls initPlasmaZonesHost(), ConfigMigration::ensureJsonConfig(),
        // or setPlacementSettingsHost(). Verify that engine defaults are neutral
        // before ModuleHost::start() runs PlasmaZonesModule::prepare().
        PhosphorPaths::setAppDirectoryName(QString(kNeutralAppDir));
        QCOMPARE(PhosphorPaths::appDirectoryName(), QString(kNeutralAppDir));
        QCOMPARE(PhosphorEngineRuntime::configMigrationHost().schemaVersion, 1);
        QVERIFY(!PhosphorEngineRuntime::hasPlacementSettingsHost());
    }

    void init()
    {
        ConfigMigration::resetMigrationGuardForTesting();
    }

    /// In a neutral host process, ModuleHost::start() runs
    /// PlasmaZonesModule::prepare() BEFORE `placement` loads, migrating a
    /// realistic PlasmaZones 3.x INI file into PlasmaZones' config.json and
    /// rules.json without mutating PhosphorPaths::appDirectoryName(), installs
    /// PlasmaZones' PlacementSettingsHost, and lets `placement` discover
    /// PlasmaZones via HostDirectory and read the migrated settings.
    void neutralHost_migrates3xIniAndLoadsPlacementViaHostDirectory()
    {
        const QString pluginDir = stagedPluginsDir();
        QVERIFY(!pluginDir.isEmpty());

        IsolatedConfigGuard guard;
        QTemporaryDir xdgData;
        QVERIFY(xdgData.isValid());
        const QString hostsDir = xdgData.filePath(QStringLiteral("phosphor-works/placement-hosts"));
        QVERIFY(QDir().mkpath(hostsDir));
        QVERIFY(QFile::copy(QStringLiteral(P_SOURCE_DIR "/plasmazones/data/placement-hosts/plasmazones.json"),
                            hostsDir + QStringLiteral("/plasmazones.json")));

        const ScopedEnvVar dataDirsEnv("XDG_DATA_DIRS", xdgData.path().toLocal8Bit());
        const ScopedEnvVar stateEnv("XDG_STATE_HOME", xdgData.filePath(QStringLiteral("state")).toLocal8Bit());
        const ScopedEnvVar desktopEnv("XDG_CURRENT_DESKTOP", QByteArrayLiteral("KDE"));
        const ScopedEnvVar socketEnv("PHOSPHOR_PLACEMENT_SOCKET",
                                     QByteArrayLiteral("/nonexistent/phosphor-placement-prepare-test.sock"));

        // Seed a realistic 3.x INI config file at $XDG_CONFIG_HOME/plasmazonesrc
        // with non-default values so the assertions below prove migrated data
        // rather than schema defaults.
        const QString configRoot = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
        const QString iniPath = configRoot + QStringLiteral("/plasmazonesrc");
        QString iniText = readSource("plasmazones/tests/config/migrations/golden/v1-ini/input/config/plasmazonesrc");
        QVERIFY(!iniText.isEmpty());
        iniText.replace(QStringLiteral("MinimumWindowWidth=200"), QStringLiteral("MinimumWindowWidth=345"));
        iniText.replace(QStringLiteral("OsdStyle=1"), QStringLiteral("OsdStyle=0"));
        {
            QFile iniFile(iniPath);
            QVERIFY(iniFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
            iniFile.write(iniText.toUtf8());
        }
        QVERIFY(QFile::exists(iniPath));

        PhosphorControl::ApplicationController app;
        PhosphorControl::ModuleHost modules(&app);
        modules.setSearchPaths({{pluginDir, PhosphorRegistry::PluginOrigin::Development}});
        modules.setSentinelPath(xdgData.filePath(QStringLiteral("control-loading")));
        modules.setLiveReload(false);
        modules.setLocale(QLocale::c());
        modules.setPrimaryModule(QStringLiteral("placement"));
        modules.start();

        // 1. Neutral process identity MUST remain intact, and prepare() must
        //    have registered PlasmaZones' engine schema version.
        QCOMPARE(PhosphorPaths::appDirectoryName(), QString(kNeutralAppDir));
        QCOMPARE(PhosphorEngineRuntime::configSchemaVersion(), ConfigSchemaVersion);
        QVERIFY(modules.isPrepared(QStringLiteral("plasmazones")));

        // 2. 3.x INI migrated into PlasmaZones' own config directory (NOT neutral-facet-test/).
        const QString migratedConfigPath = configRoot + QStringLiteral("/phosphor-works/plasmazones/config.json");
        const QString neutralConfigPath =
            configRoot + QStringLiteral("/phosphor-works/") + QString(kNeutralAppDir) + QStringLiteral("/config.json");
        QVERIFY2(QFile::exists(migratedConfigPath), qPrintable(migratedConfigPath));
        QVERIFY(!QFile::exists(neutralConfigPath));
        QVERIFY(QFile::exists(iniPath + QStringLiteral(".bak")));

        const QJsonObject migrated = readJsonObject(migratedConfigPath);
        QCOMPARE(migrated.value(ConfigKeys::versionKey()).toInt(), ConfigSchemaVersion);

        // Migrated exclusion rules and quick layouts live beside PlasmaZones' config.json.
        const QString migratedRulesPath = configRoot + QStringLiteral("/phosphor-works/plasmazones/rules.json");
        QVERIFY(QFile::exists(migratedRulesPath));
        const QJsonArray rules = readJsonObject(migratedRulesPath).value(QLatin1String("rules")).toArray();
        QVERIFY(!rules.isEmpty());

        const QString migratedQuickLayoutsPath =
            configRoot + QStringLiteral("/phosphor-works/plasmazones/quicklayouts.json");
        QVERIFY(QFile::exists(migratedQuickLayoutsPath));
        const QJsonObject quickLayouts = readJsonObject(migratedQuickLayoutsPath);
        QVERIFY(!quickLayouts.isEmpty());

        // 3. PlacementSettingsHost was installed by prepare() before placement loaded.
        QVERIFY(PhosphorEngineRuntime::hasPlacementSettingsHost());
        const PhosphorEngineRuntime::PlacementSettingsHost& placementHost =
            PhosphorEngineRuntime::placementSettingsHost();
        QVERIFY(placementHost.createMoveLattice != nullptr);
        QCOMPARE(placementHost.layoutImportSources.size(), 1);
        QCOMPARE(placementHost.layoutImportSources.constFirst().id, QStringLiteral("kzones"));
        QVERIFY(placementHost.settingsCreated != nullptr);

        // 4. Header control, stopped-daemon notice, aliases, shortcuts and release notes
        //    are all active immediately after start() without loading placement or plasmazones pages.
        QCOMPARE(modules.headerControls(QStringLiteral("plasmazones")).size(), 1);
        QVERIFY(!modules.notices(QStringLiteral("plasmazones")).isEmpty());
        QCOMPARE(modules.resolvePageAlias(QStringLiteral("general")), QStringLiteral("placement:general"));
        const auto shortcuts = modules.shortcutReferences();
        QCOMPARE(shortcuts.size(), 3);
        QCOMPARE(shortcuts.at(1).key, QStringLiteral("Meta+Shift+E"));
        QVERIFY(modules.releaseNotes(QStringLiteral("plasmazones")).has_value());

        // 5. Navigate via legacy 3.x alias "general" -> loads `placement` via HostDirectory
        //    and reads the migrated non-default 3.x values from plasmazones/config.json!
        app.setCurrentPageId(modules.resolvePageAlias(QStringLiteral("general")));
        QCOMPARE(app.currentPageId(), QStringLiteral("placement:general"));
        QCOMPARE(modules.state(QStringLiteral("placement")), PhosphorControl::ModuleHost::ModuleState::Loaded);

        namespace HC = PhosphorPlacementControlCore::HostCapability;
        const auto* controlSession = PhosphorPlacementControlCore::PlacementControlSession::forApplication(&app);
        QVERIFY(controlSession != nullptr);
        QCOMPARE(controlSession->hostId(), QStringLiteral("plasmazones"));
        QCOMPARE(controlSession->capabilities(),
                 (QStringList{QString(HC::DynamicWorkspaces), QString(HC::KWinEffects), QString(HC::VirtualScreens)}));
        QVERIFY(controlSession->hasCapability(HC::DynamicWorkspaces));
        QVERIFY(controlSession->hasCapability(HC::KWinEffects));
        QVERIFY(controlSession->hasCapability(HC::VirtualScreens));
        QVERIFY(!controlSession->hasCapability(HC::ExternalWindowDecorations));
        QVERIFY(!controlSession->hasCapability(HC::CompositorOutputs));
        QVERIFY(controlSession->supportsDynamicWorkspaces());
        QVERIFY(controlSession->appliesWindowAppearance());

        PhosphorControl::PageController* generalController =
            app.registry()->controller(QStringLiteral("placement:general"));
        QVERIFY(generalController != nullptr);
        auto* values = generalController->property("values").value<QQmlPropertyMap*>();
        QVERIFY(values != nullptr);
        // The seeded v1 INI set MinimumWindowWidth=345 and OsdStyle=0 (showOsd=false).
        QCOMPARE(values->value(QStringLiteral("minimumWindowWidth")).toInt(), 345);
        QCOMPARE(values->value(QStringLiteral("showOsd")).toBool(), false);

        // Verify the neutral process directory name is still untouched after placement loaded.
        QCOMPARE(PhosphorPaths::appDirectoryName(), QString(kNeutralAppDir));
    }

    /// In a neutral host process, prepare() adopts 3.x <XDG_CONFIG_HOME>/plasmazones/
    /// and <XDG_DATA_HOME>/plasmazones/ into phosphor-works/ without touching
    /// the host process's directory name.
    void neutralHost_adopts3xConfigAndDataDirs()
    {
        const QString pluginDir = stagedPluginsDir();
        QVERIFY(!pluginDir.isEmpty());

        IsolatedConfigGuard guard;
        QTemporaryDir xdgDir;
        QVERIFY(xdgDir.isValid());
        const ScopedEnvVar dataHomeEnv("XDG_DATA_HOME", xdgDir.filePath(QStringLiteral("data")).toLocal8Bit());
        const ScopedEnvVar stateEnv("XDG_STATE_HOME", xdgDir.filePath(QStringLiteral("state")).toLocal8Bit());
        const ScopedEnvVar socketEnv("PHOSPHOR_PLACEMENT_SOCKET",
                                     QByteArrayLiteral("/nonexistent/phosphor-placement-adopt-test.sock"));

        const QString configRoot = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
        const QString oldConfigDir = configRoot + QStringLiteral("/plasmazones");
        QVERIFY(QDir().mkpath(oldConfigDir));
        {
            QFile cfg(oldConfigDir + QStringLiteral("/config.json"));
            QVERIFY(cfg.open(QIODevice::WriteOnly | QIODevice::Truncate));
            cfg.write(R"({"_version":12,"Exclusions":{"MinimumWindowWidth":412}})");
        }

        const QString oldLayoutsDir = xdgDir.filePath(QStringLiteral("data/plasmazones/layouts"));
        QVERIFY(QDir().mkpath(oldLayoutsDir));
        {
            QFile layout(oldLayoutsDir + QStringLiteral("/legacy-test.json"));
            QVERIFY(layout.open(QIODevice::WriteOnly | QIODevice::Truncate));
            layout.write(R"({"name":"Legacy"})");
        }

        PhosphorControl::ApplicationController app;
        PhosphorControl::ModuleHost modules(&app);
        modules.setSearchPaths({{pluginDir, PhosphorRegistry::PluginOrigin::Development}});
        modules.setSentinelPath(xdgDir.filePath(QStringLiteral("control-loading")));
        modules.setLiveReload(false);
        modules.setLocale(QLocale::c());
        modules.start();

        QCOMPARE(PhosphorPaths::appDirectoryName(), QString(kNeutralAppDir));
        QVERIFY(modules.isPrepared(QStringLiteral("plasmazones")));

        const QString adoptedConfig = configRoot + QStringLiteral("/phosphor-works/plasmazones/config.json");
        const QString neutralConfig =
            configRoot + QStringLiteral("/phosphor-works/") + QString(kNeutralAppDir) + QStringLiteral("/config.json");
        QVERIFY2(QFile::exists(adoptedConfig), qPrintable(adoptedConfig));
        QVERIFY(!QFile::exists(neutralConfig));
        const QJsonObject adopted = readJsonObject(adoptedConfig);
        QCOMPARE(adopted.value(ConfigKeys::versionKey()).toInt(), ConfigSchemaVersion);
        QCOMPARE(
            adopted.value(QLatin1String("Exclusions")).toObject().value(QLatin1String("MinimumWindowWidth")).toInt(),
            412);

        const QString adoptedLayout = xdgDir.filePath(QStringLiteral("data/phosphor-works/layouts/legacy-test.json"));
        QVERIFY2(QFile::exists(adoptedLayout), qPrintable(adoptedLayout));
    }

    /// In a neutral host process, prepare() configures LeaveInPlace so an
    /// unparseable config.json stays on disk with no .corrupt.bak quarantine copy.
    void neutralHost_leavesCorruptConfigInPlace()
    {
        const QString pluginDir = stagedPluginsDir();
        QVERIFY(!pluginDir.isEmpty());

        IsolatedConfigGuard guard;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const ScopedEnvVar stateEnv("XDG_STATE_HOME", dir.filePath(QStringLiteral("state")).toLocal8Bit());
        const ScopedEnvVar socketEnv("PHOSPHOR_PLACEMENT_SOCKET",
                                     QByteArrayLiteral("/nonexistent/phosphor-placement-corrupt-test.sock"));

        const QString configPath = plasmaZonesConfigFilePath();
        QVERIFY(QDir().mkpath(QFileInfo(configPath).absolutePath()));
        const QByteArray corruptBytes = QByteArrayLiteral("{ corrupt json");
        {
            QFile cfg(configPath);
            QVERIFY(cfg.open(QIODevice::WriteOnly | QIODevice::Truncate));
            cfg.write(corruptBytes);
        }

        PhosphorControl::ApplicationController app;
        PhosphorControl::ModuleHost modules(&app);
        modules.setSearchPaths({{pluginDir, PhosphorRegistry::PluginOrigin::Development}});
        modules.setSentinelPath(dir.filePath(QStringLiteral("control-loading")));
        modules.setLiveReload(false);
        modules.setLocale(QLocale::c());
        modules.start();

        QCOMPARE(PhosphorPaths::appDirectoryName(), QString(kNeutralAppDir));
        QVERIFY(modules.isPrepared(QStringLiteral("plasmazones")));
        QVERIFY(QFile::exists(configPath));
        QVERIFY(ConfigMigration::quarantineCopies(configPath).isEmpty());
        QFile cfg(configPath);
        QVERIFY(cfg.open(QIODevice::ReadOnly));
        QCOMPARE(cfg.readAll(), corruptBytes);
    }

    /// In a neutral host process, when 3.x INI migration fails (unreadable
    /// plasmazonesrc), ConfigMigrationHost::configFilePath resolves to
    /// plasmaZonesConfigFilePath() so placement detects conversionIsDue and
    /// refuses to write a fresh config.json that would hide the unconverted file.
    void neutralHost_failedMigrationBlocksConfigCreation()
    {
        if (::geteuid() == 0) {
            QSKIP("Running as root ignores 0000 file permissions");
        }
        const QString pluginDir = stagedPluginsDir();
        QVERIFY(!pluginDir.isEmpty());

        IsolatedConfigGuard guard;
        QTemporaryDir xdgData;
        QVERIFY(xdgData.isValid());
        const QString hostsDir = xdgData.filePath(QStringLiteral("phosphor-works/placement-hosts"));
        QVERIFY(QDir().mkpath(hostsDir));
        QVERIFY(QFile::copy(QStringLiteral(P_SOURCE_DIR "/plasmazones/data/placement-hosts/plasmazones.json"),
                            hostsDir + QStringLiteral("/plasmazones.json")));

        const ScopedEnvVar dataDirsEnv("XDG_DATA_DIRS", xdgData.path().toLocal8Bit());
        const ScopedEnvVar stateEnv("XDG_STATE_HOME", xdgData.filePath(QStringLiteral("state")).toLocal8Bit());
        const ScopedEnvVar desktopEnv("XDG_CURRENT_DESKTOP", QByteArrayLiteral("KDE"));
        const ScopedEnvVar socketEnv("PHOSPHOR_PLACEMENT_SOCKET",
                                     QByteArrayLiteral("/nonexistent/phosphor-placement-failed-mig-test.sock"));

        const QString configRoot = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
        const QString iniPath = configRoot + QStringLiteral("/plasmazonesrc");
        {
            QFile iniFile(iniPath);
            QVERIFY(iniFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
            iniFile.write("[Exclusions]\nMinimumWindowWidth=345\n");
        }
        const QByteArray encodedIni = QFile::encodeName(iniPath);
        QCOMPARE(::chmod(encodedIni.constData(), 0), 0);
        auto restorePerms = qScopeGuard([encodedIni] {
            ::chmod(encodedIni.constData(), 0600);
        });

        PhosphorControl::ApplicationController app;
        PhosphorControl::ModuleHost modules(&app);
        modules.setSearchPaths({{pluginDir, PhosphorRegistry::PluginOrigin::Development}});
        modules.setSentinelPath(xdgData.filePath(QStringLiteral("control-loading")));
        modules.setLiveReload(false);
        modules.setLocale(QLocale::c());
        modules.setPrimaryModule(QStringLiteral("placement"));
        modules.start();

        const QString pzConfigPath = plasmaZonesConfigFilePath();
        QCOMPARE(PhosphorPaths::appDirectoryName(), QString(kNeutralAppDir));
        QVERIFY(modules.isPrepared(QStringLiteral("plasmazones")));
        QCOMPARE(PhosphorEngineRuntime::configMigrationHostConfigFilePath(), pzConfigPath);
        QVERIFY(PhosphorEngineRuntime::isMigrationHostConfigPath(pzConfigPath));
        QVERIFY(!QFile::exists(pzConfigPath));

        // Load placement via HostDirectory and stage a change on placement:general.
        app.setCurrentPageId(modules.resolvePageAlias(QStringLiteral("general")));
        QCOMPARE(app.currentPageId(), QStringLiteral("placement:general"));
        QCOMPARE(modules.state(QStringLiteral("placement")), PhosphorControl::ModuleHost::ModuleState::Loaded);

        // Placement must see conversionIsDue for PlasmaZones' config path and
        // refuse to save a fresh config.json over the unconverted 3.x INI.
        PhosphorControl::PageController* generalController =
            app.registry()->controller(QStringLiteral("placement:general"));
        QVERIFY(generalController != nullptr);
        auto* values = generalController->property("values").value<QQmlPropertyMap*>();
        QVERIFY(values != nullptr);
        const bool wasShowOsd = values->value(QStringLiteral("showOsd")).toBool();
        values->setProperty("showOsd", !wasShowOsd);
        QVERIFY(app.isDirty());
        QSignalSpy applySpy(&app, &PhosphorControl::ApplicationController::applyAllComplete);
        app.applyAllAsync();
        QTRY_COMPARE(applySpy.count(), 1);
        QCOMPARE(applySpy.constFirst().at(0).toBool(), false);
        QVERIFY(app.isDirty());
        QVERIFY2(!QFile::exists(pzConfigPath),
                 "applyAllAsync() must not create config.json while 3.x INI awaits conversion");
        QVERIFY(QFile::exists(iniPath));
    }

    /// All 76 legacy 3.x placement page ids and every PlasmaZones extension and
    /// anchor resolve through ModuleHost::resolvePageAlias(). `about` stays as
    /// it is, because the host has the page About.
    void pageAliases_coverEveryOldPageAndExtensionAnchor()
    {
        const QString pluginDir = stagedPluginsDir();
        QVERIFY(!pluginDir.isEmpty());

        IsolatedConfigGuard guard;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const ScopedEnvVar socketEnv("PHOSPHOR_PLACEMENT_SOCKET",
                                     QByteArrayLiteral("/nonexistent/phosphor-placement-aliases-test.sock"));

        PhosphorControl::ApplicationController app;
        PhosphorControl::ModuleHost modules(&app);
        modules.setSearchPaths({{pluginDir, PhosphorRegistry::PluginOrigin::Development}});
        modules.setSentinelPath(dir.filePath(QStringLiteral("control-loading")));
        modules.setLiveReload(false);
        modules.setLocale(QLocale::c());
        modules.start();
        QVERIFY(modules.isPrepared(QStringLiteral("plasmazones")));

        // Verify exact table cases.
        QCOMPARE(modules.resolvePageAlias(QString()), QString());
        QCOMPARE(modules.resolvePageAlias(QStringLiteral("general")), QStringLiteral("placement:general"));
        QCOMPARE(modules.resolvePageAlias(QStringLiteral("snapping-layouts")),
                 QStringLiteral("placement:snapping-layouts"));
        QCOMPARE(modules.resolvePageAlias(QStringLiteral("tiling-behavior#gaps")),
                 QStringLiteral("placement:tiling-behavior#gaps"));
        QCOMPARE(modules.resolvePageAlias(QStringLiteral("overlays-shaders")),
                 QStringLiteral("placement:library#overlayPacks"));
        QCOMPARE(modules.resolvePageAlias(QStringLiteral("about")), QStringLiteral("about"));
        // The old places of the sections of this module, with and without the
        // name of the module in front.
        const QList<std::pair<QString, QString>> moved{
            {QStringLiteral("general#gpuDevice"), QStringLiteral("placement:compatibility#plasmazones:gpuDevice")},
            {QStringLiteral("general#rendering"), QStringLiteral("placement:compatibility#plasmazones:rendering")},
            {QStringLiteral("placement:general#plasmazones:gpuDevice"),
             QStringLiteral("placement:compatibility#plasmazones:gpuDevice")},
            {QStringLiteral("placement:general#plasmazones:rendering"),
             QStringLiteral("placement:compatibility#plasmazones:rendering")},
            {QStringLiteral("workspaces-behavior#workspacesKWinConsent"),
             QStringLiteral("placement:workspaces#plasmazones:workspacesKWinConsent")},
            {QStringLiteral("placement:workspaces-behavior#plasmazones:workspacesKWinConsent"),
             QStringLiteral("placement:workspaces#plasmazones:workspacesKWinConsent")},
            {QStringLiteral("workspaces-behavior#workspacesRebindKWinShortcuts"),
             QStringLiteral("placement:workspaces#plasmazones:workspacesRebindKWinShortcuts")},
            {QStringLiteral("placement:workspaces-behavior#plasmazones:workspacesRebindKWinShortcuts"),
             QStringLiteral("placement:workspaces#plasmazones:workspacesRebindKWinShortcuts")},
            {QStringLiteral("workspaces-behavior#workspacesSnapBackOsdHint"),
             QStringLiteral("placement:workspaces#workspacesSnapBackOsdHint")},
            {QStringLiteral("animations-windows#focusedMode"),
             QStringLiteral("placement:animations-transitions#plasmazones:focusedMode")},
            {QStringLiteral("animations-windows#animationFocusedMode"),
             QStringLiteral("placement:animations-transitions#plasmazones:animationFocusedMode")},
            // The pages that the page Library replaced.
            {QStringLiteral("animations-presets#springPresets"), QStringLiteral("placement:library#springs")},
            {QStringLiteral("animations-motionsets"), QStringLiteral("placement:library#sets")},
            {QStringLiteral("decorations-shaders"), QStringLiteral("placement:library#decorationPacks")},
            {QStringLiteral("placement:animations-windows#plasmazones:focusedMode"),
             QStringLiteral("placement:animations-transitions#plasmazones:focusedMode")},
            {QStringLiteral("placement:animations-windows#plasmazones:animationFocusedMode"),
             QStringLiteral("placement:animations-transitions#plasmazones:animationFocusedMode")},
        };
        for (const auto& [address, target] : moved) {
            QCOMPARE(modules.resolvePageAlias(address), target);
        }
        QCOMPARE(modules.resolvePageAlias(QStringLiteral("general#")), QStringLiteral("placement:general"));
        QCOMPARE(modules.resolvePageAlias(QStringLiteral("@category/system")), QStringLiteral("@category/system"));
        QCOMPARE(modules.resolvePageAlias(QStringLiteral("nowhere#x")), QStringLiteral("nowhere#x"));

        // Each of the 76 recorded 3.x placement pages opens a page of
        // placement-module.json.
        const QStringList lines =
            readSource("settings/tests/data/old-placement-pages.txt").split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        QStringList pages;
        for (const QString& line : lines) {
            if (!line.startsWith(QLatin1Char('#'))) {
                pages.append(line);
            }
        }
        QCOMPARE(pages.size(), 76);

        QFile moduleFile(QStringLiteral(P_PLACEMENT_MODULE_JSON));
        QVERIFY2(moduleFile.open(QIODevice::ReadOnly), qPrintable(moduleFile.fileName()));
        QSet<QString> modulePages;
        for (const QJsonValue& value :
             QJsonDocument::fromJson(moduleFile.readAll()).object().value(QLatin1String("Pages")).toArray()) {
            modulePages.insert(value.toObject().value(QLatin1String("Id")).toString());
        }
        for (const QString& page : pages) {
            const QString target = modules.resolvePageAlias(page);
            QVERIFY2(target.startsWith(QLatin1String("placement:")), qPrintable(page + QStringLiteral(": ") + target));
            const QString targetPage = target.section(QLatin1Char(':'), 1).section(QLatin1Char('#'), 0, 0);
            QVERIFY2(modulePages.contains(targetPage), qPrintable(page + QStringLiteral(": ") + target));
        }

        // Each section of plasmazones-module.json has its page and its slot.
        QStringList refused;
        for (const PhosphorControl::ModuleHost::RefusedExtension& extension : modules.refusedExtensions()) {
            refused.append(extension.id + QStringLiteral(": ") + extension.reason);
        }
        QVERIFY2(refused.isEmpty(), qPrintable(refused.join(QLatin1Char('\n'))));
        const auto metadata = modules.metadata(QStringLiteral("plasmazones"));
        QVERIFY(metadata.has_value());
        QVERIFY(!metadata->extensions.isEmpty());
        for (const PhosphorControl::ModuleExtensionMetadata& extension : metadata->extensions) {
            QVERIFY2(modules.extensionsOn(extension.target).contains(QStringLiteral("plasmazones:") + extension.id),
                     qPrintable(extension.id));
        }
    }

    /// ShortcutReference registered by PlasmaZonesModule::prepare() reads saved
    /// chords from PlasmaZones' config.json, refreshes through ModuleHost
    /// without writing to disk, preserves cleared chords, and keeps last known
    /// chords when config.json does not parse.
    void shortcutReferences_readsSavedChordsAndRefreshesWithoutWriting()
    {
        const QString pluginDir = stagedPluginsDir();
        QVERIFY(!pluginDir.isEmpty());

        IsolatedConfigGuard guard;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const ScopedEnvVar socketEnv("PHOSPHOR_PLACEMENT_SOCKET",
                                     QByteArrayLiteral("/nonexistent/phosphor-placement-shortcuts-test.sock"));

        const QString configPath = plasmaZonesConfigFilePath();
        QVERIFY(QDir().mkpath(QFileInfo(configPath).absolutePath()));

        PhosphorControl::ApplicationController app;
        PhosphorControl::ModuleHost modules(&app);
        modules.setSearchPaths({{pluginDir, PhosphorRegistry::PluginOrigin::Development}});
        modules.setSentinelPath(dir.filePath(QStringLiteral("control-loading")));
        modules.setLiveReload(false);
        modules.setLocale(QLocale::c());
        modules.start();
        QVERIFY(modules.isPrepared(QStringLiteral("plasmazones")));

        const auto initial = modules.shortcutReferences();
        QCOMPARE(initial.size(), 3);
        QCOMPARE(initial.at(0).key, ConfigDefaults::openSettingsShortcut());
        QCOMPARE(initial.at(1).key, ConfigDefaults::openEditorShortcut());
        QCOMPARE(initial.at(2).key, ConfigDefaults::toggleCheatsheetShortcut());

        // Save two shortcuts and stage a third without syncing.
        PhosphorConfig::JsonBackend shared(configPath);
        {
            const std::unique_ptr<PhosphorConfig::IGroup> group = shared.group(ConfigKeys::shortcutsGlobalGroup());
            group->writeString(ConfigKeys::openSettingsKey(), QStringLiteral("Meta+F1"));
            group->writeString(ConfigKeys::openEditorKey(), QStringLiteral("Meta+F2"));
        }
        shared.sync();
        {
            const std::unique_ptr<PhosphorConfig::IGroup> group = shared.group(ConfigKeys::shortcutsGlobalGroup());
            group->writeString(ConfigKeys::openEditorKey(), QStringLiteral("Meta+F3"));
        }

        QFile file(configPath);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray savedBytes = file.readAll();
        file.close();

        QSignalSpy changedSpy(&modules, &PhosphorControl::ModuleHost::shortcutReferencesChanged);
        modules.refreshShortcutReferences();
        QCOMPARE(changedSpy.count(), 1);
        const auto refreshed = modules.shortcutReferences();
        QCOMPARE(refreshed.at(0).key, QStringLiteral("Meta+F1"));
        QCOMPARE(refreshed.at(1).key, QStringLiteral("Meta+F2"));
        QCOMPARE(refreshed.at(2).key, ConfigDefaults::toggleCheatsheetShortcut());

        // Refreshing does not modify the file on disk.
        modules.refreshShortcutReferences();
        QCOMPARE(changedSpy.count(), 1);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), savedBytes);
        file.close();

        // User-cleared shortcut reads as empty (shown as Unassigned in overlay).
        shared.reparseConfiguration();
        {
            const std::unique_ptr<PhosphorConfig::IGroup> group = shared.group(ConfigKeys::shortcutsGlobalGroup());
            group->writeString(ConfigKeys::openSettingsKey(), QString());
        }
        shared.sync();
        modules.refreshShortcutReferences();
        QCOMPARE(changedSpy.count(), 2);
        QCOMPARE(modules.shortcutReferences().at(0).key, QString());

        // Corrupt JSON keeps the last known chords.
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write("{ not json");
        file.close();
        modules.refreshShortcutReferences();
        QCOMPARE(changedSpy.count(), 2);
        QCOMPARE(modules.shortcutReferences().at(0).key, QString());
        QCOMPARE(modules.shortcutReferences().at(1).key, QStringLiteral("Meta+F2"));
    }

    /// PlasmaZonesModule::prepare() seeds legacy QSettings release-notes state
    /// once and registers embedded release notes consumed by ModuleReleaseNotes
    /// and WhatsNew.
    void releaseNotes_migratesLegacyQSettingsAndTracksSeenState()
    {
        const QString pluginDir = stagedPluginsDir();
        QVERIFY(!pluginDir.isEmpty());

        IsolatedConfigGuard guard;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const ScopedEnvVar stateEnv("XDG_STATE_HOME", dir.filePath(QStringLiteral("state")).toLocal8Bit());
        const ScopedEnvVar socketEnv("PHOSPHOR_PLACEMENT_SOCKET",
                                     QByteArrayLiteral("/nonexistent/phosphor-placement-whatsnew-prep-test.sock"));

        QSettings legacySettings(QStringLiteral("phosphor-works"), QStringLiteral("plasmazones-settings"));
        legacySettings.clear();
        legacySettings.setValue(ConfigDefaults::settingsAppLastSeenWhatsNewVersionKey(), QStringLiteral("3.6.3"));
        legacySettings.sync();

        PhosphorControl::ApplicationController app;
        PhosphorControl::ModuleHost modules(&app);
        modules.setSearchPaths({{pluginDir, PhosphorRegistry::PluginOrigin::Development}});
        modules.setSentinelPath(dir.filePath(QStringLiteral("control-loading")));
        modules.setLiveReload(false);
        modules.setLocale(QLocale::c());
        modules.start();
        QVERIFY(modules.isPrepared(QStringLiteral("plasmazones")));

        const QString stateFile =
            PhosphorPaths::appStateDirFor(QString(AppDirectoryName)) + QStringLiteral("/whatsnew.json");
        QVERIFY2(QFile::exists(stateFile), qPrintable(stateFile));

        PhosphorControl::ModuleReleaseNotes releaseNotes(&modules);
        QVERIFY(!releaseNotes.failed());
        QVERIFY(releaseNotes.hasUnseen());
        QVERIFY(releaseNotes.isModuleUnseen(QStringLiteral("plasmazones")));

        QSignalSpy unseenSpy(&releaseNotes, &PhosphorControl::ModuleReleaseNotes::unseenChanged);
        releaseNotes.prepareForOpen();
        QCOMPARE(unseenSpy.count(), 1);
        QVERIFY(!releaseNotes.hasUnseen());
        QVERIFY(!releaseNotes.isModuleUnseen(QStringLiteral("plasmazones")));
        // Open snapshot preserves unseen markers for the dialog.
        QVERIFY(!releaseNotes.releases().isEmpty());
        QVERIFY(releaseNotes.releases().constFirst().toMap().value(QStringLiteral("unseen")).toBool());

        QCOMPARE(releaseNotes.issueUrl(QStringLiteral("163"), QStringLiteral("PlasmaZones")),
                 QUrl(QStringLiteral("https://github.com/phosphorworks/PlasmaZones/issues/163")));
        QVERIFY(!releaseNotes.issueUrl(QStringLiteral("../163"), QStringLiteral("PlasmaZones")).isValid());
        legacySettings.clear();
        legacySettings.sync();
    }

    /// DaemonHeaderControl.qml registered by prepare() compiles and instantiates
    /// cleanly with its injected DaemonController and zero QML warnings.
    void daemonHeaderControl_loadsInQmlWithZeroWarnings()
    {
        const QString pluginDir = stagedPluginsDir();
        QVERIFY(!pluginDir.isEmpty());

        IsolatedConfigGuard guard;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const ScopedEnvVar socketEnv("PHOSPHOR_PLACEMENT_SOCKET",
                                     QByteArrayLiteral("/nonexistent/phosphor-placement-header-test.sock"));

        PhosphorControl::ApplicationController app;
        PhosphorControl::ModuleHost modules(&app);
        modules.setSearchPaths({{pluginDir, PhosphorRegistry::PluginOrigin::Development}});
        modules.setSentinelPath(dir.filePath(QStringLiteral("control-loading")));
        modules.setLiveReload(false);
        modules.setLocale(QLocale::c());
        modules.start();

        const auto controls = modules.headerControls(QStringLiteral("plasmazones"));
        QCOMPARE(controls.size(), 1);
        QVERIFY(controls.constFirst().qmlSource.isValid());
        QVERIFY(controls.constFirst().object != nullptr);

        QList<QQmlError> warnings;
        QQmlEngine engine;
        engine.addImportPath(QStringLiteral(P_QML_IMPORT_DIR));
        QObject::connect(&engine, &QQmlEngine::warnings, &engine, [&warnings](const QList<QQmlError>& list) {
            warnings.append(list);
        });

        QQmlComponent component(&engine, controls.constFirst().qmlSource);
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        std::unique_ptr<QObject> item(component.createWithInitialProperties(
            {{QStringLiteral("headerObject"), QVariant::fromValue<QObject*>(controls.constFirst().object)}}));
        QVERIFY(item != nullptr);
        auto* quickItem = qobject_cast<QQuickItem*>(item.get());
        QVERIFY(quickItem != nullptr);
        QVERIFY(quickItem->implicitWidth() > 0.0);
        QVERIFY(quickItem->implicitHeight() > 0.0);
        item.reset();
        QVERIFY2(warnings.isEmpty(), warnings.isEmpty() ? "" : qPrintable(warnings.constFirst().toString()));
    }

    /// When HostDirectory("placement") resolves a foreign host ("phosphor") via
    /// XDG_CURRENT_DESKTOP, PlasmaZonesModule::prepare() leaves a pre-installed
    /// foreign PlacementSettingsHost untouched. Runs in a fresh child process
    /// so the singleton plugin starts with m_placementHostInstalled == false.
    void foreignHost_desktopMatch_leavesForeignPlacementSettingsHostUntouched()
    {
        runIsolatedChildCase(QStringLiteral("desktop"));
    }

    /// When a running foreign host ("phosphor") serves the placement socket and
    /// its HostDirectory record matches via SO_PEERCRED, PlasmaZonesModule::prepare()
    /// leaves the foreign PlacementSettingsHost untouched even on KDE desktop.
    void foreignHost_runningSocket_leavesForeignPlacementSettingsHostUntouched()
    {
        runIsolatedChildCase(QStringLiteral("running"));
    }

    /// When plasmazones.json is present on an unmatched desktop (GNOME),
    /// PlasmaZonesModule::prepare() fails closed (hasPlacementSettingsHost()
    /// stays false) and placement omits all pages cleanly.
    void unmatchedDesktop_skipsHostInstallAndOmitsPlacementPages()
    {
        // Loading `placement` when it omits all pages causes phosphor-control's
        // ModuleHost to log expected `skipping extension plasmazones:...`
        // warnings. Clear QT_FATAL_WARNINGS for the child and enforce strict
        // warning filtering inside executeIsolatedChildCase() instead.
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.remove(QStringLiteral("QT_FATAL_WARNINGS"));
        runIsolatedChildCase(QStringLiteral("unmatched"), env);
    }

    /// PlasmaZonesModule::prepare() loads the control-module-plasmazones
    /// translation catalog from XDG_DATA_DIRS so runtime strings translate in
    /// standalone Facet.
    void prepare_loadsControlModuleTranslations()
    {
        if (!QFile::exists(QStringLiteral(P_QM_DIR "/control-module-plasmazones_de.qm"))) {
            QSKIP("control-module-plasmazones_de.qm not built");
        }
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.remove(QStringLiteral("LC_ALL"));
        env.remove(QStringLiteral("LC_CTYPE"));
        env.remove(QStringLiteral("LC_MESSAGES"));
        env.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
        env.insert(QStringLiteral("LANGUAGE"), QStringLiteral("de"));
        runIsolatedChildCase(QStringLiteral("translations"), env);
    }

private:
    static void runIsolatedChildCase(const QString& mode,
                                     QProcessEnvironment env = QProcessEnvironment::systemEnvironment())
    {
        QProcess child;
        env.insert(QString::fromLatin1(kForeignHostChildCaseEnv), mode);
        env.insert(QStringLiteral("QT_FORCE_STDERR_LOGGING"), QStringLiteral("1"));
        child.setProcessEnvironment(env);
        child.setProcessChannelMode(QProcess::MergedChannels);
        child.start(QCoreApplication::applicationFilePath(), {});
        QVERIFY2(child.waitForStarted(10000), qPrintable(child.errorString()));
        QVERIFY2(child.waitForFinished(30000), qPrintable(QString::fromUtf8(child.readAll())));
        const QByteArray output = child.readAll();
        QVERIFY2(child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0, output.constData());
    }
};

namespace {

int executeIsolatedChildCase(const QString& mode)
{
    PhosphorPaths::setAppDirectoryName(QString(kNeutralAppDir));
    ConfigMigration::resetMigrationGuardForTesting();
    const QString pluginDir = stagedPluginsDir();
    if (pluginDir.isEmpty()) {
        std::fprintf(stderr, "Failed to stage plugins.\n");
        return 1;
    }

    QTemporaryDir xdgDir;
    QTemporaryDir socketDir;
    if (!xdgDir.isValid() || !socketDir.isValid()) {
        std::fprintf(stderr, "Failed to create temporary directories.\n");
        return 1;
    }

    const QString configDir = xdgDir.filePath(QStringLiteral("config"));
    const QString dataDir = xdgDir.filePath(QStringLiteral("data"));
    const QString stateDir = xdgDir.filePath(QStringLiteral("state"));
    const QString hostsDir = dataDir + QStringLiteral("/phosphor-works/placement-hosts");
    if (!QDir().mkpath(configDir) || !QDir().mkpath(hostsDir) || !QDir().mkpath(stateDir)) {
        std::fprintf(stderr, "Failed to create isolated XDG directories.\n");
        return 1;
    }

    const QString socketPath = mode == QLatin1String("running")
        ? socketDir.filePath(QStringLiteral("p.sock"))
        : QStringLiteral("/nonexistent/phosphor-placement-isolated-child-test.sock");

    const ScopedEnvVar configHomeEnv("XDG_CONFIG_HOME", configDir.toLocal8Bit());
    const ScopedEnvVar dataHomeEnv("XDG_DATA_HOME", dataDir.toLocal8Bit());
    const ScopedEnvVar dataDirsEnv("XDG_DATA_DIRS", dataDir.toLocal8Bit());
    const ScopedEnvVar stateEnv("XDG_STATE_HOME", stateDir.toLocal8Bit());
    const ScopedEnvVar socketEnv("PHOSPHOR_PLACEMENT_SOCKET", socketPath.toLocal8Bit());

    if (mode == QLatin1String("translations")) {
        const QString translationsDir = dataDir + QStringLiteral("/phosphor-works/plasmazones/translations");
        if (!QDir().mkpath(translationsDir)) {
            std::fprintf(stderr, "Failed to create translations directory.\n");
            return 1;
        }
        if (!QFile::copy(QStringLiteral(P_QM_DIR "/control-module-plasmazones_de.qm"),
                         translationsDir + QStringLiteral("/control-module-plasmazones_de.qm"))) {
            std::fprintf(stderr, "Failed to stage control-module-plasmazones_de.qm.\n");
            return 1;
        }
        const ScopedEnvVar desktopEnv("XDG_CURRENT_DESKTOP", QByteArrayLiteral("KDE"));
        PhosphorControl::ApplicationController app;
        PhosphorControl::ModuleHost modules(&app);
        modules.setSearchPaths({{pluginDir, PhosphorRegistry::PluginOrigin::Development}});
        modules.setSentinelPath(xdgDir.filePath(QStringLiteral("control-loading")));
        modules.setLiveReload(false);
        modules.setLocale(QLocale(QStringLiteral("de")));
        modules.start();

        if (!modules.isPrepared(QStringLiteral("plasmazones"))) {
            std::fprintf(stderr, "Expected plasmazones module to be prepared.\n");
            return 1;
        }
        const QString translated =
            QCoreApplication::translate("plasmazones", "Stop the daemon to change rendering settings.");
        const QString expected = QStringLiteral("Halten Sie den Dienst an, um die Rendering-Einstellungen zu ändern.");
        if (translated != expected) {
            std::fprintf(stderr, "Expected translated string '%s', got '%s'.\n", qPrintable(expected),
                         qPrintable(translated));
            return 1;
        }
        return 0;
    }

    if (!QFile::copy(QStringLiteral(P_SOURCE_DIR "/plasmazones/data/placement-hosts/plasmazones.json"),
                     hostsDir + QStringLiteral("/plasmazones.json"))) {
        std::fprintf(stderr, "Failed to copy plasmazones.json descriptor.\n");
        return 1;
    }

    if (mode == QLatin1String("unmatched")) {
        const ScopedEnvVar desktopEnv("XDG_CURRENT_DESKTOP", QByteArrayLiteral("GNOME"));

        static QtMessageHandler s_prevHandler = nullptr;
        static bool s_allowSkippedExtensions = false;
        static int s_unexpectedWarnings = 0;
        s_allowSkippedExtensions = false;
        s_unexpectedWarnings = 0;
        s_prevHandler = qInstallMessageHandler([](QtMsgType type, const QMessageLogContext& ctx, const QString& msg) {
            if (s_allowSkippedExtensions && type == QtWarningMsg
                && msg.contains(QLatin1String("ModuleHost: skipping extension plasmazones:"))
                && msg.contains(QLatin1String("since its module omits it"))) {
                return;
            }
            if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg) {
                ++s_unexpectedWarnings;
                std::fprintf(stderr, "Unexpected Qt warning/error: %s\n", qPrintable(msg));
            }
            if (s_prevHandler) {
                s_prevHandler(type, ctx, msg);
            }
        });
        const auto restoreHandler = qScopeGuard([] {
            qInstallMessageHandler(s_prevHandler);
            s_prevHandler = nullptr;
        });

        PhosphorControl::ApplicationController app;
        PhosphorControl::ModuleHost modules(&app);
        modules.setSearchPaths({{pluginDir, PhosphorRegistry::PluginOrigin::Development}});
        modules.setSentinelPath(xdgDir.filePath(QStringLiteral("control-loading")));
        modules.setLiveReload(false);
        modules.setLocale(QLocale::c());
        modules.setPrimaryModule(QStringLiteral("placement"));
        modules.start();

        if (!modules.isPrepared(QStringLiteral("plasmazones"))) {
            std::fprintf(stderr, "Expected plasmazones module to be prepared.\n");
            return 1;
        }
        if (s_unexpectedWarnings != 0) {
            std::fprintf(stderr, "Unexpected Qt warning(s) during prepare() on unmatched desktop.\n");
            return 1;
        }
        if (PhosphorEngineRuntime::hasPlacementSettingsHost()) {
            std::fprintf(stderr, "Expected hasPlacementSettingsHost() to remain false on unmatched desktop.\n");
            return 1;
        }

        s_allowSkippedExtensions = true;
        QString loadError;
        if (!modules.loadModule(QStringLiteral("placement"), &loadError)) {
            std::fprintf(stderr, "Expected placement module to load cleanly: %s.\n", qPrintable(loadError));
            return 1;
        }
        if (s_unexpectedWarnings != 0) {
            std::fprintf(stderr, "Unexpected Qt warning(s) while loading placement on unmatched desktop.\n");
            return 1;
        }
        if (!modules.boundPages(QStringLiteral("placement")).isEmpty()) {
            std::fprintf(stderr, "Expected placement module to omit all pages on unmatched desktop.\n");
            return 1;
        }
        return 0;
    }

    {
        QFile phosphorDesc(hostsDir + QStringLiteral("/phosphor.json"));
        if (!phosphorDesc.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            std::fprintf(stderr, "Failed to write phosphor.json descriptor.\n");
            return 1;
        }
        phosphorDesc.write(
            R"({"Id":"phosphor","Name":"Phosphor","SocketRole":"phosphor-placement","Backend":"json","ConfigPath":"$XDG_CONFIG_HOME/phosphor-works/phosphor/config.json","ConfigVersion":1,"Desktops":["Phosphor"]})");
    }

    const ScopedEnvVar desktopEnv("XDG_CURRENT_DESKTOP",
                                  mode == QLatin1String("running") ? QByteArrayLiteral("KDE")
                                                                   : QByteArrayLiteral("Phosphor"));

    PhosphorIpc::IpcRouter router;
    if (mode == QLatin1String("running")) {
        if (!router.start(socketPath)) {
            std::fprintf(stderr, "Failed to start mock placement IPC socket at %s.\n", qPrintable(socketPath));
            return 1;
        }
        PhosphorConfig::HostDirectory hosts(QStringLiteral("placement"));
        const QString phosphorConfig = xdgDir.filePath(QStringLiteral("phosphor-config.json"));
        if (!hosts.writeRecord(QStringLiteral("phosphor"), phosphorConfig, QCoreApplication::applicationPid())) {
            std::fprintf(stderr, "Failed to write phosphor host record.\n");
            return 1;
        }
    }
    const auto stopRouter = qScopeGuard([&router] {
        router.stop();
    });

    // Pre-install a foreign PlacementSettingsHost (matching Phosphor's settings
    // host: no window appearance, no dynamic workspaces, no move lattice, no
    // layout import sources).
    PhosphorEngineRuntime::PlacementSettingsHost foreignHost;
    foreignHost.appliesWindowAppearance = false;
    foreignHost.supportsDynamicWorkspaces = false;
    foreignHost.createMoveLattice = nullptr;
    foreignHost.layoutImportSources = {};
    PhosphorEngineRuntime::setPlacementSettingsHost(foreignHost);

    PhosphorControl::ApplicationController app;
    PhosphorControl::ModuleHost modules(&app);
    modules.setSearchPaths({{pluginDir, PhosphorRegistry::PluginOrigin::Development}});
    modules.setSentinelPath(xdgDir.filePath(QStringLiteral("control-loading")));
    modules.setLiveReload(false);
    modules.setLocale(QLocale::c());
    modules.start();

    if (!modules.isPrepared(QStringLiteral("plasmazones"))) {
        std::fprintf(stderr, "Expected plasmazones module to be prepared.\n");
        return 1;
    }
    if (!PhosphorEngineRuntime::hasPlacementSettingsHost()) {
        std::fprintf(stderr, "Expected foreign PlacementSettingsHost to remain installed.\n");
        return 1;
    }
    const PhosphorEngineRuntime::PlacementSettingsHost& current = PhosphorEngineRuntime::placementSettingsHost();
    if (current.appliesWindowAppearance || current.supportsDynamicWorkspaces || current.createMoveLattice != nullptr
        || !current.layoutImportSources.isEmpty() || current.settingsCreated) {
        std::fprintf(stderr, "PlasmaZonesModule::prepare() overwrote the foreign PlacementSettingsHost.\n");
        return 1;
    }
    // Live placement.status() IPC probing is covered in test_daemon_watcher_controller and
    // test_plasmazones_module_domains; here we verify that prepare() suppresses the stopped-daemon
    // notice when !plasmaZonesHostActive and keeps DaemonController not running.
    const auto headerControls = modules.headerControls(QStringLiteral("plasmazones"));
    if (headerControls.size() != 1 || headerControls.constFirst().object == nullptr
        || headerControls.constFirst().object->property("running").toBool()) {
        std::fprintf(stderr, "Expected DaemonController to report not running under a foreign placement host.\n");
        return 1;
    }
    const auto notices = modules.notices(QStringLiteral("plasmazones"));
    if (notices.size() != 1 || notices.constFirst() == nullptr || !notices.constFirst()->text().isEmpty()) {
        std::fprintf(stderr, "Expected PlasmaZones stopped-daemon notice to stay hidden under a foreign host.\n");
        return 1;
    }
    return 0;
}

} // namespace

int main(int argc, char* argv[])
{
    PhosphorPaths::applyQmlRuntimeFixes();
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QGuiApplication app(argc, argv);
    const QString isolatedCase = qEnvironmentVariable(kForeignHostChildCaseEnv);
    if (!isolatedCase.isEmpty()) {
        return executeIsolatedChildCase(isolatedCase);
    }
    TestPlasmaZonesModulePrepare tc;
    return QTest::qExec(&tc, argc, argv);
}

#include "test_plasmazones_module_prepare.moc"
