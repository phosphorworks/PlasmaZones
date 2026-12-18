// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plasmazonesmodule.h"

#include "plasmazonescomposition.h"
#include "plasmazonesmodulelogging.h"

#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ModuleContext.h>

#include <QTimer>

#include <utility>

namespace PlasmaZones {

Q_LOGGING_CATEGORY(lcPlasmaZonesModule, "plasmazones.settings.module", QtInfoMsg)

PlasmaZonesModule::PlasmaZonesModule(QObject* parent)
    : QObject(parent)
{
}

PlasmaZonesModule::~PlasmaZonesModule() = default;

void PlasmaZonesModule::registerInto(PhosphorControl::ModuleContext& context)
{
    dropRefused();
    Entry entry;
    entry.composition = std::make_unique<PlasmaZonesComposition>(context, nullptr);
    // The config backend that the domains read belongs to the application.
    // So the composition goes with it, at once. A deferred delete would wait
    // for an event loop that may never run again. The application emits
    // destroyed() from its own destructor, before it destroys the backend.
    // So the composition first cuts what connects its objects to the
    // application, because their destruction must not call it.
    if (PhosphorControl::ApplicationController* app = context.application()) {
        const PlasmaZonesComposition* composition = entry.composition.get();
        entry.applicationGone = connect(app, &QObject::destroyed, this, [this, composition](QObject* application) {
            dropApplication(composition, application);
        });
    }
    m_compositions.push_back(std::move(entry));
    // The host binds or refuses the registration once this call returns.
    QTimer::singleShot(0, this, [this] {
        dropRefused();
    });
}

void PlasmaZonesModule::dropRefused()
{
    for (std::size_t i = m_compositions.size(); i-- > 0;) {
        // No host reads a refused registration, and the host adopted nothing
        // of it. A composition with no application is never bound either.
        if (!m_compositions[i].composition->isBound()) {
            disconnect(m_compositions[i].applicationGone);
            m_compositions.erase(m_compositions.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }
}

void PlasmaZonesModule::dropApplication(const PlasmaZonesComposition* composition, QObject* application)
{
    for (std::size_t i = 0; i < m_compositions.size(); ++i) {
        if (m_compositions[i].composition.get() == composition) {
            m_compositions[i].composition->detachFrom(application);
            disconnect(m_compositions[i].applicationGone);
            m_compositions.erase(m_compositions.begin() + static_cast<std::ptrdiff_t>(i));
            return;
        }
    }
}

} // namespace PlasmaZones
