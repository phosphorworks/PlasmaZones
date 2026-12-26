// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// plasmazonesd: the engine runtime as a KWin daemon. Daemon owns one
// EngineRuntime and everything that is about being a process on the session
// bus beside KWin and Plasma: the D-Bus bindings of the runtime's services,
// the bus name and object, the KWin plugin's protocol endpoints (the
// compositor bridge and the screen reports), the KWin and Plasma host
// implementations, the runtime's platform (wlr-layer-shell, Plasma's panels),
// logind's sleep notice, the bridge watchdog and the plasma-workspace gate.

#pragma once

#include "common/engineruntimenamespace.h"
#include "host/effectsnotification.h"

#include <PhosphorAnimation/QtQuickClockManager.h>

#include <QFuture>
#include <QObject>
#include <QString>
#include <QTimer>

#include <memory>

namespace PhosphorEngineRuntime {
class EngineRuntime;
} // namespace PhosphorEngineRuntime

namespace PhosphorPlacementDBus {
class PlacementDBusHost;
} // namespace PhosphorPlacementDBus

namespace PlasmaZones {

class DaemonIpcServer;
class HostSettings;
class KWinWorkspaceHost;
class PlasmaZonesApps;
class SessionLockMonitor;
class ShellCheatsheetBridge;

/**
 * @brief plasmazonesd: an EngineRuntime bound to the session bus beside KWin.
 */
class Daemon : public QObject
{
    Q_OBJECT

public:
    explicit Daemon(QObject* parent = nullptr);
    ~Daemon() override;

    /// Build the runtime's services and bind them to the bus.
    bool init();
    void start();
    void stop();

    EngineRuntime* runtime() const
    {
        return m_runtime.get();
    }

    /// Return whether the desktop session is locked. Fails closed until probes settle.
    [[nodiscard]] bool isSessionLocked() const;

private:
    /// Bind the runtime's freshly built services. Drops the previous cycle's
    /// bindings first: the runtime deletes the services they forward to on
    /// every init().
    void createBindings();
    void deleteBindings();
    bool registerDBusService();
    /// The runtime's stop() reached the point where nothing may reach it from
    /// the bus any more: the shortcut grabs are gone, no service is detached yet.
    void withdrawFromBus();
    /// Handle a graceful quit request received over placement IPC.
    void requestQuit();
    /// True when a compositor bridge is registered over placement IPC or D-Bus.
    [[nodiscard]] bool hasRegisteredCompositorBridge() const;
    /// Collect a main-thread snapshot and build the redacted support report off-thread.
    [[nodiscard]] QFuture<QString> generateSupportReport(int sinceMinutes) const;

    // ─── plasma-workspace gate (plasmaworkspace.cpp) ─────────────────────────
    /// Async query of systemd's user bus for `plasma-workspace.target` state.
    /// Fail-open on all D-Bus errors. Called once from `start()`.
    void queryPlasmaWorkspaceState();
    /// Continuation of `queryPlasmaWorkspaceState()`: fetches ActiveState and
    /// subscribes to PropertiesChanged after GetUnit resolves.
    void fetchPlasmaWorkspaceActiveState();
    /// Continuation of `fetchPlasmaWorkspaceActiveState()` for an active
    /// target: fetches ActiveEnterTimestampMonotonic and hands it to the
    /// runtime as the start of the session (EngineRuntime::setSessionStart).
    void fetchPlasmaWorkspaceStartTime();
    /// Record the target's state and hand it to the runtime as whether the
    /// session is presentable.
    void setPlasmaWorkspaceActive(bool active);
    void releasePlasmaWorkspaceSubscription();

private Q_SLOTS:
    /// logind's PrepareForSleep, passed to the runtime.
    void onPrepareForSleep(bool goingToSleep);
    void onPlasmaWorkspaceTargetPropertiesChanged(const QString& interfaceName, const QVariantMap& changedProperties,
                                                  const QStringList& invalidatedProperties);

private:
    // ─── bridge watchdog (bridgewatchdog.cpp) ────────────────────────────────
    // If the KWin effect has not registered as a compositor bridge within a
    // grace period after startup, window control is dead (drags and shortcuts
    // do nothing). On timeout the daemon logs a diagnostic warning and raises
    // a desktop notification. Stopped early once the bridge registers.
    // Single-shot.
    void warnCompositorBridgeMissing();
    // Log a "compositor bridge missing" warning and raise a desktop
    // notification. `diagnosis` carries a specific root cause (e.g. an effect
    // plugin built against a different KWin version) when one was identified;
    // an empty string falls back to the generic enable-the-effect guidance.
    void emitBridgeMissingWarning(const QString& diagnosis);

