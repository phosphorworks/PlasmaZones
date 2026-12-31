// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorConfig/HostDirectory.h>
#include <PhosphorEngineRuntime/PlacementSettingsHost.h>

#include <QList>
#include <QString>
#include <QStringList>
#include <QtTypes>

#include <functional>
#include <optional>

namespace PlasmaZones {

/// What PlasmaZones gives the placement settings module:
///  - The wobble lattice of the move preview, which the KWin effect runs too.
///  - Dynamic workspaces where KDE Frameworks are built in. Their
///    prerequisite is KWin's per-output desktops or the consent of the user.
///  - The layout import from KZones.
PhosphorEngineRuntime::PlacementSettingsHost plasmaZonesPlacementSettingsHost();

/// Probes the server PID of the phosphor-ipc Unix socket at @p socketPath via SO_PEERCRED.
/// Returns 0 when @p socketPath is not absolute, does not exist, refuses the connection, or
/// runs as another user.
[[nodiscard]] qint64 probePlacementSocketPid(const QString& socketPath);

/// Probes candidate socket roles from @p descriptors and checks the recorded host's role first.
/// Returns the first running server PID, or 0 when no placement host responds.
[[nodiscard]] qint64
probePlacementHostPid(const QList<PhosphorConfig::HostDescriptor>& descriptors,
                      const std::optional<PhosphorConfig::HostRecord>& record,
                      const std::function<QString(const QString& socketRole)>& socketPathForRole = {},
                      const std::function<qint64(const QString& socketPath)>& probeSocket = {});

/// Returns true when PlasmaZones should install its PlacementSettingsHost:
/// either no placement host descriptors exist (isolated unit tests) or
/// HostDirectory::resolve() selects "plasmazones" with a non-empty configPath.
/// Fails closed when descriptors exist and resolve to a foreign host or no host.
[[nodiscard]] bool shouldInstallPlasmaZonesPlacementHost(const QList<PhosphorConfig::HostDescriptor>& descriptors,
                                                         const std::optional<PhosphorConfig::HostRecord>& record,
                                                         qint64 hostPid, const QStringList& currentDesktops);

/// Resolves the active placement host with HostDirectory("placement"), socket
/// probing, and XDG_CURRENT_DESKTOP. Returns true when no descriptors exist or
/// "plasmazones" resolves with a non-empty configPath.
[[nodiscard]] bool shouldInstallPlasmaZonesPlacementHost();

/// Install plasmaZonesPlacementSettingsHost() in this process.
/// PlasmaZonesModule::prepare() and module tests call it after
/// initPlasmaZonesEngineEnvironment() and before the placement module loads.
void installPlasmaZonesPlacementSettingsHost();

} // namespace PlasmaZones
