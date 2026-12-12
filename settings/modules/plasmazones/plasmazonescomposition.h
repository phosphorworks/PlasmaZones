// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QPointer>
#include <QString>

namespace PhosphorControl {
class ApplicationController;
class ModuleContext;
class Notice;
} // namespace PhosphorControl

namespace PlasmaZones {

class AboutPageController;
class DaemonWatcher;
class FocusedModeDomain;
class HostKeyDomain;
class KWinConsentDomain;
class RenderingDomain;

/// The objects of the plasmazones settings module for one application,
/// registered with the host:
///  - The About page.
///  - The domains of the three sections that the module adds to pages of the
///    placement module.
///  - The notice that plasmazonesd is not running.
///
/// PlasmaZonesModule makes one in each registerInto() call.
///
/// Every object is a child of the composition, so the application adopts
/// none of them, and they go with the composition.
class PlasmaZonesComposition : public QObject
{
    Q_OBJECT

public:
    /// Builds the objects and registers them through @p context. Registers
    /// nothing when the context gives no config backend, so the host refuses
    /// the module.
    PlasmaZonesComposition(PhosphorControl::ModuleContext& context, QObject* parent);
    ~PlasmaZonesComposition() override;

    /// Whether the host kept the registration. It did when the application is
    /// alive and shows this composition's About page.
    bool isBound() const;

    /// Disconnect every object of this composition from @p application,
    /// which is being destroyed. The application must not get a signal of
    /// them while its own destructor runs.
    void detachFrom(QObject* application);

    /// The local id of the About page.
    static QString aboutPageId();

private:
    void refreshDaemonNotice();
    /// Ask a running daemon to read the config file again, once for all the
    /// domains whose Apply wrote the file in one pass. The destructor sends a
    /// reload that is still scheduled.
    void scheduleDaemonReload();

    QPointer<PhosphorControl::ApplicationController> m_app;
    QString m_aboutScopedId;
    DaemonWatcher* m_daemon = nullptr;
    PhosphorControl::Notice* m_daemonNotice = nullptr;
    AboutPageController* m_about = nullptr;
    RenderingDomain* m_rendering = nullptr;
    KWinConsentDomain* m_consent = nullptr;
    HostKeyDomain* m_rebind = nullptr;
    FocusedModeDomain* m_focusedMode = nullptr;
    bool m_reloadScheduled = false;
};

} // namespace PlasmaZones