    // The clock the overlay QML animates against. plasmazonesd links the
    // org.phosphor.animation QML module, so it owns this and publishes it as
    // the module's default for the daemon's whole life, as the editor and the
    // settings app do. Declared before the runtime so it outlives the overlay
    // QML.
    PhosphorAnimation::QtQuickClockManager m_clockManager;

    // Declared before the hosts so it is destroyed after them: they borrow it.
    std::unique_ptr<EngineRuntime> m_runtime;

    // PlasmaZones' own settings, stored through the runtime's Settings.
    std::unique_ptr<HostSettings> m_hostSettings;

    // The host implementations the runtime reads through IWorkspaceHost
    // and IHostApps. Destroyed before the runtime, which stop() has already
    // released them from by then.
    std::unique_ptr<KWinWorkspaceHost> m_workspaceHost;
    std::unique_ptr<PlasmaZonesApps> m_apps;
    // The Phosphor shell's cheatsheet, over its local socket.
    std::unique_ptr<ShellCheatsheetBridge> m_shellCheatsheet;

    // Shared org.phosphor_works.Placement D-Bus host and its 15 adaptors.
    // Destroyed before the runtime and before every re-init(), while the
    // services the adaptors forward to are still alive.
    std::unique_ptr<PhosphorPlacementDBus::PlacementDBusHost> m_dbusHost;
    // Dual-socket placement IPC server (phosphor-placement and plasmazones).
    std::unique_ptr<DaemonIpcServer> m_ipcServer;

    QTimer m_bridgeWatchdogTimer;
    // Grace period (ms) for the KWin effect to register as a compositor bridge
    // after daemon startup. Comfortably longer than a healthy effect takes to
    // register (sub-second once KWin and the daemon's D-Bus name are both up),
    // even when the daemon starts before KWin during login, so a timeout means
    // a genuine failure, not a race.
    static constexpr int BridgeWatchdogTimeoutMs = 20000;

    /// Mirrors `plasma-workspace.target` ActiveState on the user-bus systemd.
    /// `true` = real session, `false` = phantom/inactive. Defaults to `true`
    /// (fail-open for non-systemd / headless). See `queryPlasmaWorkspaceState()`
    /// for the full rationale.
    bool m_plasmaWorkspaceActive = true;
    /// D-Bus object path for `plasma-workspace.target`, resolved by GetUnit.
    QString m_plasmaWorkspaceTargetPath;

    /// Remembered so ~Daemon can disconnect the logind PrepareForSleep
    /// subscription explicitly rather than relying on QDBusConnection's
    /// internal receiver-destroyed detection (which works, but leaves a dead
    /// entry in the connection's slot table for the rest of the session).
    bool m_prepareForSleepConnected = false;

    /// Set by stop() and at aboutToQuit; the watchdog and the systemd replies
    /// stay silent once it is.
    bool m_shuttingDown = false;
    bool m_aboutToQuitConnected = false;
    /// The notification that emitBridgeMissingWarning shows.
    EffectsNotification m_effectsNotification;
    /// Monitors ScreenSaver and logind lock state for IPC gating.
    std::unique_ptr<SessionLockMonitor> m_sessionLockMonitor;
};

} // namespace PlasmaZones
