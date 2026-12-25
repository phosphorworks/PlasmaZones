// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "EditorIpcClient.h"

#include <PhosphorIpc/IpcReconnectingClient.h>
#include <PhosphorPlacementIpc/Names.h>

#include <QMetaObject>
#include <QPointer>

#include <utility>

namespace PlasmaZones {

EditorIpcClient::EditorIpcClient(QObject* parent)
    : EditorIpcClient(PhosphorPlacementIpc::roleSocketPath(), parent)
{
}

EditorIpcClient::EditorIpcClient(QString socketPath, QObject* parent)
    : QObject(parent)
    , m_socketPath(std::move(socketPath))
{
    if (m_socketPath.isEmpty()) {
        m_initialSettled = true;
        return;
    }
    m_initialSettleTimer.setSingleShot(true);
    m_initialSettleTimer.setInterval(InitialSettleTimeoutMs);
    connect(&m_initialSettleTimer, &QTimer::timeout, this, &EditorIpcClient::markInitialSettled);

    m_client = std::make_unique<PhosphorIpc::IpcReconnectingClient>(m_socketPath, this);
    connect(m_client.get(), &PhosphorIpc::IpcReconnectingClient::ready, this, [this] {
        setConnected(true);
        markInitialSettled();
        Q_EMIT ready();
    });
    connect(m_client.get(), &PhosphorIpc::IpcReconnectingClient::disconnected, this, [this](const QString& reason) {
        setConnected(false);
        markInitialSettled();
        Q_EMIT disconnected(reason);
    });
    connect(m_client.get(), &PhosphorIpc::IpcReconnectingClient::eventReceived, this, &EditorIpcClient::eventReceived);
}

EditorIpcClient::~EditorIpcClient()
{
    m_initialSettleTimer.stop();
    if (m_client) {
        m_client->disconnect(this);
        m_client->stop();
    }
}

void EditorIpcClient::start()
{
    if (!m_client || m_started) {
        return;
    }
    m_started = true;
    m_initialSettled = false;
    m_initialSettleTimer.start();
    m_client->start();
}

void EditorIpcClient::stop()
{
    m_initialSettleTimer.stop();
    if (m_client) {
        m_client->stop();
    }
    m_started = false;
    m_initialSettled = m_socketPath.isEmpty();
    setConnected(false);
}

bool EditorIpcClient::isConnected() const
{
    return m_connected;
}

bool EditorIpcClient::hasInitialResult() const
{
    return m_initialSettled;
}

QString EditorIpcClient::socketPath() const
{
    return m_socketPath;
}

int EditorIpcClient::subscribe(QLatin1StringView target, QLatin1StringView signalName)
{
    return subscribe(QString(target), QString(signalName));
}

int EditorIpcClient::subscribe(const QString& target, const QString& signalName)
{
    return m_client ? m_client->subscribe(target, signalName) : 0;
}

void EditorIpcClient::unsubscribe(int handle)
{
    if (m_client && handle != 0) {
        m_client->unsubscribe(handle);
    }
}

qint64 EditorIpcClient::call(QLatin1StringView target, QLatin1StringView fn, const QJsonArray& args,
                             const QObject* context, Callback callback, int timeoutMs)
{
    return call(QString(target), QString(fn), args, context, std::move(callback), timeoutMs);
}

qint64 EditorIpcClient::call(const QString& target, const QString& fn, const QJsonArray& args, const QObject* context,
                             Callback callback, int timeoutMs)
{
    auto guarded = [hasContext = (context != nullptr), guard = QPointer<const QObject>(context),
                    cb = std::move(callback)](const PhosphorIpc::IpcReply& reply) {
        if (hasContext && guard.isNull()) {
            return;
        }
        if (cb) {
            cb(reply);
        }
    };

    if (!m_client) {
        PhosphorIpc::IpcReply reply;
        reply.errorCode = QString::fromLatin1(PhosphorIpc::ClientErrorCode::NotConnected);
        reply.errorMessage = QStringLiteral("the client has no socket path");
        reply.fromClient = true;
        QMetaObject::invokeMethod(
            this,
            [fnCb = std::move(guarded), reply = std::move(reply)] {
                fnCb(reply);
            },
            Qt::QueuedConnection);
        return 0;
    }

    return m_client->call(target, fn, args, std::move(guarded), timeoutMs);
}

void EditorIpcClient::setConnected(bool connected)
{
    if (m_connected == connected) {
        return;
    }
    m_connected = connected;
    Q_EMIT connectedChanged(m_connected);
}

void EditorIpcClient::markInitialSettled()
{
    m_initialSettleTimer.stop();
    if (m_initialSettled) {
        return;
    }
    m_initialSettled = true;
    Q_EMIT initialSettled();
}

} // namespace PlasmaZones
