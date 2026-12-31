// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plasmazonesplacementhost.h"

#include "common/engineruntimenamespace.h"
#include "common/hostsettings.h"
#include "common/workspacesprerequisite.h"
#include "mesh_sim.h"
#include "phosphor_i18n.h"
#include "kzonesimporter.h"

#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/Settings.h>
#include <PhosphorIpc/IpcClient.h>
#include <PhosphorIpc/IpcRouter.h>

#include <QFileInfo>
#include <QLatin1Char>
#include <QLatin1StringView>
#include <QObject>

#include <memory>
#include <utility>

namespace PlasmaZones {

namespace {

constexpr QLatin1StringView kPlacementHostApi("placement");
constexpr QLatin1StringView kPlasmaZonesHostId("plasmazones");

QStringList candidateSocketRoles(const QList<PhosphorConfig::HostDescriptor>& descriptors,
                                 const std::optional<PhosphorConfig::HostRecord>& record)
{
    QStringList roles;
    if (record.has_value()) {
        for (const PhosphorConfig::HostDescriptor& descriptor : descriptors) {
            if (descriptor.id == record->host && !descriptor.socketRole.isEmpty()) {
                roles.append(descriptor.socketRole);
                break;
            }
        }
    }
    for (const PhosphorConfig::HostDescriptor& descriptor : descriptors) {
        if (!descriptor.socketRole.isEmpty() && !roles.contains(descriptor.socketRole)) {
            roles.append(descriptor.socketRole);
        }
    }
    return roles;
}

QString resolveSocketPath(const QString& socketRole,
                          const std::function<QString(const QString& socketRole)>& socketPathForRole)
{
    if (socketRole.isEmpty()) {
        return {};
    }
    if (socketPathForRole) {
        return socketPathForRole(socketRole);
    }
    return PhosphorIpc::IpcRouter::displaySocketPathForApp(socketRole);
}

/// The lattice of the move preview over the spring integrator of the KWin
/// effect (mesh_sim, a port of KWin's wobbly windows). It uses the
/// parameters of the effect.
class MeshMoveLattice final : public IMoveLattice
{
public:
    void reset(const QRectF& frame, const QPointF& grip) override
    {
        ShaderInternal::initMeshSim(m_sim, frame, grip, MeshSimParams{});
    }

