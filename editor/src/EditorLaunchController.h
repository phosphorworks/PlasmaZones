// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "EditorCommandLine.h"

#include <PhosphorIpc/SingleInstanceSocket.h>

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

#include <functional>
#include <memory>
#include <optional>

namespace PlasmaZones {

class EditorController;

/// Owns the editor's single-instance Unix socket and launch-argument dispatch.
///
/// The primary instance holds the socket lock and parses forwarded arguments
/// with EditorCommandLine. It applies those options to EditorController and
/// raises the editor window with any forwarded XDG activation token.
class EditorLaunchController : public QObject
{
    Q_OBJECT

public:
    enum class AcquireResult {
        Primary,
        Forwarded,
        Failed,
    };
    Q_ENUM(AcquireResult)

    using LaunchHandler = std::function<void(const EditorLaunchOptions& options)>;
    using ScreenResolver = std::function<QString()>;
    using ActivationHandler = std::function<void(const QString& activationToken)>;

    /// Returns the per-display socket path for plasmazones-editor from
    /// PhosphorIpc::IpcRouter::displaySocketPathForApp().
    [[nodiscard]] static QString defaultSocketPath();

    /// Creates a launch controller bound to @p socketPath. Connects the
    /// SingleInstanceSocket::activated signal immediately so no forwarded
    /// launch is lost once the event loop runs.
    explicit EditorLaunchController(const QString& socketPath, EditorController* controller = nullptr,
                                    QObject* parent = nullptr);
    ~EditorLaunchController() override;

    /// Attaches the editor controller that receives applied launch options.
    /// Delivers any activation that arrived before a controller was attached.
    void setController(EditorController* controller);

    /// Replaces the launch callback used when no EditorController is attached,
    /// or to observe normalized launch options in tests.
    void setLaunchHandler(LaunchHandler handler);

    /// Replaces the screen resolver invoked when a forwarded launch omits
    /// --screen. Defaults to PhosphorScreens::ScreenResolver::effectiveScreenAtCursor().
    void setScreenResolver(ScreenResolver resolver);

    /// Replaces the callback that raises the window with a forwarded XDG
    /// activation token. An empty handler restores the default QWindow raise.
    void setActivationHandler(ActivationHandler handler);

    /// Acquires the single-instance socket. When another process owns the
    /// socket, forwards @p arguments and @p activationToken and returns
    /// Forwarded. When forwarding fails, retries acquire() for @p retryWaitMs
    /// in case the previous instance is exiting.
    [[nodiscard]] AcquireResult acquireOrForward(const QStringList& arguments,
                                                 const QString& activationToken = QString(), int retryWaitMs = 5000);

    /// Applies normalized launch options to the attached handler or controller.
    void applyLaunchOptions(const EditorLaunchOptions& options);

private:
    struct PendingActivation
    {
        EditorLaunchOptions options;
        QString activationToken;
    };

    void handleActivated(const QStringList& arguments, const QString& activationToken);
    void deliverActivation(const EditorLaunchOptions& options, const QString& activationToken);
    void raiseWindow(const QString& activationToken);

    QString m_socketPath;
    QPointer<EditorController> m_controller;
    LaunchHandler m_launchHandler;
    ScreenResolver m_screenResolver;
    ActivationHandler m_activationHandler;
    std::optional<PendingActivation> m_pendingActivation;
    std::unique_ptr<PhosphorIpc::SingleInstanceSocket> m_singleInstance;
};

} // namespace PlasmaZones
