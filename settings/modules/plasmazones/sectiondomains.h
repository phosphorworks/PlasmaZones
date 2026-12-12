// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "hostkeydomain.h"

#include <QMetaObject>
#include <QPointer>
#include <QString>
#include <QVariantList>

namespace PhosphorControl {
class PageToggle;
}

namespace PlasmaZones {

class DaemonWatcher;

/**
 * The domain of the Rendering section on the General page of the placement
 * module. It holds the GPU that plasmazonesd draws its overlays on (the key
 * `gpuDevice`).
 *
 * The daemon reads the key once, when it starts. While the daemon runs, the
 * picker is off and the domain refuses a change of the key. The section says
 * that a change applies at the next start. startupGpuDevice is the value of
 * the file when the domain was made. It takes the value of the file again
 * each time the daemon starts, since the daemon then reads the file.
 */
class RenderingDomain : public HostKeyDomain
{
    Q_OBJECT
    Q_PROPERTY(QString startupGpuDevice READ startupGpuDevice NOTIFY startupGpuDeviceChanged)
    /// {text, value} rows for the picker: "auto" first, then the GPUs of the
    /// machine (GpuDeviceList, read once for each process). A stored value
    /// that names no GPU of the machine gets a row of its own, so the picker
    /// can show it.
    Q_PROPERTY(QVariantList availableGpus READ availableGpus NOTIFY availableGpusChanged)
    Q_PROPERTY(bool daemonRunning READ isDaemonRunning NOTIFY daemonRunningChanged)

public:
    /// The local name of the key.
    static QString gpuDeviceName();

    RenderingDomain(PhosphorConfig::IBackend& backend, const QString& configPath, DaemonWatcher& daemon,
                    PhosphorControl::ApplicationController* app, QObject* parent = nullptr);

    QString startupGpuDevice() const;
    QVariantList availableGpus() const;
    bool isDaemonRunning() const;

Q_SIGNALS:
    void startupGpuDeviceChanged();
    void availableGpusChanged();
    void daemonRunningChanged();

protected:
    void onRefreshed() override;
    /// The daemon reads the device only when it starts, so the device does
    /// not change while it runs.
    bool acceptsChange(const Key& key) const override;

private:
    void onDaemonRunningChanged();
    void rebuildAvailableGpus();

    /// A sibling under the composition, which can go first when the
    /// composition is destroyed.
    QPointer<DaemonWatcher> m_daemon;
    QString m_startupGpuDevice;
    QVariantList m_enumeratedGpus;
    QVariantList m_availableGpus;
};

/**
 * The domain of the KWin consent message on the workspace behavior page of
 * the placement module. It holds the consent for PlasmaZones to turn on KWin's
 * per-output virtual desktops (the key `manageKWinPerOutput`).
 *
 * The message shows while dynamic workspaces are on and cannot run. They
 * cannot run while KWin's per-output desktops are off and no consent is
 * staged. Whether the feature is on comes from the switch of the placement
 * page `placement:workspaces` (ApplicationController::pageToggle). The switch
 * holds the staged value of the placement settings. So the message follows
 * an edit before it is saved.
 * A change of the consent tells the placement module through
 * WorkspacesPrerequisite.
 */
class KWinConsentDomain : public HostKeyDomain
{
    Q_OBJECT
    Q_PROPERTY(bool featureEnabled READ featureEnabled NOTIFY shownChanged)
    Q_PROPERTY(bool kwinPerOutputDesktops READ kwinPerOutputDesktops NOTIFY shownChanged)
    Q_PROPERTY(bool shown READ isShown NOTIFY shownChanged)

public:
    /// The local name of the key.
    static QString consentName();
    /// The placement page whose switch turns dynamic workspaces on.
    static QString workspacesPageId();

    KWinConsentDomain(PhosphorConfig::IBackend& backend, const QString& configPath,
                      PhosphorControl::ApplicationController* app, QObject* parent = nullptr);

    bool featureEnabled() const;
    bool kwinPerOutputDesktops() const;
    bool isShown() const;

    /// Stage the consent.
    Q_INVOKABLE void consent();

    /// False: a Reset of the page keeps the consent that the user gave. Only
    /// a factory reset clears it.
    bool supportsReset() const override;

public Q_SLOTS:
    /// Does nothing, for the same reason as supportsReset().
    void resetToDefaults() override;

Q_SIGNALS:
    void shownChanged();

protected:
    void onRefreshed() override;

private:
    void followToggle();
    void updateShown();

    QPointer<PhosphorControl::ApplicationController> m_app;
    QPointer<PhosphorControl::PageToggle> m_toggle;
    QMetaObject::Connection m_toggleConnection;
    bool m_featureEnabled = false;
    bool m_kwinPerOutputDesktops = false;
    bool m_shown = false;
    bool m_consent = false;
};

/// The domain of the KWin desktop shortcuts row on the workspace behavior
/// page of the placement module. It says whether PlasmaZones takes over KWin's
/// desktop switch shortcuts while dynamic workspaces run (the key
/// `rebindKWinShortcuts`).
HostKeyDomain* createRebindShortcutsDomain(PhosphorConfig::IBackend& backend, const QString& configPath,
                                           PhosphorControl::ApplicationController* app, QObject* parent);

/// The local name of the key of createRebindShortcutsDomain().
QString rebindShortcutsName();

/**
 * The domain of the Focused animation row, at the extension point
 * "focused-event" of the Windows animations page of the placement module. It
 * says when the Focused animation of the KWin effect plays, and on which part
 * of the window (the key `focusedMode`).
 */
class FocusedModeDomain : public HostKeyDomain
{
    Q_OBJECT
    /// The choices of the key, as `[{ text, value }, ...]` for a WideComboBox.
    Q_PROPERTY(QVariantList options READ options CONSTANT)

public:
    /// The local name of the key.
    static QString focusedModeName();

    FocusedModeDomain(PhosphorConfig::IBackend& backend, const QString& configPath,
                      PhosphorControl::ApplicationController* app, QObject* parent = nullptr);

    QVariantList options() const;
};

} // namespace PlasmaZones