    QVector<QVector2D> step(const QRectF& frame, qreal deltaMs) override
    {
        ShaderInternal::stepMeshSim(m_sim, frame, qMax(0.0, deltaMs));
        QVector<QVector2D> offsets;
        offsets.reserve(MeshSim::kCount);
        for (int n = 0; n < MeshSim::kCount; ++n) {
            const QPointF d = m_sim.position[n] - m_sim.origin[n];
            offsets.append(QVector2D(float(d.x()), float(d.y())));
        }
        return offsets;
    }

private:
    MeshSim m_sim;
};

std::unique_ptr<IMoveLattice> createMoveLattice()
{
    return std::make_unique<MeshMoveLattice>();
}

#ifdef PLASMAZONES_USE_KDE_FRAMEWORKS
/// The workspaces can run when KWin switches the desktops of each monitor
/// on its own, or when the user consented that PlasmaZones turns that on.
/// Both reads are cached. The consent is in the settings, and the KWin flag
/// is in WorkspacesPrerequisite.
bool workspacesPrerequisiteMet(const Settings& settings)
{
    return settings.hostValue(ConfigDefaults::workspacesBehaviorGroup(), HostSettings::manageKWinPerOutputKey())
               .toBool()
        || WorkspacesPrerequisite::instance().kwinPerOutputDesktops();
}

void watchWorkspacesPrerequisite(QObject* context, std::function<void()> changed)
{
    QObject::connect(&WorkspacesPrerequisite::instance(), &WorkspacesPrerequisite::changed, context,
                     [changed = std::move(changed)] {
                         changed();
                     });
}
#endif

LayoutImportResult toLayoutImportResult(const KZonesImporter::ImportResult& result)
{
    LayoutImportResult out;
    out.imported = result.imported;
    out.message = result.message;
    out.firstLayoutId = result.pendingSelectLayoutId;
    return out;
}

/// KZones, the KWin script: its layouts in kwinrc, or in a file that it
/// exported.
LayoutImportSource kzonesImportSource()
{
    LayoutImportSource source;
    source.id = QStringLiteral("kzones");
    source.importLabel = PhosphorI18n::tr("Import from KZones");
    source.fileLabel = PhosphorI18n::tr("Import KZones File…");
    source.fileDialogTitle = PhosphorI18n::tr("Import KZones Layout File");
    source.fileNameFilters = {PhosphorI18n::tr("JSON files (*.json)"), PhosphorI18n::tr("All files (*)")};
    source.configAvailable = [] {
        return KZonesImporter::hasKZonesConfig();
    };
    source.importConfig = [] {
        return toLayoutImportResult(KZonesImporter::importFromKwinrc());
    };
    source.importFile = [](const QString& path) {
        return toLayoutImportResult(KZonesImporter::importFromFile(path));
    };
    return source;
}

} // namespace

PlacementSettingsHost plasmaZonesPlacementSettingsHost()
{
    PlacementSettingsHost host;
    host.createMoveLattice = &createMoveLattice;
#ifdef PLASMAZONES_USE_KDE_FRAMEWORKS
    host.supportsDynamicWorkspaces = true;
    host.workspacesPrerequisiteMet = &workspacesPrerequisiteMet;
    host.watchWorkspacesPrerequisite = &watchWorkspacesPrerequisite;
#endif
    host.layoutImportSources = {kzonesImportSource()};
    return host;
}

qint64 probePlacementSocketPid(const QString& socketPath)
{
    // QLocalSocket::connectToServer() treats a path not starting with '/' as a
    // name under /tmp, while QFileInfo::exists() checks CWD or Qt resources.
    if (!socketPath.startsWith(QLatin1Char('/')) || !QFileInfo::exists(socketPath)) {
        return 0;
    }
    PhosphorIpc::IpcClient client;
    client.setConnectTimeout(0);
    if (!client.connectToServer(socketPath)) {
        return 0;
    }
    const qint64 pid = client.state() == PhosphorIpc::IpcClient::State::Connected ? client.serverPid() : 0;
    client.close();
    return pid;
}

qint64 probePlacementHostPid(const QList<PhosphorConfig::HostDescriptor>& descriptors,
                             const std::optional<PhosphorConfig::HostRecord>& record,
                             const std::function<QString(const QString& socketRole)>& socketPathForRole,
                             const std::function<qint64(const QString& socketPath)>& probeSocket)
{
    const QStringList roles = candidateSocketRoles(descriptors, record);
    for (const QString& role : roles) {
        const QString socketPath = resolveSocketPath(role, socketPathForRole);
        const qint64 pid = probeSocket ? probeSocket(socketPath) : probePlacementSocketPid(socketPath);
        if (pid > 0) {
            return pid;
        }
    }
    return 0;
}

bool shouldInstallPlasmaZonesPlacementHost(const QList<PhosphorConfig::HostDescriptor>& descriptors,
                                           const std::optional<PhosphorConfig::HostRecord>& record,
                                           const qint64 hostPid, const QStringList& currentDesktops)
{
    if (descriptors.isEmpty()) {
        return true;
    }
    const PhosphorConfig::HostResolution resolution =
        PhosphorConfig::HostDirectory::resolve(descriptors, record, hostPid, currentDesktops);
    return resolution.host.has_value() && !resolution.configPath.isEmpty() && resolution.host->id == kPlasmaZonesHostId;
}

bool shouldInstallPlasmaZonesPlacementHost()
{
    const PhosphorConfig::HostDirectory directory{QString(kPlacementHostApi)};
    const QList<PhosphorConfig::HostDescriptor> descriptors = directory.descriptors();
    if (descriptors.isEmpty()) {
        return true;
    }
    const std::optional<PhosphorConfig::HostRecord> record = directory.record();
    const qint64 hostPid = probePlacementHostPid(descriptors, record);
    return shouldInstallPlasmaZonesPlacementHost(descriptors, record, hostPid,
                                                 PhosphorConfig::HostDirectory::currentDesktops());
}

void installPlasmaZonesPlacementSettingsHost()
{
    setPlacementSettingsHost(plasmaZonesPlacementSettingsHost());
}

} // namespace PlasmaZones
