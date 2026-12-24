// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "hostlaunchcontroller.h"

#include "hostcommandline.h"
#include "hostlogging.h"

#include <PhosphorIpc/IpcRouter.h>

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QWindow>

#include <utility>

namespace Facet {

namespace {

void raiseVisibleWindow(const QString& activationToken)
{
    if (!qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
        return;
    }
    QWindow* target = nullptr;
    QWindow* fallback = nullptr;
    for (QWindow* window : QGuiApplication::topLevelWindows()) {
        if (!window || !window->isVisible()) {
            continue;
        }
        if (window->type() == Qt::Window && !window->transientParent()) {
            target = window;
            break;
        }
        if (!fallback) {
            fallback = window;
        }
    }
    if (!target) {
        target = fallback;
    }
    if (!target) {
        return;
    }
    // Qt Wayland reads XDG_ACTIVATION_TOKEN during requestActivate(). Clear it
    // afterward so later child processes do not inherit a stale token.
    const QByteArray token = activationToken.toUtf8();
    if (!token.isEmpty()) {
        qputenv("XDG_ACTIVATION_TOKEN", token);
    }
    target->raise();
    target->requestActivate();
    if (!token.isEmpty()) {
        qunsetenv("XDG_ACTIVATION_TOKEN");
    }
}

} // namespace

QString HostLaunchController::defaultSocketPath(const QString& appName)
{
    return PhosphorIpc::IpcRouter::displaySocketPathForApp(appName);
}

HostLaunchController::HostLaunchController(const QString& socketPath, Navigator navigator, QObject* parent)
    : QObject(parent)
    , m_socketPath(socketPath)
    , m_navigator(std::move(navigator))
    , m_singleInstance(std::make_unique<PhosphorIpc::SingleInstanceSocket>(socketPath))
{
    connect(m_singleInstance.get(), &PhosphorIpc::SingleInstanceSocket::activated, this,
            &HostLaunchController::handleActivated);
}

HostLaunchController::~HostLaunchController() = default;

void HostLaunchController::setNavigator(Navigator navigator)
{
    m_navigator = std::move(navigator);
    if (m_navigator && m_pendingActivation) {
        const PendingActivation pending = *std::exchange(m_pendingActivation, std::nullopt);
        deliverActivation(pending.address, pending.activationToken);
    }
}

void HostLaunchController::setActivationHandler(ActivationHandler handler)
{
    m_activationHandler = std::move(handler);
}

HostLaunchController::AcquireResult
HostLaunchController::acquireOrForward(const QStringList& arguments, const QString& activationToken, int retryWaitMs)
{
    if (m_socketPath.startsWith(QLatin1Char('/'))) {
        const QDir parentDir = QFileInfo(m_socketPath).dir();
        if (!parentDir.exists() && !parentDir.mkpath(QStringLiteral("."))) {
            qCWarning(lcHost) << "Cannot create parent directory for single-instance socket:" << parentDir.path();
        }
    }

    using Result = PhosphorIpc::SingleInstanceSocket::Result;
    Result result = m_singleInstance->acquire();
    if (result == Result::Secondary) {
        if (m_singleInstance->activate(arguments, activationToken)) {
            return AcquireResult::Forwarded;
        }
        result = m_singleInstance->acquire(retryWaitMs);
    }
    if (result == Result::Primary) {
        return AcquireResult::Primary;
    }
    return AcquireResult::Failed;
}

void HostLaunchController::handleActivated(const QStringList& arguments, const QString& activationToken)
{
    HostCommandLine commandLine(QString{});
    if (!commandLine.parse(arguments)) {
        qCWarning(lcHost) << "Ignoring invalid forwarded settings arguments:" << commandLine.errorText();
        return;
    }
    if (commandLine.isHelpOrVersion()) {
        qCWarning(lcHost) << "Ignoring forwarded --help or --version request.";
        return;
    }

    const QString address = commandLine.address();
    if (!m_navigator) {
        m_pendingActivation = PendingActivation{address, activationToken};
        return;
    }
    deliverActivation(address, activationToken);
}

void HostLaunchController::deliverActivation(const QString& address, const QString& activationToken)
{
    if (!address.isEmpty() && m_navigator) {
        m_navigator(address);
    }
    raiseWindow(activationToken);
    Q_EMIT activationReceived(address, activationToken);
}

void HostLaunchController::raiseWindow(const QString& activationToken)
{
    if (m_activationHandler) {
        m_activationHandler(activationToken);
        return;
    }
    raiseVisibleWindow(activationToken);
}

} // namespace Facet
