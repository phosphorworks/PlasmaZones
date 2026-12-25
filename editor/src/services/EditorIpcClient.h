// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorIpc/IpcClient.h>

#include <QJsonArray>
#include <QLatin1StringView>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QtCore/qtclasshelpermacros.h>
#include <QtTypes>

#include <functional>
#include <memory>

namespace PhosphorIpc {
class IpcReconnectingClient;
} // namespace PhosphorIpc

namespace PlasmaZones {

/// Shared asynchronous IPC client for the layout editor.
///
/// Wraps one PhosphorIpc::IpcReconnectingClient over
/// PhosphorPlacementIpc::roleSocketPath() (or an injected socket path for
/// isolated tests). Every call is asynchronous and never blocks the GUI thread.
class EditorIpcClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool connected READ isConnected NOTIFY connectedChanged)

public:
    using Callback = std::function<void(const PhosphorIpc::IpcReply&)>;

    static constexpr int DefaultTimeoutMs = 5000;
    static constexpr int InitialSettleTimeoutMs = 2500;

    /// Connects to PhosphorPlacementIpc::roleSocketPath() once start() runs.
    explicit EditorIpcClient(QObject* parent = nullptr);
    /// Connects to @p socketPath once start() runs. An empty path disables
    /// connecting so calls fail asynchronously with NOT_CONNECTED.
    explicit EditorIpcClient(QString socketPath, QObject* parent = nullptr);
    ~EditorIpcClient() override;
    Q_DISABLE_COPY_MOVE(EditorIpcClient)

    void start();
    void stop();

    [[nodiscard]] bool isConnected() const;
    [[nodiscard]] bool hasInitialResult() const;
    [[nodiscard]] QString socketPath() const;

    [[nodiscard]] int subscribe(QLatin1StringView target, QLatin1StringView signalName);
    [[nodiscard]] int subscribe(const QString& target, const QString& signalName);
    void unsubscribe(int handle);

    /// Calls @p target.@p fn asynchronously. If @p context is non-null and is
    /// destroyed before the reply arrives, @p callback is skipped.
    qint64 call(QLatin1StringView target, QLatin1StringView fn, const QJsonArray& args, const QObject* context,
                Callback callback, int timeoutMs = DefaultTimeoutMs);
    qint64 call(const QString& target, const QString& fn, const QJsonArray& args, const QObject* context,
                Callback callback, int timeoutMs = DefaultTimeoutMs);

Q_SIGNALS:
    void connectedChanged(bool connected);
    void ready();
    void disconnected(const QString& reason);
    /// Emitted once per start() cycle when the initial connection attempt
    /// finishes (ready, disconnected, or settlement timeout).
    void initialSettled();
    void eventReceived(const QString& target, const QString& signalName, const QJsonArray& args);

private:
    void setConnected(bool connected);
    void markInitialSettled();

    QString m_socketPath;
    std::unique_ptr<PhosphorIpc::IpcReconnectingClient> m_client;
    QTimer m_initialSettleTimer;
    bool m_started = false;
    bool m_connected = false;
    bool m_initialSettled = false;
};

} // namespace PlasmaZones
