// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QString>
#include <QVariant>
#include <QVariantList>

#include <functional>

#ifdef QT_DBUS_LIB
#include <QDBusArgument>
#include <QDBusVariant>
#endif

namespace PlasmaZones {

/// Flat value reply returned by IPlacementTransport::callAsync().
/// Carries positional return arguments as plain QVariants without exposing
/// D-Bus watcher or message types to callers.
struct TransportReply
{
    bool ok = false;
    QVariantList values;
    QString errorMessage;

    int count() const noexcept
    {
        return static_cast<int>(values.size());
    }

    template<typename T>
    T argAt(int index, T fallback = {}) const
    {
        if (index < 0 || index >= values.size()) {
            return fallback;
        }
        const QVariant& raw = values.at(index);
#ifdef QT_DBUS_LIB
        if (raw.userType() == qMetaTypeId<QDBusVariant>()) {
            const QVariant inner = raw.value<QDBusVariant>().variant();
            if (inner.userType() == qMetaTypeId<QDBusArgument>()) {
                return qdbus_cast<T>(inner);
            }
            return inner.value<T>();
        }
        if (raw.userType() == qMetaTypeId<QDBusArgument>()) {
            return qdbus_cast<T>(raw);
        }
#endif
        return raw.value<T>();
    }
};

/// Abstract asynchronous transport between a compositor host and the placement
/// engine runtime.
///
/// Under KWin, DBusPlacementTransport implements this over the session D-Bus
/// (all calls asynchronous, never using synchronous QDBusInterface). An
/// in-process compositor implements the same boundary against EngineRuntime's
/// services directly.
///
/// Ordering contract (critical for shared handler state machines):
///   - Signals emitted by the runtime during a call (for example beginDrag or
///     endDrag) MUST be delivered before that call's ReplyCallback runs.
///   - ReplyCallback MUST always run asynchronously (queued on the event loop),
///     never synchronously inside callAsync(), so callers are never re-entered
///     mid-call.
///   - If @p context is non-null and destroyed before the reply arrives,
///     @p onReply MUST NOT be invoked.
class IPlacementTransport
{
public:
    virtual ~IPlacementTransport() = default;

    using ReplyCallback = std::function<void(const TransportReply&)>;

    /// Send an asynchronous call and invoke @p onReply when it completes.
    /// @p timeoutMs < 0 uses the transport's default timeout.
    virtual void callAsync(QObject* context, const QString& interface, const QString& method, const QVariantList& args,
                           ReplyCallback onReply, int timeoutMs = -1) = 0;

    /// Send an asynchronous call whose reply is discarded, logging any transport
    /// failure under @p logContext.
    virtual void callFireAndForget(QObject* context, const QString& interface, const QString& method,
                                   const QVariantList& args, const QString& logContext = {}) = 0;

    /// Send a one-way notification expecting no reply.
    virtual void sendOneWay(const QString& interface, const QString& method, const QVariantList& args = {}) = 0;

    /// Subscribe @p receiver/@p slot to a runtime signal on @p interface.
    virtual bool connectSignal(const QString& interface, const QString& signalName, QObject* receiver,
                               const char* slot) = 0;

    /// Unsubscribe @p receiver/@p slot from a runtime signal on @p interface.
    virtual void disconnectSignal(const QString& interface, const QString& signalName, QObject* receiver,
                                  const char* slot) = 0;

    /// Convenience wrapper for loading a single setting via Settings.getSetting.
    virtual void loadSettingAsync(QObject* context, const QString& name,
                                  std::function<void(const QVariant&)> onValue) = 0;
};

} // namespace PlasmaZones
