// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorDBus/SingleInstanceService.h>

#include <QObject>
#include <QString>

#include <functional>
#include <memory>

namespace Facet {

/// Hands @p address to the running host, when one runs in this session.
/// Returns true when a host runs, also when it did not accept the address
/// (that is logged): the caller then exits, because a second window would
/// break the single-instance contract. Returns false when no host runs. An
/// empty @p address only tests for a running host.
///
/// It forwards the page change only. It does not raise the running window:
/// on Wayland no request from a program reliably brings a mapped
/// xdg_toplevel to the front, so the user focuses the window.
bool forwardToRunningInstance(const QString& address);

/// The single-instance side of the running host: the D-Bus name
/// org.phosphor_works.Facet, and the deep-link adaptor (HostAppAdaptor) that
/// a second launch calls through forwardToRunningInstance(). Each address
/// that arrives goes to the navigator.
class HostLaunchController : public QObject
{
    Q_OBJECT

public:
    using Navigator = std::function<void(const QString& address)>;

    /// @p navigator opens an address. It must stay callable for the life of
    /// this object.
    explicit HostLaunchController(Navigator navigator, QObject* parent = nullptr);
    ~HostLaunchController() override;

    /// Claims the D-Bus name and exports the adaptor. Returns false when
    /// another process holds the name or the registration failed.
    bool claim();

    /// Opens a forwarded address ("page" or "page#anchor").
    void handleSetActivePage(const QString& address);

private:
    Navigator m_navigator;
    std::unique_ptr<PhosphorDBus::SingleInstanceService> m_singleInstance;
};

} // namespace Facet
