// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "EditorLaunchController.h"

#include "EditorController.h"
#include "common/plasmazoneslogging.h"

#include <PhosphorIpc/IpcRouter.h>
#include <PhosphorScreens/Resolver.h>

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QWindow>

#include <utility>

namespace PlasmaZones {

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

QString EditorLaunchController::defaultSocketPath()
{
    return PhosphorIpc::IpcRouter::displaySocketPathForApp(QStringLiteral("plasmazones-editor"));
}

EditorLaunchController::EditorLaunchController(const QString& socketPath, EditorController* controller, QObject* parent)
    : QObject(parent)
    , m_socketPath(socketPath)
    , m_controller(controller)
    , m_screenResolver([]() {
        return PhosphorScreens::ScreenResolver::effectiveScreenAtCursor();
    })
    , m_singleInstance(std::make_unique<PhosphorIpc::SingleInstanceSocket>(socketPath))
{
    connect(m_singleInstance.get(), &PhosphorIpc::SingleInstanceSocket::activated, this,
            &EditorLaunchController::handleActivated);
}

EditorLaunchController::~EditorLaunchController() = default;

void EditorLaunchController::setController(EditorController* controller)
{
    m_controller = controller;
    if ((m_controller || m_launchHandler) && m_pendingActivation) {
        const PendingActivation pending = *std::exchange(m_pendingActivation, std::nullopt);
        deliverActivation(pending.options, pending.activationToken);
    }
}

void EditorLaunchController::setLaunchHandler(LaunchHandler handler)
{
    m_launchHandler = std::move(handler);
    if ((m_controller || m_launchHandler) && m_pendingActivation) {
        const PendingActivation pending = *std::exchange(m_pendingActivation, std::nullopt);
        deliverActivation(pending.options, pending.activationToken);
    }
}

void EditorLaunchController::setScreenResolver(ScreenResolver resolver)
{
    m_screenResolver = std::move(resolver);
}

void EditorLaunchController::setActivationHandler(ActivationHandler handler)
{
    m_activationHandler = std::move(handler);
}

EditorLaunchController::AcquireResult
EditorLaunchController::acquireOrForward(const QStringList& arguments, const QString& activationToken, int retryWaitMs)
{
    if (m_socketPath.startsWith(QLatin1Char('/'))) {
        const QDir parentDir = QFileInfo(m_socketPath).dir();
        if (!parentDir.exists() && !parentDir.mkpath(QStringLiteral("."))) {
            qCWarning(lcEditor) << "Cannot create parent directory for single-instance socket:" << parentDir.path();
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

void EditorLaunchController::applyLaunchOptions(const EditorLaunchOptions& options)
{
    const EditorLaunchOptions normalized = normalizeEditorLaunchOptions(options);
    const bool templateLaunch = normalized.newTemplate || !normalized.templateId.isEmpty();
    if (templateLaunch && (!options.layoutId.isEmpty() || options.createNew)) {
        qCWarning(lcEditor) << "Launch combined template and layout shapes. The template shape wins.";
    }

    if (m_launchHandler) {
        m_launchHandler(normalized);
        return;
    }
    if (m_controller) {
        m_controller->requestLaunch(normalized.screenId, normalized.layoutId, normalized.createNew, normalized.preview,
                                    normalized.templateId, normalized.newTemplate);
    }
}

void EditorLaunchController::handleActivated(const QStringList& arguments, const QString& activationToken)
{
    EditorCommandLine commandLine;
    if (!commandLine.parse(arguments)) {
        qCWarning(lcEditor) << "Ignoring invalid forwarded editor arguments:" << commandLine.errorText();
        return;
    }
    if (commandLine.isHelpOrVersion()) {
        qCWarning(lcEditor) << "Ignoring forwarded --help or --version request.";
        return;
    }

    EditorLaunchOptions parsed = commandLine.options();
    if (parsed.screenId.isEmpty() && m_screenResolver) {
        parsed.screenId = m_screenResolver();
    }

    if (!m_controller && !m_launchHandler) {
        m_pendingActivation = PendingActivation{parsed, activationToken};
        return;
    }
    deliverActivation(parsed, activationToken);
}

void EditorLaunchController::deliverActivation(const EditorLaunchOptions& options, const QString& activationToken)
{
    applyLaunchOptions(options);
    // When applyLaunchOptions() queues a screen remap, pass the activation
    // token to EditorController so the recreated Wayland surface receives it.
    if (!m_activationHandler && m_controller && m_controller->hasPendingWindowRemap()) {
        m_controller->setPendingActivationToken(activationToken);
        return;
    }
    raiseWindow(activationToken);
}

void EditorLaunchController::raiseWindow(const QString& activationToken)
{
    if (m_activationHandler) {
        m_activationHandler(activationToken);
        return;
    }
    raiseVisibleWindow(activationToken);
}

} // namespace PlasmaZones
