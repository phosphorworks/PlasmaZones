// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// The `plasmazones` module plugin and the `placement` module plugin, loaded
// into one ModuleHost over a fresh ApplicationController. The settings app
// loads them the same way. The config file is under a temporary directory.
// The plugins carry their own code, so a test reads their objects through their
// properties and the phosphor-control types, never through a cast.

#include "helpers/IsolatedConfigGuard.h"

#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ModuleHost.h>

#include <QByteArray>
#include <QJsonValue>
#include <QString>
#include <QTemporaryDir>

#include <memory>

namespace PhosphorControl {
class StagingDomain;
}

namespace PlasmaZones::TestHelpers {

/// The paths of the built plugins.
QString plasmaZonesModulePath();
QString placementModulePath();
/// A directory under the build tree for the staged plugins, which allows the
/// loading of a library where /tmp may not.
QString moduleStagingDirectory();
/// Initialize the PlasmaZones app directory name once for tests that read
/// PlasmaZones paths before loading the module.
void setUpPlasmaZonesHost();

/// The value of @p key in the group @p group (a dot path) of the config file
/// @p path. It is undefined when the file does not hold it.
QJsonValue configFileValue(const QString& path, const QString& group, const QString& key);

struct PlasmaZonesModuleHarness
{
    /// The XDG folders of the test, so a test run by hand reads no file of
    /// the user, such as kwinrc. First, so it outlives everything else.
    IsolatedConfigGuard guard;
    QTemporaryDir root;
    PhosphorControl::ApplicationController app;
    std::unique_ptr<PhosphorControl::ModuleHost> host;
    /// Whether both modules loaded. error says why not.
    bool loaded = false;
    QString error;
    /// The config file that both modules share, under the redirect.
    QString configPath;
    /// Isolated placement IPC socket path under m_socketDir so tests never
    /// connect to an ambient desktop daemon.
    QString placementSocketPath;

    /// @p initialConfig, when not empty, is the content of the config file
    /// before the modules load. Without @p loadPlacement, the placement module
    /// is there but not loaded.
    explicit PlasmaZonesModuleHarness(const QByteArray& initialConfig = {}, bool loadPlacement = true);
    ~PlasmaZonesModuleHarness();

private:
    /// Short /tmp directory for placementSocketPath so sun_path stays well
    /// below Linux's 108-byte Unix socket path limit even in deep worktrees.
    QTemporaryDir m_socketDir;
    bool m_changedPlacementSocketEnv = false;
    bool m_hadPlacementSocketEnv = false;
    QByteArray m_savedPlacementSocketEnv;

public:
    /// The domain of the extension @p localId of the plasmazones module.
    PhosphorControl::StagingDomain* extension(const QString& localId) const;

    /// The value of @p key in the group @p group (a dot path) of the config
    /// file. It is undefined when the file does not hold it.
    QJsonValue fileValue(const QString& group, const QString& key) const;
    /// Write @p value for @p key in @p group of the config file, as another
    /// process does. It renames a new file over the old one.
    bool writeFileValue(const QString& group, const QString& key, const QJsonValue& value) const;
    /// Replace the config file with @p bytes, as another process does.
    bool writeRaw(const QByteArray& bytes) const;
};

} // namespace PlasmaZones::TestHelpers
