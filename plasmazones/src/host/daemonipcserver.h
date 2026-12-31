// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorIpc/IpcRouter.h>
#include <PhosphorPlacementIpc/PlacementIpcHost.h>

#include <QFuture>
#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QtTypes>
#include <QtCore/qtclasshelpermacros.h>

#include <functional>
#include <memory>

namespace PhosphorEngineRuntime {
class EngineRuntime;
class WindowTracker;
} // namespace PhosphorEngineRuntime

namespace PlasmaZones {

class CompositorWindowScreens;

[[nodiscard]] QString defaultPlacementRoleSocketPath();
[[nodiscard]] QString defaultPlacementAppSocketPath();
[[nodiscard]] QString defaultPlacementDescriptorSocketPath();
[[nodiscard]] QString defaultPlacementWindowScreenSocketPath();
[[nodiscard]] std::function<bool(qint64 pid)> defaultPlacementCompositorCheck();
[[nodiscard]] QString defaultPlacementHostVersion();

/**
 * @brief Socket and host configuration for DaemonIpcServer.
 *
 * Defaults select the phosphor-placement role socket and the plasmazones
 * application socket. The host starts locked until the lock monitor settles.
 */
struct DaemonIpcServerOptions
{
    using QuitCallback = std::function<void()>;
    using SupportReportCallback = std::function<QFuture<QString>(int sinceMinutes)>;
    using CompositorCheck = std::function<bool(qint64 pid)>;

    QString roleSocketPath = defaultPlacementRoleSocketPath();
    QString appSocketPath = defaultPlacementAppSocketPath();
    QString descriptorSocketPath = defaultPlacementDescriptorSocketPath();
    QString hostName = QStringLiteral("plasmazones");
    QString hostVersion = defaultPlacementHostVersion();
    bool initialLocked = true;
    /// Predicate identifying the compositor process allowed to call target `bridge`.
    CompositorCheck isCompositor = defaultPlacementCompositorCheck();
    /// Invoked from the event loop after daemon.quit() answers and routers flush.
    QuitCallback quit = {};
    /// Async support report provider for daemon.report(sinceMinutes).
    SupportReportCallback supportReport = {};
    /// Compositor-private socket for authoritative per-window host screen reports.
    QString windowScreenSocketPath = defaultPlacementWindowScreenSocketPath();
};

/**
 * @brief Hosts PlacementIpcHost over the role and application IPC sockets.
 *
 * Binds both routers after EngineRuntime is ready so every accepted connection
 * reaches a ready engine. Enforces session lock checks on each router and
 * unlinks both sockets on stop() or EngineRuntime::servicesClosing.
 */
class DaemonIpcServer : public QObject
{
    Q_OBJECT

public:
    using Options = DaemonIpcServerOptions;

    explicit DaemonIpcServer(Options options = {}, QObject* parent = nullptr);
    ~DaemonIpcServer() override;
    Q_DISABLE_COPY_MOVE(DaemonIpcServer)

    /// Start PlacementIpcHost and bind configured routers after runtime starts.
    [[nodiscard]] bool start(PhosphorEngineRuntime::EngineRuntime* runtime);

    /// Start the server from the event loop when the runtime says that it is ready. Call it after
    /// EngineRuntime::init() and before EngineRuntime::start(). The runtime is ready later than that when the first
    /// list of the desktops comes late. stop() ends the wait, and so does the end of the runtime.
    void startWhenReady(PhosphorEngineRuntime::EngineRuntime* runtime);

    /// Stop listening routers immediately, unlink sockets, and unregister PlacementIpcHost.
    void stop();
    /// Stop listening routers using the given StopMode, unlink sockets, and unregister PlacementIpcHost.
    void stop(PhosphorIpc::IpcRouter::StopMode mode,
              int flushTimeoutMs = PhosphorIpc::IpcRouter::DefaultFlushTimeoutMs);

    /// Forward session lock updates to PlacementIpcHost.
    void setSessionLocked(bool locked);

    [[nodiscard]] QString roleSocketPath() const;
    [[nodiscard]] QString appSocketPath() const;
    [[nodiscard]] QString descriptorSocketPath() const;
    [[nodiscard]] QString windowScreenSocketPath() const;
    [[nodiscard]] bool isRoleListening() const;
    [[nodiscard]] bool isAppListening() const;
    [[nodiscard]] bool isWindowScreenListening() const;
    [[nodiscard]] bool isSessionLocked() const;
    [[nodiscard]] PhosphorPlacementIpc::CompositorBridgeInfo compositorBridge() const;

Q_SIGNALS:
    /// The start that startWhenReady() waited for took place. @p isListening is what start() returned.
    void startedWhenReady(bool isListening);
    /// Forwarded from PlacementIpcHost when an external compositor registers via bridge.open().
    void compositorBridgeRegistered(const QString& name, const QString& version, const QStringList& capabilities);
    /// Forwarded from PlacementIpcHost when the registered external compositor disconnects or is released.
    void compositorBridgeDisconnected();

private:
    [[nodiscard]] std::unique_ptr<PhosphorIpc::IpcRouter> startRouter(const QString& label, const QString& socketPath);
    [[nodiscard]] std::unique_ptr<PhosphorIpc::IpcRouter> startWindowScreenRouter(const QString& socketPath);

    Options m_options;
    bool m_locked = true;
    quint64 m_generation = 0;
    QString m_descriptorSocketPath;
    QPointer<PhosphorEngineRuntime::WindowTracker> m_windowTracker;
    QMetaObject::Connection m_servicesClosingConnection;
    QMetaObject::Connection m_readyConnection;
    QMetaObject::Connection m_windowDisappearedConnection;
    std::unique_ptr<CompositorWindowScreens> m_windowScreens;
    std::unique_ptr<PhosphorPlacementIpc::PlacementIpcHost> m_host;
    std::unique_ptr<PhosphorIpc::IpcRouter> m_roleRouter;
    std::unique_ptr<PhosphorIpc::IpcRouter> m_appRouter;
    std::unique_ptr<PhosphorIpc::IpcRouter> m_windowScreenRouter;
    QSet<quint64> m_compositorWindowScreenConnections;
};

} // namespace PlasmaZones
