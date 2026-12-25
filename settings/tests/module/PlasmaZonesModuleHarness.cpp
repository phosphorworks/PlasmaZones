// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "PlasmaZonesModuleHarness.h"

#include "common/hostsettings.h"
#include "plasmazonesplacementhost.h"

#include <PhosphorControl/StagingDomain.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorRegistry/PluginCatalog.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSaveFile>
#include <QStringList>

#include <mutex>

#include <unistd.h>

#ifndef P_PLASMAZONES_MODULE_PLUGIN
#error "P_PLASMAZONES_MODULE_PLUGIN must be defined by tests/CMakeLists.txt"
#endif
#ifndef P_PLACEMENT_MODULE_PLUGIN
#error "P_PLACEMENT_MODULE_PLUGIN must be defined by tests/CMakeLists.txt"
#endif
#ifndef P_MODULE_STAGING_DIR
#error "P_MODULE_STAGING_DIR must be defined by tests/CMakeLists.txt"
#endif

namespace PlasmaZones::TestHelpers {

QString plasmaZonesModulePath()
{
    return QStringLiteral(P_PLASMAZONES_MODULE_PLUGIN);
}

QString placementModulePath()
{
    return QStringLiteral(P_PLACEMENT_MODULE_PLUGIN);
}

QString moduleStagingDirectory()
{
    QDir().mkpath(QStringLiteral(P_MODULE_STAGING_DIR));
    return QStringLiteral(P_MODULE_STAGING_DIR);
}

void setUpPlasmaZonesHost()
{
    static std::once_flag s_host;
    std::call_once(s_host, [] {
        initPlasmaZonesHost();
        installPlasmaZonesPlacementSettingsHost();
    });
}

namespace {

QString stagingTemplate(const QString& name)
{
    return moduleStagingDirectory() + QLatin1Char('/') + name + QLatin1Char('-')
        + QString::number(QCoreApplication::applicationPid()) + QStringLiteral("-XXXXXX");
}

/// Put @p source at @p target. Use a hard link where the file system allows
/// one, since the plugin catalog does not load through a symbolic link. Else
/// use a copy.
bool stage(const QString& source, const QString& target)
{
    return ::link(QFile::encodeName(source).constData(), QFile::encodeName(target).constData()) == 0
        || QFile::copy(source, target);
}

/// The directory of the staged plugins of this process, or empty with
/// @p error set. Every harness of a process loads the same files, as the
/// hosts of one process load one installed file.
QString stagedModules(QString* error)
{
    static QTemporaryDir staging(stagingTemplate(QStringLiteral("modules")));
    static const QString modules = [] {
        if (!staging.isValid()) {
            return QString();
        }
        const QString directory = staging.filePath(QStringLiteral("control"));
        if (!QDir().mkpath(directory) || !stage(plasmaZonesModulePath(), directory + QStringLiteral("/plasmazones.so"))
            || !stage(placementModulePath(), directory + QStringLiteral("/placement.so"))) {
            return QString();
        }
        return directory;
    }();
    if (modules.isEmpty()) {
        *error = QStringLiteral("cannot stage the plugins under %1").arg(moduleStagingDirectory());
    }
    return modules;
}

QJsonObject readObject(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QJsonDocument::fromJson(file.readAll()).object();
}

QJsonObject withValue(QJsonObject node, const QStringList& segments, const QString& key, const QJsonValue& value)
{
    if (segments.isEmpty()) {
        node.insert(key, value);
        return node;
    }
    const QString head = segments.constFirst();
    node.insert(head, withValue(node.value(head).toObject(), segments.mid(1), key, value));
    return node;
}

} // namespace

PlasmaZonesModuleHarness::PlasmaZonesModuleHarness(const QByteArray& initialConfig)
    : root(stagingTemplate(QStringLiteral("harness")))
{
    setUpPlasmaZonesHost();
    if (!root.isValid()) {
        error = QStringLiteral("cannot make a directory under %1").arg(moduleStagingDirectory());
        return;
    }
    const QString modules = stagedModules(&error);
    if (modules.isEmpty()) {
        return;
    }
    const QString redirect = root.filePath(QStringLiteral("config"));
    // Always isolate PHOSPHOR_PLACEMENT_SOCKET inside a short /tmp directory so
    // no module connects to an ambient daemon and Unix socket paths stay well
    // under Linux's 108-byte sun_path limit (even inside deep worktree paths).
    m_hadPlacementSocketEnv = qEnvironmentVariableIsSet("PHOSPHOR_PLACEMENT_SOCKET");
    if (m_hadPlacementSocketEnv) {
        m_savedPlacementSocketEnv = qgetenv("PHOSPHOR_PLACEMENT_SOCKET");
    }
    if (!m_socketDir.isValid()) {
        error = QStringLiteral("cannot make a temporary socket directory");
        return;
    }
    placementSocketPath = m_socketDir.filePath(QStringLiteral("p.sock"));
    qputenv("PHOSPHOR_PLACEMENT_SOCKET", placementSocketPath.toLocal8Bit());
    m_changedPlacementSocketEnv = true;
    // The host hands each module <redirect>/<absolute path of the file>.
    configPath = redirect + QFileInfo(PhosphorEngineRuntime::ConfigDefaults::configFilePath()).absoluteFilePath();
    QDir().mkpath(QFileInfo(configPath).absolutePath());
    if (!initialConfig.isEmpty() && !writeRaw(initialConfig)) {
        error = QStringLiteral("cannot write %1").arg(configPath);
        return;
    }
    host = std::make_unique<PhosphorControl::ModuleHost>(&app);
    host->setSearchPaths({{modules, PhosphorRegistry::PluginOrigin::Development}});
    host->setSentinelPath(root.filePath(QStringLiteral("control-loading")));
    host->setConfigRedirect(redirect);
    host->setLiveReload(false);
    host->setLocale(QLocale::c());
    host->setPrimaryModule(QStringLiteral("placement"));
    host->start();
    loaded = host->loadModule(QStringLiteral("placement"), &error)
        && host->loadModule(QStringLiteral("plasmazones"), &error);
}

PlasmaZonesModuleHarness::~PlasmaZonesModuleHarness()
{
    // Tear down ModuleHost (and its module IPC clients) before restoring the
    // environment variable and removing m_socketDir and root.
    host.reset();
    if (m_changedPlacementSocketEnv) {
        if (m_hadPlacementSocketEnv) {
            qputenv("PHOSPHOR_PLACEMENT_SOCKET", m_savedPlacementSocketEnv);
        } else {
            qunsetenv("PHOSPHOR_PLACEMENT_SOCKET");
        }
    }
}

PhosphorControl::StagingDomain* PlasmaZonesModuleHarness::extension(const QString& localId) const
{
    if (!host) {
        return nullptr;
    }
    for (const PhosphorControl::ModuleHost::ModuleExtension& section :
         host->moduleExtensions(QStringLiteral("plasmazones"))) {
        if (section.id == localId) {
            return section.domain;
        }
    }
    return nullptr;
}

QJsonValue PlasmaZonesModuleHarness::fileValue(const QString& group, const QString& key) const
{
    return configFileValue(configPath, group, key);
}

QJsonValue configFileValue(const QString& path, const QString& group, const QString& key)
{
    QJsonObject node = readObject(path);
    for (const QString& segment : group.split(QLatin1Char('.'))) {
        node = node.value(segment).toObject();
    }
    return node.value(key);
}

bool PlasmaZonesModuleHarness::writeFileValue(const QString& group, const QString& key, const QJsonValue& value) const
{
    const QJsonObject next = withValue(readObject(configPath), group.split(QLatin1Char('.')), key, value);
    return writeRaw(QJsonDocument(next).toJson());
}

bool PlasmaZonesModuleHarness::writeRaw(const QByteArray& bytes) const
{
    QSaveFile file(configPath);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.write(bytes);
    return file.commit();
}

} // namespace PlasmaZones::TestHelpers
