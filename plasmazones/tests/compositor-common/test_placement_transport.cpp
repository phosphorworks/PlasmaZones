// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "compositor/iplacementtransport.h"

#include <QCoreApplication>
#include <QMetaObject>
#include <QPointer>
#include <QStringList>
#include <QTest>

using namespace PlasmaZones;

namespace TestPlacementTransportSupport {

/// Minimal in-process mock implementing IPlacementTransport with queued
/// signal-before-reply delivery to verify the transport contract.
class MockQueuedTransport final : public QObject, public IPlacementTransport
{
    Q_OBJECT

public:
    using Handler =
        std::function<TransportReply(const QString& interface, const QString& method, const QVariantList& args)>;

    explicit MockQueuedTransport(QObject* parent = nullptr)
        : QObject(parent)
    {
    }

    void setHandler(Handler h)
    {
        m_handler = std::move(h);
    }

    /// Emit a simulated runtime signal queued on the event loop (as an
    /// in-process bridge must do so signals emitted during a call land before
    /// the call's reply).
    void emitQueuedSignal(const QString& signalName, const QString& payload)
    {
        QMetaObject::invokeMethod(
            this,
            [this, signalName, payload]() {
                Q_EMIT signalDispatched(signalName, payload);
            },
            Qt::QueuedConnection);
    }

    void callAsync(QObject* context, const QString& interface, const QString& method, const QVariantList& args,
                   ReplyCallback onReply, int /*timeoutMs*/ = -1) override
    {
        TransportReply reply;
        if (m_handler) {
            reply = m_handler(interface, method, args);
        }
        QPointer<QObject> guard(context);
        const bool hasContext = (context != nullptr);
        QMetaObject::invokeMethod(
            this,
            [guard, hasContext, onReply = std::move(onReply), reply = std::move(reply)]() {
                if (hasContext && guard.isNull()) {
                    return;
                }
                if (onReply) {
                    onReply(reply);
                }
            },
            Qt::QueuedConnection);
    }

    void callFireAndForget(QObject* /*context*/, const QString& interface, const QString& method,
                           const QVariantList& args, const QString& /*logContext*/ = {}) override
    {
        fireAndForgetLog.append(interface + QLatin1Char('.') + method);
        Q_UNUSED(args)
    }

    void sendOneWay(const QString& interface, const QString& method, const QVariantList& args = {}) override
    {
        oneWayLog.append(interface + QLatin1Char('.') + method);
        Q_UNUSED(args)
    }

    bool connectSignal(const QString& /*interface*/, const QString& /*signalName*/, QObject* receiver,
                       const char* slot) override
    {
        return connect(this, SIGNAL(signalDispatched(QString, QString)), receiver, slot);
    }

    void disconnectSignal(const QString& /*interface*/, const QString& /*signalName*/, QObject* receiver,
                          const char* slot) override
    {
        disconnect(this, SIGNAL(signalDispatched(QString, QString)), receiver, slot);
    }

    void loadSettingAsync(QObject* context, const QString& name, std::function<void(const QVariant&)> onValue) override
    {
        callAsync(context, QStringLiteral("Settings"), QStringLiteral("getSetting"), {name},
                  [onValue = std::move(onValue)](const TransportReply& r) {
                      if (r.ok && r.count() > 0 && onValue) {
                          onValue(r.values.at(0));
                      }
                  });
    }

    QStringList fireAndForgetLog;
    QStringList oneWayLog;

Q_SIGNALS:
    void signalDispatched(const QString& signalName, const QString& payload);

private:
    Handler m_handler;
};

class SignalRecorder final : public QObject
{
    Q_OBJECT

public:
    QStringList* events = nullptr;

public Q_SLOTS:
    void onSignal(const QString& name, const QString& payload)
    {
        if (events) {
            events->append(QStringLiteral("signal:") + name + QLatin1Char(':') + payload);
        }
    }
};

} // namespace TestPlacementTransportSupport

using TestPlacementTransportSupport::MockQueuedTransport;
using TestPlacementTransportSupport::SignalRecorder;

class TestPlacementTransport : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void signalsArriveBeforeReplyAndNeverReenterSynchronously()
    {
        MockQueuedTransport transport;
        QStringList events;

        SignalRecorder recorder;
        recorder.events = &events;
        QVERIFY(transport.connectSignal(QStringLiteral("WindowDrag"), QStringLiteral("dragStateChanged"), &recorder,
                                        SLOT(onSignal(QString, QString))));

        transport.setHandler([&](const QString&, const QString& method, const QVariantList&) {
            // Simulate EngineRuntime emitting a signal synchronously during
            // endDrag before returning its reply.
            transport.emitQueuedSignal(QStringLiteral("windowSnapped"), method);
            TransportReply reply;
            reply.ok = true;
            reply.values = {100, 200, 800, 600, true};
            return reply;
        });

        QObject ctx;
        transport.callAsync(&ctx, QStringLiteral("WindowDrag"), QStringLiteral("endDrag"), {},
                            [&](const TransportReply& reply) {
                                QVERIFY(reply.ok);
                                QCOMPARE(reply.count(), 5);
                                QCOMPARE(reply.argAt<int>(0), 100);
                                QCOMPARE(reply.argAt<int>(1), 200);
                                QCOMPARE(reply.argAt<int>(2), 800);
                                QCOMPARE(reply.argAt<int>(3), 600);
                                QCOMPARE(reply.argAt<bool>(4), true);
                                events.append(QStringLiteral("reply:endDrag"));
                            });

        // Must NOT have re-entered synchronously inside callAsync().
        QVERIFY(events.isEmpty());
        events.append(QStringLiteral("afterCall"));

        QCoreApplication::processEvents();

        QCOMPARE(events,
                 QStringList({QStringLiteral("afterCall"), QStringLiteral("signal:windowSnapped:endDrag"),
                              QStringLiteral("reply:endDrag")}));
    }

    void destroyedContextSuppressesCallback()
    {
        MockQueuedTransport transport;
        transport.setHandler([](const QString&, const QString&, const QVariantList&) {
            TransportReply reply;
            reply.ok = true;
            reply.values = {true};
            return reply;
        });

        bool called = false;
        auto* ctx = new QObject();
        transport.callAsync(ctx, QStringLiteral("WindowTracking"), QStringLiteral("queryWindowFloating"),
                            {QStringLiteral("w1")}, [&](const TransportReply&) {
                                called = true;
                            });
        delete ctx;

        QCoreApplication::processEvents();
        QVERIFY(!called);
    }

    void loadSettingAsyncExtractsValue()
    {
        MockQueuedTransport transport;
        transport.setHandler([](const QString&, const QString&, const QVariantList& args) {
            TransportReply reply;
            reply.ok = true;
            reply.values = {QVariant(args.value(0).toString() + QStringLiteral("=ok"))};
            return reply;
        });

        QString received;
        QObject ctx;
        transport.loadSettingAsync(&ctx, QStringLiteral("animationDuration"), [&](const QVariant& v) {
            received = v.toString();
        });
        QCoreApplication::processEvents();
        QCOMPARE(received, QStringLiteral("animationDuration=ok"));
    }
};

QTEST_GUILESS_MAIN(TestPlacementTransport)
#include "test_placement_transport.moc"
