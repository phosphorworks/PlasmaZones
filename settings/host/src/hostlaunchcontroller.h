// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorIpc/SingleInstanceSocket.h>

#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>
#include <memory>
#include <optional>

namespace Facet {

/// Owns the single-instance Unix socket of the settings host. The primary
/// process holds the lock and receives forwarded command-line arguments and
/// XDG activation tokens from later launches.
class HostLaunchController : public QObject
{
    Q_OBJECT

public:
    enum class AcquireResult {
        Primary,
        Forwarded,
        Failed,
    };
    Q_ENUM(AcquireResult)

    using Navigator = std::function<void(const QString& address)>;
    using ActivationHandler = std::function<void(const QString& activationToken)>;

    /// Returns the per-display socket path for @p appName from
    /// PhosphorIpc::IpcRouter::displaySocketPathForApp().
    [[nodiscard]] static QString defaultSocketPath(const QString& appName);

    /// Creates a launch controller bound to @p socketPath. Connects the
    /// SingleInstanceSocket::activated signal immediately so no forwarded
    /// launch is lost once the event loop runs.
    explicit HostLaunchController(const QString& socketPath, Navigator navigator = {}, QObject* parent = nullptr);
    ~HostLaunchController() override;

    /// Replaces the navigator callback that opens forwarded deep-link
    /// addresses. Delivers any activation that arrived before a navigator was
    /// attached.
    void setNavigator(Navigator navigator);

    /// Replaces the callback that raises the window with a forwarded XDG
    /// activation token. An empty handler restores the default QWindow raise.
    void setActivationHandler(ActivationHandler handler);

    /// Acquires the single-instance socket. When another process owns the
    /// socket, forwards @p arguments and @p activationToken and returns
    /// Forwarded. When forwarding fails, retries acquire() for @p retryWaitMs
    /// in case the previous instance is exiting.
    [[nodiscard]] AcquireResult acquireOrForward(const QStringList& arguments,
                                                 const QString& activationToken = QString(), int retryWaitMs = 5000);

Q_SIGNALS:
    /// Emitted in the primary instance after a secondary launch delivers valid
    /// arguments. @p address is empty when the launch names no page.
    void activationReceived(const QString& address, const QString& activationToken);

private:
    struct PendingActivation
    {
        QString address;
        QString activationToken;
    };

    void handleActivated(const QStringList& arguments, const QString& activationToken);
    void deliverActivation(const QString& address, const QString& activationToken);
    void raiseWindow(const QString& activationToken);

    QString m_socketPath;
    Navigator m_navigator;
    ActivationHandler m_activationHandler;
    std::optional<PendingActivation> m_pendingActivation;
    std::unique_ptr<PhosphorIpc::SingleInstanceSocket> m_singleInstance;
};

} // namespace Facet
