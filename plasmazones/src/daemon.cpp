// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// plasmazonesd's side of the engine runtime: the bus name and object, the
// bindings of the runtime's services, the KWin plugin's protocol endpoints and
// the host implementations. The bridge watchdog is in bridgewatchdog.cpp and
// the plasma-workspace.target probe in plasmaworkspace.cpp.

#include "daemon.h"
#include "common/engineruntimenamespace.h"

#include "common/hostsettings.h"
#include <PhosphorEngineRuntime/Settings.h>
#include <PhosphorEngineRuntime/EngineRuntime.h>
#include "core/platform/supportreport.h"
#include "host/daemonipcserver.h"
#include "host/kwinsurfacepresentation.h"
#include "host/kwinworkspacehost.h"
#include "host/plasmazonesapps.h"
#include "host/sessionlockmonitor.h"
#include "host/shellcheatsheetbridge.h"
#include "host/waylandidlesource.h"

#include <PhosphorPlacementDBus/CompositorBridgeAdaptor.h>
#include <PhosphorPlacementDBus/PlacementDBusHost.h>

#include <PhosphorEngineRuntime/Logging.h>

#include <PhosphorAnimation/PhosphorCurve.h>
#include <PhosphorLayer/defaults/PhosphorWaylandTransport.h>
#include <PhosphorProtocol/ServiceConstants.h>
#include <PhosphorScreens/PlasmaPanelSource.h>
#include <PhosphorShortcuts/Factory.h>
#include <PhosphorShortcuts/IBackend.h>
#include <PhosphorWorkspaces/Plasma/Backends.h>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QGuiApplication>
#include <QtConcurrent>

