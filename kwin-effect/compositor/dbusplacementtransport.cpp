// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "dbusplacementtransport.h"

#include <PhosphorProtocol/ClientHelpers.h>
#include <PhosphorProtocol/ServiceConstants.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QPointer>

namespace PlasmaZones {

DBusPlacementTransport::DBusPlacementTransport(QObject* owner)
    : m_owner(owner)
{
}

void DBusPlacementTransport::callAsync(QObject* context, const QString& interface, const QString& method,
                                       const QVariantList& args, ReplyCallback onReply, int timeoutMs)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(PhosphorProtocol::Service::Name,
                                                      PhosphorProtocol::Service::ObjectPath, interface, method);
    if (!args.isEmpty()) {
        msg.setArguments(args);
    }

    QDBusPendingCall pending = (timeoutMs >= 0) ? QDBusConnection::sessionBus().asyncCall(msg, timeoutMs)
                                                : QDBusConnection::sessionBus().asyncCall(msg);

    QObject* watcherParent = context ? context : m_owner;
    auto* watcher = new QDBusPendingCallWatcher(pending, watcherParent);
    QPointer<QObject> guard(context);

    QObject::connect(
        watcher, &QDBusPendingCallWatcher::finished, watcherParent,
        [guard, hasContext = (context != nullptr), onReply = std::move(onReply)](QDBusPendingCallWatcher* w) {
            w->deleteLater();
            if (hasContext && guard.isNull()) {
                return;
            }
            if (!onReply) {
                return;
            }
            const QDBusMessage replyMsg = w->reply();
            TransportReply tr;
            if (replyMsg.type() == QDBusMessage::ReplyMessage) {
                tr.ok = true;
                tr.values = replyMsg.arguments();
            } else {
                tr.ok = false;
                tr.errorName = replyMsg.errorName();
                tr.errorMessage = replyMsg.errorMessage();
            }
            onReply(tr);
        });
}

void DBusPlacementTransport::callFireAndForget(QObject* context, const QString& interface, const QString& method,
                                               const QVariantList& args, const QString& logContext)
{
    PhosphorProtocol::ClientHelpers::fireAndForget(context ? context : m_owner, interface, method, args, logContext);
}

void DBusPlacementTransport::sendOneWay(const QString& interface, const QString& method, const QVariantList& args)
{
    PhosphorProtocol::ClientHelpers::sendOneWay(interface, method, args);
}

bool DBusPlacementTransport::connectSignal(const QString& interface, const QString& signalName, QObject* receiver,
                                           const char* slot)
{
    return QDBusConnection::sessionBus().connect(PhosphorProtocol::Service::Name, PhosphorProtocol::Service::ObjectPath,
                                                 interface, signalName, receiver, slot);
}

void DBusPlacementTransport::disconnectSignal(const QString& interface, const QString& signalName, QObject* receiver,
                                              const char* slot)
{
    QDBusConnection::sessionBus().disconnect(PhosphorProtocol::Service::Name, PhosphorProtocol::Service::ObjectPath,
                                             interface, signalName, receiver, slot);
}

void DBusPlacementTransport::loadSettingAsync(QObject* context, const QString& name,
                                              std::function<void(const QVariant&)> onValue)
{
    PhosphorProtocol::ClientHelpers::loadSettingAsync(context ? context : m_owner, name, std::move(onValue));
}

} // namespace PlasmaZones
