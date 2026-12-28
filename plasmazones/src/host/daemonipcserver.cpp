// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "host/daemonipcserver.h"

#include "common/engineruntimenamespace.h"
#include "version.h"

#include <PhosphorEngineRuntime/EngineRuntime.h>
#include <PhosphorEngineRuntime/LayoutService.h>
#include <PhosphorEngineRuntime/Logging.h>
#include <PhosphorIpc/IpcAccess.h>
#include <PhosphorIpc/IpcProtocol.h>
#include <PhosphorIpc/IpcRouter.h>
#include <PhosphorPlacementIpc/CompositorProcess.h>
#include <PhosphorPlacementIpc/Names.h>
#include <PhosphorPlacementIpc/PlacementIpcHost.h>

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QStringList>

#include <cstddef>
#include <sys/un.h>
#include <utility>

namespace PlasmaZones {

namespace {

const QString kAppSocketName = QStringLiteral("plasmazones");
const QString kDescriptorSocketName = QStringLiteral("plasmazones-fd");
const QString kRoleRouterLabel = QStringLiteral("role");
const QString kAppRouterLabel = QStringLiteral("app");

QString normalizeSocketPath(const QString& path)
{
    if (path.isEmpty()) {
        return {};
    }
    const QString cleaned = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    QString current = cleaned;
    QStringList tail;
    while (!current.isEmpty()) {
        const QFileInfo info(current);
        const QString canonical = info.canonicalFilePath();
        if (!canonical.isEmpty()) {
            QString resolved = canonical;
            for (auto it = tail.crbegin(); it != tail.crend(); ++it) {
                resolved = QDir(resolved).filePath(*it);
            }
            return QDir::cleanPath(resolved);
        }
        const QString parent = info.path();
        if (parent == current) {
            break;
        }
        tail.append(info.fileName());
        current = parent;
    }
    return cleaned;
}

bool socketPathFitsSunPath(const QString& path)
{
    constexpr std::size_t kMaxSunPath = sizeof(sockaddr_un::sun_path);
    const QByteArray target = QFile::encodeName(path);
    if (static_cast<std::size_t>(target.size()) >= kMaxSunPath) {
        return false;
    }
    // listenPrivately() binds <dir>/.ipc-XXXXXX/s before linking into place.
    const QByteArray privateSocket =
        QFile::encodeName(QFileInfo(path).absolutePath()) + QByteArrayLiteral("/.ipc-XXXXXX/s");
    return static_cast<std::size_t>(privateSocket.size()) < kMaxSunPath;
}

bool sameSocketPath(const QString& first, const QString& second)
{
    if (first.isEmpty() || second.isEmpty()) {
        return false;
    }
    if (!QFileInfo(first).isAbsolute() || !QFileInfo(second).isAbsolute()) {
        return false;
    }
    return first == second || normalizeSocketPath(first) == normalizeSocketPath(second);
}

bool runtimeHasRequiredServices(const PhosphorEngineRuntime::EngineRuntime* runtime)
{
    return runtime && runtime->tilingService() && runtime->scrollingService() && runtime->screenManager()
        && runtime->layoutService() && runtime->layoutManager() && runtime->windowTracker() && runtime->windowRegistry()
        && runtime->controlService() && runtime->settings() && runtime->ruleService();
}

} // namespace

QString defaultPlacementRoleSocketPath()
{
    return PhosphorPlacementIpc::roleSocketPath();
}

QString defaultPlacementAppSocketPath()
{
    return PhosphorIpc::IpcRouter::displaySocketPathForApp(kAppSocketName);
}

QString defaultPlacementDescriptorSocketPath()
{
    return PhosphorIpc::IpcRouter::displaySocketPath(kDescriptorSocketName);
}

std::function<bool(qint64 pid)> defaultPlacementCompositorCheck()
{
    return PhosphorPlacementIpc::waylandCompositorCheck();
}

QString defaultPlacementHostVersion()
{
    if (!VERSION_STRING.isEmpty()) {
        return VERSION_STRING;
    }
    return QCoreApplication::applicationVersion();
}

DaemonIpcServer::DaemonIpcServer(Options options, QObject* parent)
    : QObject(parent)
    , m_options(std::move(options))
    , m_locked(m_options.initialLocked)
{
}

DaemonIpcServer::~DaemonIpcServer()
{
    stop();
}

bool DaemonIpcServer::start(PhosphorEngineRuntime::EngineRuntime* runtime)
{
    stop();

    if (!runtimeHasRequiredServices(runtime)) {
        qCWarning(lcDaemon) << "DaemonIpcServer: cannot start without an initialized EngineRuntime";
        return false;
    }

    if (m_options.roleSocketPath.isEmpty() && m_options.appSocketPath.isEmpty()) {
        qCWarning(lcDaemon) << "DaemonIpcServer: neither role nor app IPC socket path is configured";
        return false;
    }

    // Connect before constructing PlacementIpcHost so routers stop and unlink
    // sockets before the host closes targets during EngineRuntime teardown.
    m_servicesClosingConnection = connect(
        runtime, &PhosphorEngineRuntime::EngineRuntime::servicesClosing, this,
        [this]() {
            stop();
        },
        Qt::DirectConnection);

    const quint64 generation = ++m_generation;

    PhosphorPlacementIpc::HostOptions hostOptions;
    hostOptions.mode = PhosphorPlacementIpc::HostOptions::Mode::ExternalBridge;
    hostOptions.hostName = m_options.hostName;
    hostOptions.hostVersion =
        m_options.hostVersion.isEmpty() ? QCoreApplication::applicationVersion() : m_options.hostVersion;
    hostOptions.isCompositor = m_options.isCompositor;
    if (!m_options.descriptorSocketPath.isEmpty()) {
        const QFileInfo descInfo(m_options.descriptorSocketPath);
        if (!descInfo.isAbsolute()) {
            qCWarning(lcDaemon) << "DaemonIpcServer: refusing non-absolute descriptor socket path:"
                                << m_options.descriptorSocketPath;
        } else if (!socketPathFitsSunPath(m_options.descriptorSocketPath)) {
            qCWarning(lcDaemon) << "DaemonIpcServer: refusing overlong descriptor socket path:"
                                << m_options.descriptorSocketPath;
        } else if (sameSocketPath(m_options.descriptorSocketPath, m_options.roleSocketPath)
                   || sameSocketPath(m_options.descriptorSocketPath, m_options.appSocketPath)) {
            qCWarning(lcDaemon) << "DaemonIpcServer: refusing descriptor socket path colliding with IPC router:"
                                << m_options.descriptorSocketPath;
        } else if (!descInfo.dir().mkpath(QStringLiteral("."))) {
            qCWarning(lcDaemon) << "DaemonIpcServer: failed to create parent directory for descriptor socket:"
                                << m_options.descriptorSocketPath;
        } else {
            hostOptions.descriptorSocket = m_options.descriptorSocketPath;
            m_descriptorSocketPath = m_options.descriptorSocketPath;
        }
    }
    if (m_options.quit) {
        hostOptions.quit = [self = QPointer<DaemonIpcServer>(this), generation, quit = m_options.quit]() {
            if (!self || self->m_generation != generation) {
                return;
            }
            // Flush pending replies (including daemon.quit's own response) before
            // handing shutdown to the host callback.
            self->stop(PhosphorIpc::IpcRouter::StopMode::Flush);
            quit();
        };
    }
    if (m_options.supportReport) {
        hostOptions.supportReport = m_options.supportReport;
    }

    m_host = std::make_unique<PhosphorPlacementIpc::PlacementIpcHost>(runtime, std::move(hostOptions));
    connect(m_host.get(), &PhosphorPlacementIpc::PlacementIpcHost::compositorBridgeRegistered, this,
            &DaemonIpcServer::compositorBridgeRegistered);
    connect(m_host.get(), &PhosphorPlacementIpc::PlacementIpcHost::compositorBridgeDisconnected, this,
            &DaemonIpcServer::compositorBridgeDisconnected);
    m_host->setSessionLocked(m_locked);

    if (!m_options.roleSocketPath.isEmpty()) {
        m_roleRouter = startRouter(kRoleRouterLabel, m_options.roleSocketPath);
    }

    if (!m_options.appSocketPath.isEmpty()) {
        if (m_roleRouter && sameSocketPath(m_options.roleSocketPath, m_options.appSocketPath)) {
            qCDebug(lcDaemon) << "DaemonIpcServer: app socket matches role socket, binding one router at"
                              << m_options.roleSocketPath;
        } else {
            m_appRouter = startRouter(kAppRouterLabel, m_options.appSocketPath);
        }
    }

    if (!m_roleRouter && !m_appRouter) {
        stop();
        return false;
    }

    return true;
}

void DaemonIpcServer::startWhenReady(PhosphorEngineRuntime::EngineRuntime* runtime)
{
    stop();
    if (!runtime || !runtime->layoutService()) {
        qCWarning(lcDaemon) << "DaemonIpcServer: cannot wait for a runtime that is not initialized";
        return;
    }
    m_servicesClosingConnection = connect(
        runtime, &PhosphorEngineRuntime::EngineRuntime::servicesClosing, this,
        [this]() {
            stop();
        },
        Qt::DirectConnection);
    // Queued, because the signal can come in the middle of EngineRuntime::start(). A stop() after the signal changes
    // the generation.
    m_readyConnection = connect(
        runtime->layoutService(), &PhosphorEngineRuntime::LayoutService::daemonReady, this,
        [this, runtime = QPointer(runtime), generation = m_generation]() {
            if (runtime && generation == m_generation) {
                Q_EMIT startedWhenReady(start(runtime));
            }
        },
        Qt::QueuedConnection);
}

void DaemonIpcServer::stop()
{
    stop(PhosphorIpc::IpcRouter::StopMode::Abort);
}

void DaemonIpcServer::stop(PhosphorIpc::IpcRouter::StopMode mode, int flushTimeoutMs)
{
    ++m_generation;

    QObject::disconnect(m_readyConnection);
    if (m_servicesClosingConnection) {
        QObject::disconnect(m_servicesClosingConnection);
        m_servicesClosingConnection = {};
    }

    if (m_host) {
        // Unregister while routers are still open so releaseAll() can write
        // UNAVAILABLE error frames and unregisterTarget() can close subscriptions
        // before StopMode::Flush drains pending writes.
        m_host->unregister();
    }
    if (m_appRouter) {
        m_appRouter->stop(mode, flushTimeoutMs);
    }
    if (m_roleRouter) {
        m_roleRouter->stop(mode, flushTimeoutMs);
    }

    m_appRouter.reset();
    m_roleRouter.reset();
    m_host.reset();
    m_descriptorSocketPath.clear();
}

void DaemonIpcServer::setSessionLocked(bool locked)
{
    m_locked = locked;
    if (m_host) {
        m_host->setSessionLocked(locked);
    }
}

QString DaemonIpcServer::roleSocketPath() const
{
    return m_roleRouter ? m_roleRouter->socketPath() : QString();
}

QString DaemonIpcServer::appSocketPath() const
{
    return m_appRouter ? m_appRouter->socketPath() : QString();
}

QString DaemonIpcServer::descriptorSocketPath() const
{
    return m_host ? m_descriptorSocketPath : QString();
}

bool DaemonIpcServer::isRoleListening() const
{
    return m_roleRouter && !m_roleRouter->socketPath().isEmpty();
}

bool DaemonIpcServer::isAppListening() const
{
    return m_appRouter && !m_appRouter->socketPath().isEmpty();
}

bool DaemonIpcServer::isSessionLocked() const
{
    return m_host ? m_host->isSessionLocked() : m_locked;
}

PhosphorPlacementIpc::CompositorBridgeInfo DaemonIpcServer::compositorBridge() const
{
    return m_host ? m_host->compositorBridge() : PhosphorPlacementIpc::CompositorBridgeInfo{};
}

std::unique_ptr<PhosphorIpc::IpcRouter> DaemonIpcServer::startRouter(const QString& label, const QString& socketPath)
{
    const QFileInfo info(socketPath);
    if (!info.isAbsolute()) {
        qCWarning(lcDaemon) << "DaemonIpcServer: refusing non-absolute" << label << "socket path:" << socketPath;
        return nullptr;
    }
    if (!info.dir().mkpath(QStringLiteral("."))) {
        qCWarning(lcDaemon) << "DaemonIpcServer: failed to create parent directory for" << label
                            << "socket:" << socketPath;
        return nullptr;
    }

    auto router = std::make_unique<PhosphorIpc::IpcRouter>();
    // Install access control and register targets before start() binds the
    // socket so no client can connect ahead of lock enforcement.
    router->setAccessCheck([host = QPointer<PhosphorPlacementIpc::PlacementIpcHost>(m_host.get())](
                               const PhosphorIpc::IpcCallInfo& call) -> PhosphorIpc::IpcAccess {
        if (!host) {
            return {.kind = PhosphorIpc::IpcAccess::Kind::Deny,
                    .code = QString::fromLatin1(PhosphorIpc::ErrorCode::SessionLocked),
                    .message = QStringLiteral("the placement host is not available")};
        }
        return host->checkAccess(call);
    });

    if (!m_host->registerOn(*router)) {
        qCWarning(lcDaemon) << "DaemonIpcServer: failed to register placement targets on" << label << "router";
        return nullptr;
    }

    if (!router->start(socketPath)) {
        qCWarning(lcDaemon) << "DaemonIpcServer: failed to bind" << label << "socket at" << socketPath;
        return nullptr;
    }

    qCInfo(lcDaemon) << "DaemonIpcServer: listening on" << label << "socket" << socketPath;
    return router;
}

} // namespace PlasmaZones
