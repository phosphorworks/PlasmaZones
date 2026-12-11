// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QDBusAbstractAdaptor>
#include <QString>

namespace Facet {

class HostLaunchController;

/// The deep-link adaptor of the host: the interface org.phosphor_works.Facet
/// (plasmazones/data/dbus/org.phosphor_works.Facet.xml). A second launch
/// calls setActivePage with its address, and the adaptor hands it to the
/// launch controller, its parent, which destroys it.
class HostAppAdaptor : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.phosphor_works.Facet")

public:
    explicit HostAppAdaptor(HostLaunchController* launcher);
    ~HostAppAdaptor() override;

public Q_SLOTS:
    /// Opens @p page, a page id with an optional "#anchor".
    void setActivePage(const QString& page);

private:
    HostLaunchController* m_launcher; ///< The parent. Not null.
};

} // namespace Facet
