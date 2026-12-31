// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_effects_notification.cpp
 * @brief The notification that the KWin effect does not run, and its button.
 *
 * The test owns org.freedesktop.Notifications on its private bus, on a
 * connection of its own, as a notification server does.
 */

#include "common/engineruntimenamespace.h"
#include "host/desktopnotification.h"
#include "host/effectsnotification.h"
#include "host/plasmazonesapps.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <QVariantMap>
#include <QScopeGuard>

#include <memory>

using namespace PlasmaZones;

namespace {
const QString kService = QStringLiteral("org.freedesktop.Notifications");
const QString kPath = QStringLiteral("/org/freedesktop/Notifications");
const QString kPeer = QStringLiteral("notification-server");
constexpr uint kId = 42;
} // namespace

class NotificationServer : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")

public:
    int shown = 0;
    QString body;
    QStringList actions;

public Q_SLOTS:
    uint Notify(const QString& app, uint replaces, const QString& icon, const QString& summary, const QString& text,
                const QStringList& buttons, const QVariantMap& hints, int timeout)
    {
        Q_UNUSED(app)
        Q_UNUSED(replaces)
        Q_UNUSED(icon)
        Q_UNUSED(summary)
        Q_UNUSED(hints)
        Q_UNUSED(timeout)
        ++shown;
        body = text;
        actions = buttons;
        return kId;
    }
};

/// Counts the markers that arrive on the connection of the class under test.
class MarkerCounter : public QObject
{
    Q_OBJECT

public:
    int count = 0;

public Q_SLOTS:
    void onActionInvoked(uint id, const QString& action)
    {
        Q_UNUSED(action)
        count += id == 0 ? 1 : 0;
    }
};

class TestEffectsNotification : public QObject
{
    Q_OBJECT

private:
    /// Reports a button as the server does. A marker with the id 0, which no
    /// notification has, follows on the same connection. When the marker is
    /// here, the class under test had the press.
    void press(uint id, const QString& action)
    {
        const int before = m_markers->count;
        const auto send = [](uint number, const QString& key) {
            QDBusMessage signal = QDBusMessage::createSignal(kPath, kService, QStringLiteral("ActionInvoked"));
            signal << number << key;
            return QDBusConnection(kPeer).send(signal);
        };
        QVERIFY(send(id, action));
        QVERIFY(send(0, QStringLiteral("marker")));
        QTRY_COMPARE(m_markers->count, before + 1);
    }

private Q_SLOTS:
    void init()
    {
        m_server = std::make_unique<NotificationServer>();
        QDBusConnection peer = QDBusConnection::connectToBus(QDBusConnection::SessionBus, kPeer);
        QVERIFY(peer.isConnected());
        QVERIFY(peer.registerObject(kPath, m_server.get(), QDBusConnection::ExportAllSlots));
        QVERIFY(peer.registerService(kService));
        m_markers = std::make_unique<MarkerCounter>();
        QVERIFY(QDBusConnection::sessionBus().connect(kService, kPath, kService, QStringLiteral("ActionInvoked"),
                                                      m_markers.get(), SLOT(onActionInvoked(uint, QString))));
    }

    void cleanup()
    {
        QDBusConnection(kPeer).unregisterService(kService);
        QDBusConnection::disconnectFromBus(kPeer);
        m_markers.reset();
        m_server.reset();
    }

    void theButtonOpensDesktopEffects()
    {
        int opened = 0;
        EffectsNotification notification([&opened] {
            ++opened;
            return true;
        });
        notification.show(QString());
        QTRY_COMPARE(m_server->shown, 1);
        // The actions are pairs of a key and the text of the button.
        QCOMPARE(m_server->actions.size(), 2);
        const QString key = m_server->actions.at(0);

        // A button of another application, and another action of this one.
        press(kId + 1, key);
        press(kId, QStringLiteral("default"));
        QCOMPARE(opened, 0);

        press(kId, key);
        QCOMPARE(opened, 1);
    }

    /// A diagnosis names a cause that the page cannot repair.
    void aDiagnosisHasNoButton()
    {
        int opened = 0;
        EffectsNotification notification([&opened] {
            ++opened;
            return true;
        });
        notification.show(QStringLiteral("Reinstall PlasmaZones."));
        QTRY_COMPARE(m_server->shown, 1);
        QCOMPARE(m_server->body, QStringLiteral("Reinstall PlasmaZones."));
        QVERIFY(m_server->actions.isEmpty());
        press(kId, QStringLiteral("open-effects"));
        QCOMPARE(opened, 0);
    }

    /// The function that the daemon gives to the notification starts the page
    /// of System Settings. A systemd-run of the test records its arguments.
    void desktopEffectsIsThePageOfSystemSettings()
    {
        QTemporaryDir bin;
        QTemporaryDir runtimeDir;
        QVERIFY(bin.isValid());
        QVERIFY(runtimeDir.isValid());
        QVERIFY(QDir(runtimeDir.path()).mkpath(QStringLiteral("systemd")));
        QFile privateSocket(QDir(runtimeDir.path()).filePath(QStringLiteral("systemd/private")));
        QVERIFY(privateSocket.open(QIODevice::WriteOnly));
        privateSocket.close();

        const QString record = bin.filePath(QStringLiteral("arguments"));
        QFile fake(bin.filePath(QStringLiteral("systemd-run")));
        QVERIFY(fake.open(QIODevice::WriteOnly));
        fake.write("#!/bin/sh\necho \"$*\" > '" + QFile::encodeName(record) + "'\n");
        fake.close();
        QVERIFY(fake.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));

        const bool hadPath = qEnvironmentVariableIsSet("PATH");
        const QByteArray path = qgetenv("PATH");
        const bool hadRuntimeDir = qEnvironmentVariableIsSet("XDG_RUNTIME_DIR");
        const QByteArray savedRuntimeDir = qgetenv("XDG_RUNTIME_DIR");
        const auto restore = qScopeGuard([hadPath, &path, hadRuntimeDir, &savedRuntimeDir] {
            if (hadPath) {
                qputenv("PATH", path);
            } else {
                qunsetenv("PATH");
            }
            if (hadRuntimeDir) {
                qputenv("XDG_RUNTIME_DIR", savedRuntimeDir);
            } else {
                qunsetenv("XDG_RUNTIME_DIR");
            }
        });
        // Only this directory, so that no real program can start.
        qputenv("PATH", QFile::encodeName(bin.path()));
        qputenv("XDG_RUNTIME_DIR", QFile::encodeName(runtimeDir.path()));

        QVERIFY(PlasmaZonesApps::openDesktopEffects());
        const auto arguments = [&record] {
            QFile file(record);
            return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed() : QByteArray();
        };
        QTRY_COMPARE(arguments(), QByteArray("--user --scope -- systemsettings kcm_kwin_effects"));
    }

    void missingFacetNotificationNamesFacetPackage()
    {
        QDBusConnection::sessionBus().asyncCall(missingFacetNotification());
        QTRY_COMPARE(m_server->shown, 1);
        QVERIFY(m_server->body.contains(QStringLiteral("facet")));
        QVERIFY(m_server->actions.isEmpty());
    }

private:
    std::unique_ptr<NotificationServer> m_server;
    std::unique_ptr<MarkerCounter> m_markers;
};

QTEST_GUILESS_MAIN(TestEffectsNotification)
#include "test_effects_notification.moc"
