// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorControl/ControlModule.h>

#include <QObject>

#include <cstddef>
#include <memory>
#include <vector>

namespace PlasmaZones {

class PlasmaZonesComposition;

/// The `plasmazones` control module, the plugin that a ModuleHost loads from
/// the `control` seam. It holds what only PlasmaZones has. That is its About
/// page and the sections that it adds to pages of the `placement` module.
/// The sections are the GPU of the daemon, the consent to turn on KWin's
/// per-output desktops and the takeover of KWin's desktop shortcuts. The two
/// modules meet only through those extension slots and their config file.
///
/// Each registerInto() builds a PlasmaZonesComposition for the application of
/// the context. The plugin object owns each composition. A composition goes
/// when its application is destroyed, because the config backend of its
/// domains goes with the application. A composition whose registration the
/// host refused goes on the next turn of the event loop, or at the next
/// registerInto().
class PlasmaZonesModule : public QObject, public PhosphorControl::IControlModule
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID PhosphorControlModule_iid FILE "module_metadata.json")
    Q_INTERFACES(PhosphorControl::IControlModule)

public:
    explicit PlasmaZonesModule(QObject* parent = nullptr);
    ~PlasmaZonesModule() override;

    void registerInto(PhosphorControl::ModuleContext& context) override;

private:
    struct Entry
    {
        std::unique_ptr<PlasmaZonesComposition> composition;
        /// The connection to the destroyed() of its application.
        QMetaObject::Connection applicationGone;
    };

    /// Remove each composition whose registration the host refused.
    void dropRefused();
    /// Remove @p composition, whose @p application is being destroyed.
    void dropApplication(const PlasmaZonesComposition* composition, QObject* application);

    std::vector<Entry> m_compositions;
};

} // namespace PlasmaZones
