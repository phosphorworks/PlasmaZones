// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "host/daemonipcserver.h"

#include "common/engineruntimenamespace.h"
#include "version.h"

#include <PhosphorEngineRuntime/EngineRuntime.h>
#include <PhosphorEngineRuntime/Logging.h>
#include <PhosphorIpc/IpcAccess.h>
#include <PhosphorIpc/IpcProtocol.h>
#include <PhosphorIpc/IpcRouter.h>
#include <PhosphorPlacementIpc/Names.h>
#include <PhosphorPlacementIpc/PlacementIpcHost.h>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QPointer>

#include <utility>

namespace PlasmaZones {

namespace {

const QString kAppSocketName = QStringLiteral("plasmazones");
const QString kRoleRouterLabel = QStringLiteral("role");
const QString kAppRouterLabel = QStringLiteral("app");

QString normalizeSocketPath(const QString& path)
{
    if (path.isEmpty()) {
        return {};
    }
    const QString cleaned = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    const QFileInfo cleanedInfo(cleaned);
    const QString canonicalParent = cleanedInfo.dir().canonicalPath();
    if (!canonicalParent.isEmpty()) {
        return QDir(canonicalParent).filePath(cleanedInfo.fileName());
    }
    return cleaned;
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

void DaemonIpcServer::stop()
{
    stop(PhosphorIpc::IpcRouter::StopMode::Abort);
}

void DaemonIpcServer::stop(PhosphorIpc::IpcRouter::StopMode mode, int flushTimeoutMs)
{
    ++m_generation;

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
