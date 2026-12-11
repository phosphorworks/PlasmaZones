// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "hostlaunchcontroller.h"

#include "hostappadaptor.h"
#include "hostidentity.h"
#include "hostlogging.h"

#include <QVariantList>

namespace Facet {

namespace {
PhosphorDBus::SingleInstanceIds hostIds()
{
    return PhosphorDBus::SingleInstanceIds::forAppId(HostIdentity::AppId);
}
} // namespace

bool forwardToRunningInstance(const QString& address)
{
    const PhosphorDBus::SingleInstanceIds ids = hostIds();
    if (!PhosphorDBus::SingleInstanceService::isRunning(ids)) {
        return false;
    }
    if (!address.isEmpty()) {
        // The D-Bus method keeps its name "setActivePage". The running host
        // opens the whole address, so a "#anchor" reveals one setting.
        if (!PhosphorDBus::SingleInstanceService::forward(ids, QStringLiteral("setActivePage"), {address})) {
            qCWarning(lcHost) << "A settings instance is running but did not accept the --page deep-link:" << address;
        }
    }
    return true;
}

HostLaunchController::HostLaunchController(Navigator navigator, QObject* parent)
    : QObject(parent)
    , m_navigator(std::move(navigator))
    , m_singleInstance(std::make_unique<PhosphorDBus::SingleInstanceService>(hostIds(), this))
{
    Q_ASSERT(m_navigator);
    // The service keeps `this` as the object that it exports, and reads it
    // only in claim(). The adaptor is a child by then, so the default
    // ExportAdaptors registration finds it.
    new HostAppAdaptor(this);
}

HostLaunchController::~HostLaunchController() = default;

bool HostLaunchController::claim()
{
    return m_singleInstance->claim();
}

void HostLaunchController::handleSetActivePage(const QString& address)
{
    m_navigator(address);
}

} // namespace Facet
