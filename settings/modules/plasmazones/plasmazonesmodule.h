// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorControl/ControlModule.h>

#include <QObject>
#include <QPointer>

#include <cstddef>
#include <memory>
#include <vector>

class QTranslator;

namespace PhosphorEngineRuntime {
class AnimationBootstrap;
} // namespace PhosphorEngineRuntime

namespace PlasmaZones {

class PlasmaZonesComposition;

/// The `plasmazones` control module, the plugin that a ModuleHost loads from
/// the `control` seam. It holds what only PlasmaZones has:
///  - Pre-load preparation (IControlModulePrepare::prepare): registers
///    PlasmaZones' engine extensions and PlacementSettingsHost, runs
///    ConfigMigration without mutating PhosphorPaths::appDirectoryName(),
///    contributes the daemon header switch, stopped-daemon notice, 3.x page
///    aliases, shortcut reference provider, and release notes.
///  - Lazy page and section registration (IControlModule::registerInto): its
///    About page and the sections that it adds to pages of the `placement`
///    module.
///
/// Each registerInto() builds a PlasmaZonesComposition for the application of
/// the context. The plugin object owns each composition. A composition goes
/// when its application is destroyed, because the config backend of its
/// domains goes with the application. A composition whose registration the
/// host refused goes on the next turn of the event loop, or at the next
/// registerInto().
class PlasmaZonesModule : public QObject,
                          public PhosphorControl::IControlModule,
                          public PhosphorControl::IControlModulePrepare
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID PhosphorControlModule_iid FILE "module_metadata.json")
    Q_INTERFACES(PhosphorControl::IControlModule PhosphorControl::IControlModulePrepare)

public:
    explicit PlasmaZonesModule(QObject* parent = nullptr);
    ~PlasmaZonesModule() override;

    void prepare(PhosphorControl::ModulePrepareContext& context) override;
    void registerInto(PhosphorControl::ModuleContext& context) override;

private:
    struct Entry
    {
        std::unique_ptr<PlasmaZonesComposition> composition;
        /// The connection to the destroyed() of its application.
        QMetaObject::Connection applicationGone;
    };

    /// Load the control-module-plasmazones catalog once onto the running application.
    void loadModuleTranslations();
    /// Remove each composition whose registration the host refused.
    void dropRefused();
    /// Remove @p composition, whose @p application is being destroyed.
    void dropApplication(const PlasmaZonesComposition* composition, QObject* application);

    /// Declared before m_compositions so it outlives any composition's Settings bindings.
    std::unique_ptr<PhosphorEngineRuntime::AnimationBootstrap> m_animationBootstrap;
    QPointer<QTranslator> m_translator;
    bool m_translationsLoaded = false;
    bool m_placementHostInstalled = false;
    std::vector<Entry> m_compositions;
};

} // namespace PlasmaZones
