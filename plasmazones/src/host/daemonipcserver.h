// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorIpc/IpcRouter.h>

#include <QFuture>
#include <QMetaObject>
#include <QObject>
#include <QString>
#include <QtCore/qtclasshelpermacros.h>

#include <functional>
#include <memory>

namespace PhosphorEngineRuntime {
class EngineRuntime;
} // namespace PhosphorEngineRuntime

namespace PhosphorPlacementIpc {
class PlacementIpcHost;
} // namespace PhosphorPlacementIpc

namespace PlasmaZones {

[[nodiscard]] QString defaultPlacementRoleSocketPath();
[[nodiscard]] QString defaultPlacementAppSocketPath();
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

    QString roleSocketPath = defaultPlacementRoleSocketPath();
    QString appSocketPath = defaultPlacementAppSocketPath();
    QString hostName = QStringLiteral("plasmazones");
    QString hostVersion = defaultPlacementHostVersion();
    bool initialLocked = true;
    /// Invoked from the event loop after daemon.quit() answers and routers flush.
    QuitCallback quit = {};
    /// Async support report provider for daemon.report(sinceMinutes).
    SupportReportCallback supportReport = {};
};

/**
 * @brief Hosts PlacementIpcHost over the role and application IPC sockets.
 *
 * Binds both routers after EngineRuntime starts so every accepted connection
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

    /// Stop listening routers immediately, unlink sockets, and unregister PlacementIpcHost.
    void stop();
    /// Stop listening routers using the given StopMode, unlink sockets, and unregister PlacementIpcHost.
    void stop(PhosphorIpc::IpcRouter::StopMode mode,
              int flushTimeoutMs = PhosphorIpc::IpcRouter::DefaultFlushTimeoutMs);

    /// Forward session lock updates to PlacementIpcHost.
    void setSessionLocked(bool locked);

    [[nodiscard]] QString roleSocketPath() const;
    [[nodiscard]] QString appSocketPath() const;
    [[nodiscard]] bool isRoleListening() const;
    [[nodiscard]] bool isAppListening() const;
    [[nodiscard]] bool isSessionLocked() const;

private:
    [[nodiscard]] std::unique_ptr<PhosphorIpc::IpcRouter> startRouter(const QString& label, const QString& socketPath);

    Options m_options;
    bool m_locked = true;
    quint64 m_generation = 0;
    QMetaObject::Connection m_servicesClosingConnection;
    std::unique_ptr<PhosphorPlacementIpc::PlacementIpcHost> m_host;
    std::unique_ptr<PhosphorIpc::IpcRouter> m_roleRouter;
    std::unique_ptr<PhosphorIpc::IpcRouter> m_appRouter;
};

} // namespace PlasmaZones
