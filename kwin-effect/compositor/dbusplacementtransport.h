// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "iplacementtransport.h"

namespace PlasmaZones {

/// Session-bus D-Bus implementation of IPlacementTransport for the KWin effect.
/// Uses QDBusMessage::createMethodCall + QDBusConnection::asyncCall exclusively
/// (no synchronous QDBusInterface introspection on the compositor thread).
class DBusPlacementTransport final : public IPlacementTransport
{
public:
    explicit DBusPlacementTransport(QObject* owner = nullptr);
    ~DBusPlacementTransport() override = default;

    void callAsync(QObject* context, const QString& interface, const QString& method, const QVariantList& args,
                   ReplyCallback onReply, int timeoutMs = -1) override;

    void callFireAndForget(QObject* context, const QString& interface, const QString& method, const QVariantList& args,
                           const QString& logContext = {}) override;

    void sendOneWay(const QString& interface, const QString& method, const QVariantList& args = {}) override;

    bool connectSignal(const QString& interface, const QString& signalName, QObject* receiver,
                       const char* slot) override;

    void disconnectSignal(const QString& interface, const QString& signalName, QObject* receiver,
                          const char* slot) override;

    void loadSettingAsync(QObject* context, const QString& name, std::function<void(const QVariant&)> onValue) override;

private:
    QObject* m_owner = nullptr;
};

} // namespace PlasmaZones