namespace PlasmaZones {

namespace {
const QString Login1Service = QStringLiteral("org.freedesktop.login1");
const QString Login1Path = QStringLiteral("/org/freedesktop/login1");
const QString Login1ManagerInterface = QStringLiteral("org.freedesktop.login1.Manager");
const QString PrepareForSleepSignal = QStringLiteral("PrepareForSleep");

/// plasmazonesd's overlays are wlr-layer-shell surfaces, and its panels,
/// virtual desktops and activities are Plasma's and KWin's.
EngineRuntime::Platform kwinSessionPlatform()
{
    EngineRuntime::Platform platform;
    platform.layerShell = std::make_unique<PhosphorLayer::PhosphorWaylandTransport>();
    platform.presentation = std::make_unique<KWinSurfacePresentation>();
    platform.panels = std::make_unique<PhosphorScreens::PlasmaPanelSource>();
    platform.desktops = PhosphorWorkspaces::Plasma::createVirtualDesktopBackend();
    platform.activities = PhosphorWorkspaces::Plasma::createActivityBackend();
    // KGlobalAccel on Plasma, the portal or the session-bus fallback
    // elsewhere: PhosphorShortcuts reads the session.
    // ext-idle-notify-v1 through PhosphorServiceIdle, or none where the
    // compositor does not offer it.
    platform.idleSource = &WaylandIdleSource::create;
    // PhosphorCurve's default lives in the org.phosphor.animation QML module
    // this binary links, so the runtime hands its curve registry here.
    platform.publishCurveRegistry = &PhosphorAnimation::PhosphorCurve::setDefaultRegistry;
    platform.shortcutBackends = [] {
        return PhosphorShortcuts::createBackend(PhosphorShortcuts::BackendHint::Auto, nullptr);
    };
    return platform;
}
} // namespace

Daemon::Daemon(QObject* parent)
    : QObject(parent)
    , m_runtime(std::make_unique<EngineRuntime>(kwinSessionPlatform()))
    , m_hostSettings(std::make_unique<HostSettings>(m_runtime->settings()))
    , m_workspaceHost(std::make_unique<KWinWorkspaceHost>(m_runtime->shortcutManager(), m_runtime->settings(),
                                                          m_hostSettings.get()))
    , m_apps(std::make_unique<PlasmaZonesApps>())
    , m_shellCheatsheet(std::make_unique<ShellCheatsheetBridge>())
    , m_ipcServer(std::make_unique<DaemonIpcServer>(DaemonIpcServerOptions{
          .quit =
              [this]() {
                  requestQuit();
              },
          .supportReport =
              [this](int sinceMinutes) {
                  return generateSupportReport(sinceMinutes);
              },
      }))
    , m_effectsNotification(&PlasmaZonesApps::openDesktopEffects)
    , m_sessionLockMonitor(std::make_unique<SessionLockMonitor>())
{
    m_ipcServer->setSessionLocked(m_sessionLockMonitor->isLocked());
    connect(m_sessionLockMonitor.get(), &SessionLockMonitor::lockedChanged, m_ipcServer.get(),
            &DaemonIpcServer::setSessionLocked);
    connect(m_ipcServer.get(), &DaemonIpcServer::compositorBridgeRegistered, this,
            [this](const QString&, const QString&, const QStringList&) {
                m_bridgeWatchdogTimer.stop();
            });
    // The overlay QML loads in start(), after this.
    PhosphorAnimation::QtQuickClockManager::setDefaultManager(&m_clockManager);
    m_runtime->setWorkspaceHost(m_workspaceHost.get());
    // The KWin host's two preferences are PlasmaZones' own settings: the
    // runtime hears of a change through the host's report.
    for (const auto changed :
         {&HostSettings::workspacesManageKWinPerOutputChanged, &HostSettings::workspacesRebindKWinShortcutsChanged}) {
        connect(m_hostSettings.get(), changed, m_runtime.get(), &EngineRuntime::workspaceHostPreferencesChanged);
    }
    m_runtime->setHostApps(m_apps.get());
    m_runtime->setShellCheatsheet(m_shellCheatsheet.get());

    // Direct: the runtime's stop() emits this mid-teardown and relies on the
    // withdrawal having happened by the time the emit returns.
    connect(m_runtime.get(), &EngineRuntime::servicesClosing, this, &Daemon::withdrawFromBus, Qt::DirectConnection);

    m_bridgeWatchdogTimer.setSingleShot(true);
    connect(&m_bridgeWatchdogTimer, &QTimer::timeout, this, &Daemon::warnCompositorBridgeMissing);

    // System sleep/resume via logind, so the runtime can restart its shader
    // clock after a wake instead of handing the first frame the whole suspend
    // as its delta. The connect result is kept so ~Daemon can disconnect.
    m_prepareForSleepConnected = QDBusConnection::systemBus().connect(
        Login1Service, Login1Path, Login1ManagerInterface, PrepareForSleepSignal, this, SLOT(onPrepareForSleep(bool)));
    if (!m_prepareForSleepConnected) {
        qCDebug(lcDaemon) << "PrepareForSleep D-Bus signal subscription failed (logind not available?):"
                          << "shader-timer restart on resume will not run";
    }
}

Daemon::~Daemon()
{
    if (m_prepareForSleepConnected) {
        QDBusConnection::systemBus().disconnect(Login1Service, Login1Path, Login1ManagerInterface,
                                                PrepareForSleepSignal, this, SLOT(onPrepareForSleep(bool)));
        m_prepareForSleepConnected = false;
    }
    stop();
    // Reset m_dbusHost explicitly before releasing the runtime's host borrows
    // and tearing down the runtime services it forwards to.
    deleteBindings();
    // The runtime stops in its own destructor too; release its borrows of the
    // hosts first, which are destroyed before it.
    m_runtime->setWorkspaceHost(nullptr);
    m_runtime->setHostApps(nullptr);
    m_runtime->setShellCheatsheet(nullptr);
    PhosphorAnimation::QtQuickClockManager::setDefaultManager(nullptr);
}

bool Daemon::init()
{
    // The runtime deletes and rebuilds its services on every init(), so the
    // previous cycle's bindings go first: they forward to those services.
    deleteBindings();
    if (!m_runtime->init()) {
        return false;
    }
    createBindings();
    return registerDBusService();
}

void Daemon::start()
{
    m_shuttingDown = false;
    // Connected once, so a stop() -> start() cycle does not stack it.
    if (qGuiApp && !m_aboutToQuitConnected) {
        connect(qGuiApp, &QGuiApplication::aboutToQuit, this, [this]() {
            m_shuttingDown = true;
        });
        m_aboutToQuitConnected = true;
    }

    // Detect phantom plasma-restore sessions via systemd's user bus. See
    // queryPlasmaWorkspaceState() for the full rationale.
    queryPlasmaWorkspaceState();
    m_sessionLockMonitor->start();

    m_runtime->start();
    if (m_ipcServer) {
        m_ipcServer->setSessionLocked(m_sessionLockMonitor->isLocked());
        if (!m_ipcServer->start(m_runtime.get())) {
            qCWarning(lcDaemon) << "Daemon: placement IPC server did not bind any socket";
        }
    }

    // Arm the compositor-bridge registration watchdog. See
    // BridgeWatchdogTimeoutMs for the grace-period rationale. Skip if the
    // effect already registered during init().
    if (!hasRegisteredCompositorBridge()) {
        m_bridgeWatchdogTimer.start(BridgeWatchdogTimeoutMs);
    }
}

void Daemon::stop()
{
    m_shuttingDown = true;
    // A late watchdog fire is harmless (it returns on m_shuttingDown), but
    // every other piece of this teardown severs explicitly rather than
    // relying on an invariant.
    m_bridgeWatchdogTimer.stop();
    m_sessionLockMonitor->stop();
    releasePlasmaWorkspaceSubscription();
    // The runtime releases the shortcut grabs and the dynamic workspaces, then
    // emits servicesClosing (withdrawFromBus) before it detaches anything.
    m_runtime->stop();
    if (m_ipcServer) {
        m_ipcServer->stop();
    }
}

bool Daemon::isSessionLocked() const
{
    return m_sessionLockMonitor ? m_sessionLockMonitor->isLocked() : true;
}

void Daemon::onPrepareForSleep(bool goingToSleep)
{
    m_runtime->prepareForSleep(goingToSleep);
}

void Daemon::withdrawFromBus()
{
    // Stop IPC sockets ahead of releasing the bus name so a replacing daemon
    // never collides with lingering sockets and no late call reaches teardown.
    if (m_ipcServer) {
        m_ipcServer->stop();
    }
    // Release the bus name only now. The runtime's stop() has released the
    // shortcut grabs and torn the dynamic workspaces down before emitting,
    // and both must reach kglobalacceld and KWin ahead of anything a
    // --replace or bus-activated successor sends once it owns the name (see
    // EngineRuntime::stop()). And no late call may land in the teardown the
    // runtime runs after this.
    if (m_dbusHost) {
        QDBusConnection bus = QDBusConnection::sessionBus();
        m_dbusHost->unregisterFromBus(bus, /*unregisterServiceName=*/true);
    }
}

void Daemon::requestQuit()
{
    // Warning, not info: matches the --replace and signal shutdown logs in main.cpp.
    qCWarning(lcDaemon) << "Shutdown requested over placement IPC (daemon.quit)";
    QCoreApplication::quit();
}

bool Daemon::hasRegisteredCompositorBridge() const
{
    return (m_ipcServer && m_ipcServer->compositorBridge().registered) || (m_runtime && m_runtime->hasCompositor())
        || (m_dbusHost && m_dbusHost->compositorBridge() && m_dbusHost->compositorBridge()->isBridgeRegistered());
}

QFuture<QString> Daemon::generateSupportReport(int sinceMinutes) const
{
    if (m_shuttingDown) {
        return {};
    }
    EngineRuntime* const runtime = m_runtime.get();
    if (!runtime || !runtime->screenManager() || !runtime->layoutManager() || !runtime->autotileEngine()) {
        return {};
    }
    auto snapshot =
        SupportReport::collectSnapshot(runtime->screenManager(), runtime->layoutManager(), runtime->autotileEngine(),
                                       runtime->scrollEngine(), runtime->screenModeRouter());
    if (m_ipcServer) {
        const PhosphorPlacementIpc::CompositorBridgeInfo ipcBridge = m_ipcServer->compositorBridge();
        if (ipcBridge.registered) {
            snapshot.hasBridgeInfo = true;
            snapshot.bridgeRegistered = true;
            snapshot.bridgeName = ipcBridge.name;
            snapshot.bridgeVersion = ipcBridge.version;
            snapshot.bridgeCapabilities = ipcBridge.capabilities;
        }
    }
    if (!snapshot.bridgeRegistered && m_dbusHost && m_dbusHost->compositorBridge()) {
        const auto* bridge = m_dbusHost->compositorBridge();
        snapshot.hasBridgeInfo = true;
        snapshot.bridgeRegistered = bridge->isBridgeRegistered();
        snapshot.bridgeName = bridge->bridgeName();
        snapshot.bridgeVersion = bridge->bridgeVersion();
        snapshot.bridgeCapabilities = bridge->bridgeCapabilities();
    }
    return QtConcurrent::run([snapshot = std::move(snapshot), sinceMinutes]() {
        return SupportReport::generateFromSnapshot(snapshot, sinceMinutes);
    });
}

void Daemon::deleteBindings()
{
    if (m_ipcServer) {
        m_ipcServer->stop();
    }
    m_dbusHost.reset();
}

void Daemon::createBindings()
{
    EngineRuntime* const rt = m_runtime.get();
    m_hostSettings->registerWith(rt->settingsService());

    PhosphorPlacementDBus::HostOptions options;
    options.mode = PhosphorPlacementDBus::HostMode::ExternalBridge;
    options.supportReportProvider = [this](int sinceMinutes) {
        return generateSupportReport(sinceMinutes);
    };

    m_dbusHost = std::make_unique<PhosphorPlacementDBus::PlacementDBusHost>(rt, std::move(options));
    // PlacementDBusHost already notifies EngineRuntime::compositorConnected()
    // before emitting externalBridgeRegistered. Only stop the watchdog here.
    connect(m_dbusHost.get(), &PhosphorPlacementDBus::PlacementDBusHost::externalBridgeRegistered, this,
            [this](const QString&, const QString&, const QStringList&) {
                m_bridgeWatchdogTimer.stop();
            });
}

bool Daemon::registerDBusService()
{
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        qCCritical(lcDaemon) << "Session D-Bus: cannot connect, daemon cannot function";
        return false;
    }

    if (!m_dbusHost || !m_dbusHost->registerOnBus(bus, /*registerServiceName=*/true)) {
        return false;
    }

    qCInfo(lcDaemon) << "D-Bus service registered service=" << PhosphorProtocol::Service::Name
                     << "path=" << PhosphorProtocol::Service::ObjectPath;
    return true;
}

} // namespace PlasmaZones
