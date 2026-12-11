// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plasmazonesplacementhost.h"

#include "common/engineruntimenamespace.h"
#include "common/hostsettings.h"
#include "common/workspacesprerequisite.h"
#include "mesh_sim.h"
#include "phosphor_i18n.h"
#include "utils/kzonesimporter.h"

#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/Settings.h>

#include <QObject>

#include <memory>
#include <utility>

namespace PlasmaZones {

namespace {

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

void installPlasmaZonesPlacementSettingsHost()
{
    setPlacementSettingsHost(plasmaZonesPlacementSettingsHost());
}

} // namespace PlasmaZones
