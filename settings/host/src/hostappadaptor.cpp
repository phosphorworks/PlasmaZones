// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "hostappadaptor.h"

#include "hostlaunchcontroller.h"

namespace Facet {

HostAppAdaptor::HostAppAdaptor(HostLaunchController* launcher)
    : QDBusAbstractAdaptor(launcher)
    , m_launcher(launcher)
{
    Q_ASSERT(m_launcher);
    setAutoRelaySignals(false);
}

HostAppAdaptor::~HostAppAdaptor() = default;

void HostAppAdaptor::setActivePage(const QString& page)
{
    m_launcher->handleSetActivePage(page);
}

} // namespace Facet
