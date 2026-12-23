// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_plasmazones_module_domains.cpp
 * @brief The staging domains of the sections of the `plasmazones` module,
 *        with the `placement` module on the same config file, as the
 *        settings app loads them.
 *
 * Each domain is dirty after an edit, clean after Apply with the value in
 * the file, and clean after Discard with the value back. A change of the
 * file by another process shows. An edit of a placement key on the same
 * document leaves the domain clean. An Apply of the placement module
 * saves the staged value of the domain too. The consent message follows the
 * placement switch of dynamic workspaces before it is saved. A page Reset
 * and Discard reach the Focused animation section, and a close of the app
 * leaves the file as saved. A close after a Discard keeps a change that
 * another process made to the file.
 */

#include "PlasmaZonesModuleHarness.h"
#include "config/configmigration.h"

#include "common/engineruntimenamespace.h"
#include "common/hostsettings.h"
#include <settingshost.h>

#include <PhosphorControl/PageController.h>
#include <PhosphorControl/PageRegistry.h>
#include <PhosphorControl/PageToggle.h>
#include <PhosphorControl/StagingDomain.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/PlacementSettingsHost.h>
#include <PhosphorProtocol/ServiceConstants.h>

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDir>
#include <QFile>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTest>
#include <QVariantMap>

#include <algorithm>
#include <memory>

#include <sys/stat.h>

using namespace PlasmaZones;
using PlasmaZones::TestHelpers::PlasmaZonesModuleHarness;

namespace {

/// One key of a domain of the module. It holds these items:
///  - The extension.
///  - The local name of the key.
///  - Where the key is in the file.
///  - A value that is not the default.
struct DomainKey
{
    QString extension;
    QString name;
    QString group;
    QString key;
    QVariant edited;
};

QList<DomainKey> domainKeys()
{
    return {
        {QStringLiteral("rendering"), QStringLiteral("gpuDevice"), HostSettings::renderingGroup(),
         HostSettings::gpuKey(), QStringLiteral("10de:2684")},
        {QStringLiteral("workspacesKWinConsent"), QStringLiteral("manageKWinPerOutput"),
         ConfigDefaults::workspacesBehaviorGroup(), HostSettings::manageKWinPerOutputKey(), true},
        {QStringLiteral("workspacesRebindKWinShortcuts"), QStringLiteral("rebindKWinShortcuts"),
         ConfigDefaults::workspacesBehaviorGroup(), HostSettings::rebindKWinDesktopShortcutsKey(), false},
        {QStringLiteral("focusedMode"), QStringLiteral("focusedMode"), ConfigDefaults::animationsGroup(),
         HostSettings::focusedModeKey(), QStringLiteral("covered")},
    };
}

QVariant valueOf(const PhosphorControl::StagingDomain* domain, const QString& name)
{
    return domain->property("values").toMap().value(name);
}

void stage(PhosphorControl::StagingDomain* domain, const QString& name, const QVariant& value)
{
    QMetaObject::invokeMethod(domain, "setValue", Q_ARG(QString, name), Q_ARG(QVariant, value));
}

/// The switch of dynamic workspaces on the placement sidebar. The placement
/// module has it only in a build with dynamic workspaces.
PhosphorControl::PageToggle* workspacesToggle(const PlasmaZonesModuleHarness& harness)
{
    return harness.app.pageToggle(QStringLiteral("placement:workspaces"));
}

/// The switch of scrolling on the placement sidebar, which every build has.
PhosphorControl::PageToggle* scrollingToggle(const PlasmaZonesModuleHarness& harness)
{
    return harness.app.pageToggle(QStringLiteral("placement:scrolling"));
}

/// Whether the build has dynamic workspaces, and with them the target page
/// of the two workspaces extensions.
bool hasDynamicWorkspaces()
{
    return PhosphorEngineRuntime::placementSettingsHost().supportsDynamicWorkspaces;
}

/// Whether the host shows the section of @p key. A build with no dynamic
/// workspaces omits the target page of the two workspaces sections. So their
/// domains stay out of the dirty state and the Apply of the application.
bool hostShowsSection(const DomainKey& key)
{
    return key.group != ConfigDefaults::workspacesBehaviorGroup() || hasDynamicWorkspaces();
}

/// The Settings interface of plasmazonesd on the session bus of the test.
/// It counts the requests to read the config file again.
class FakeDaemonSettings : public QObject
{
    Q_OBJECT

public:
    int reloads = 0;

public Q_SLOTS:
    void reloadSettings()
    {
        ++reloads;
    }
};

/// Whether @p bus is the private bus of the test isolation. That bus has no
/// service folders and no other clients, so it has no well-known name other
/// than that of the bus itself. A session bus of a user always has some.
bool isPrivateTestBus(const QDBusConnection& bus)
{
    if (!bus.isConnected() || bus.interface() == nullptr) {
        return false;
    }
    const QStringList names = bus.interface()->registeredServiceNames().value();
    return std::all_of(names.cbegin(), names.cend(), [](const QString& name) {
        return name.startsWith(QLatin1Char(':')) || name == QLatin1String("org.freedesktop.DBus");
    });
}

/// A daemon on the session bus of the test: the Settings object and the
/// name of plasmazonesd. The destructor gives both back, so a failed check
/// does not leave them to the later tests.
class BusDaemon
{
public:
    BusDaemon()
        : m_bus(QDBusConnection::sessionBus())
    {
        // Only on the private bus of the test isolation. Never take the name
        // of the daemon on the session bus of the user.
        m_onTestBus = isPrivateTestBus(m_bus);
        if (!m_onTestBus) {
            return;
        }
        m_registered = m_bus.registerObject(QString(PhosphorProtocol::Service::ObjectPath),
                                            QString(PhosphorProtocol::Service::Interface::Settings), &settings,
                                            QDBusConnection::ExportAllSlots)
            && m_bus.registerService(QString(PhosphorProtocol::Service::Name));
    }
    ~BusDaemon()
    {
        if (!m_onTestBus) {
            return;
        }
        stop();
        m_bus.unregisterObject(QString(PhosphorProtocol::Service::ObjectPath));
    }
    BusDaemon(const BusDaemon&) = delete;
    BusDaemon& operator=(const BusDaemon&) = delete;

    /// Whether the test took the object path and the name. Never on a bus
    /// other than the private bus of the test.
    bool registered() const
    {
        return m_registered;
    }
    /// Give the name back, as a daemon that stops.
    void stop()
    {
        m_bus.unregisterService(QString(PhosphorProtocol::Service::Name));
    }

    FakeDaemonSettings settings;

private:
    QDBusConnection m_bus;
    bool m_onTestBus = false;
    bool m_registered = false;
};

bool daemonRunning(const PlasmaZonesModuleHarness& harness)
{
    return harness.extension(QStringLiteral("rendering"))->property("daemonRunning").toBool();
}

} // namespace

class TestPlasmaZonesModuleDomains : public QObject
{
    Q_OBJECT

private:
    /// A row for each domain of the module.
    static void addDomainRows()
    {
        QTest::addColumn<int>("index");
        const QList<DomainKey> keys = domainKeys();
        for (int i = 0; i < keys.size(); ++i) {
            QTest::newRow(qPrintable(keys.at(i).extension)) << i;
        }
    }

private Q_SLOTS:
    void initTestCase()
    {
        // The rows and the skips read the settings host before a harness
        // sets it up.
        TestHelpers::setUpPlasmaZonesHost();
    }

    void eachDomain_applyWritesTheFile_data()
    {
        addDomainRows();
    }

    /// An edit makes the domain dirty. Apply writes the value into the file
    /// and leaves the domain clean.
    void eachDomain_applyWritesTheFile()
    {
        QFETCH(int, index);
        const DomainKey k = domainKeys().at(index);
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));
        PhosphorControl::StagingDomain* domain = harness.extension(k.extension);
        QVERIFY(domain != nullptr);
        QVERIFY(!domain->isDirty());

        QSignalSpy dirtySpy(domain, &PhosphorControl::StagingDomain::dirtyChanged);
        stage(domain, k.name, k.edited);
        QCOMPARE(valueOf(domain, k.name), k.edited);
        QVERIFY(domain->isDirty());
        QCOMPARE(dirtySpy.count(), 1);
        // A section that the host does not show stays out of the dirty state
        // of the application.
        QCOMPARE(harness.app.isDirty(), hostShowsSection(k));

        QSignalSpy applied(domain, &PhosphorControl::StagingDomain::applyResult);
        domain->apply();
        QCOMPARE(applied.count(), 1);
        QVERIFY(applied.at(0).at(0).toBool());
        QVERIFY(!domain->isDirty());
        QCOMPARE(harness.fileValue(k.group, k.key).toVariant(), k.edited);
    }

    void eachDomain_discardPutsTheValueBack_data()
    {
        addDomainRows();
    }

    /// Discard puts the value of the file back and leaves the domain clean.
    void eachDomain_discardPutsTheValueBack()
    {
        QFETCH(int, index);
        const DomainKey k = domainKeys().at(index);
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));
        PhosphorControl::StagingDomain* domain = harness.extension(k.extension);
        QVERIFY(domain != nullptr);
        const QVariant original = valueOf(domain, k.name);

        stage(domain, k.name, k.edited);
        QVERIFY(domain->isDirty());
        QSignalSpy discarded(domain, &PhosphorControl::StagingDomain::discardResult);
        domain->discard();
        QCOMPARE(discarded.count(), 1);
        QVERIFY(!domain->isDirty());
        QCOMPARE(valueOf(domain, k.name), original);
        QVERIFY(!harness.app.isDirty());
    }

    void eachDomain_anotherWriterShows_data()
    {
        addDomainRows();
    }

    /// A value that another process saves in the file shows in the domain,
    /// which stays clean. So a later Apply does not write the old value back.
    void eachDomain_anotherWriterShows()
    {
        QFETCH(int, index);
        const DomainKey k = domainKeys().at(index);
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));
        PhosphorControl::StagingDomain* domain = harness.extension(k.extension);
        QVERIFY(domain != nullptr);
        // The file exists, as it does after the first save.
        domain->apply();

        QVERIFY(harness.writeFileValue(k.group, k.key, QJsonValue::fromVariant(k.edited)));
        QTRY_COMPARE(valueOf(domain, k.name), k.edited);
        QVERIFY(!domain->isDirty());

        // The daemon clears the value again, as it clears the consent latch.
        QVERIFY(harness.writeFileValue(k.group, k.key, QJsonValue()));
        QTRY_VERIFY(valueOf(domain, k.name) != k.edited);
        QVERIFY(!domain->isDirty());
    }

    /// While plasmazonesd runs, the domain refuses a new GPU device, from
    /// QML or from any other caller, and a reset keeps the saved device. Once
    /// the daemon stops, the domain takes the change again.
    void rendering_refusesAChangeWhileTheDaemonRuns()
    {
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));
        PhosphorControl::StagingDomain* domain = harness.extension(QStringLiteral("rendering"));
        QVERIFY(domain != nullptr);
        const QString name = QStringLiteral("gpuDevice");
        const QString saved = QStringLiteral("10de:2684");
        stage(domain, name, saved);
        domain->apply();
        QVERIFY(!domain->isDirty());

        // The test runs on a session bus of its own, so it can take the name.
        BusDaemon daemon;
        if (!daemon.registered()) {
            QSKIP("The test needs the private session bus of the test isolation.");
        }
        QTRY_VERIFY(daemonRunning(harness));

        stage(domain, name, QStringLiteral("1002:73bf"));
        QCOMPARE(valueOf(domain, name), QVariant(saved));
        QVERIFY(!domain->isDirty());
        domain->resetToDefaults();
        QCOMPARE(valueOf(domain, name), QVariant(saved));
        QVERIFY(!domain->isDirty());

        daemon.stop();
        QTRY_VERIFY(!daemonRunning(harness));
        stage(domain, name, QStringLiteral("1002:73bf"));
        QCOMPARE(valueOf(domain, name), QVariant(QStringLiteral("1002:73bf")));
        QVERIFY(domain->isDirty());
    }

    /// startupGpuDevice is the device of the last start of the daemon. A
    /// device saved while the daemon is stopped becomes startupGpuDevice when
    /// the daemon starts, with one signal. A stop changes nothing.
    void rendering_startupDeviceFollowsTheFileWhenTheDaemonStarts()
    {
        if (!isPrivateTestBus(QDBusConnection::sessionBus())) {
            QSKIP("The test needs the private session bus of the test isolation.");
        }
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));
        PhosphorControl::StagingDomain* domain = harness.extension(QStringLiteral("rendering"));
        QVERIFY(domain != nullptr);
        QVERIFY(!daemonRunning(harness));
        QSignalSpy moved(domain, SIGNAL(startupGpuDeviceChanged()));
        const QString saved = QStringLiteral("10de:2684");
        stage(domain, QStringLiteral("gpuDevice"), saved);
        domain->apply();
        QVERIFY(!domain->isDirty());
        QCOMPARE(domain->property("startupGpuDevice").toString(), HostSettings::defaultGpuDevice());
        QCOMPARE(moved.count(), 0);

        BusDaemon daemon;
        if (!daemon.registered()) {
            QSKIP("The test needs the private session bus of the test isolation.");
        }
        QTRY_VERIFY(daemonRunning(harness));
        QCOMPARE(domain->property("startupGpuDevice").toString(), saved);
        QCOMPARE(moved.count(), 1);

        daemon.stop();
        QTRY_VERIFY(!daemonRunning(harness));
        QCOMPARE(domain->property("startupGpuDevice").toString(), saved);
        QCOMPARE(moved.count(), 1);
    }

    void eachDomain_applyAsksTheDaemonToReload_data()
    {
        addDomainRows();
    }

    /// An Apply of a domain that writes the file asks a running daemon to
    /// read it again.
    void eachDomain_applyAsksTheDaemonToReload()
    {
        QFETCH(int, index);
        const DomainKey k = domainKeys().at(index);
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));
        PhosphorControl::StagingDomain* domain = harness.extension(k.extension);
        QVERIFY(domain != nullptr);
        // Stage before the daemon runs: the rendering domain refuses a
        // change while it runs.
        stage(domain, k.name, k.edited);

        BusDaemon daemon;
        if (!daemon.registered()) {
            QSKIP("The test needs the private session bus of the test isolation.");
        }
        QTRY_VERIFY(daemonRunning(harness));
        domain->apply();
        QTRY_COMPARE(daemon.settings.reloads, 1);
    }

    /// Domains that apply in one pass send one reload.
    void domainsThatApplyTogether_sendOneReload()
    {
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));
        PhosphorControl::StagingDomain* consent = harness.extension(QStringLiteral("workspacesKWinConsent"));
        PhosphorControl::StagingDomain* rebind = harness.extension(QStringLiteral("workspacesRebindKWinShortcuts"));
        QVERIFY(consent != nullptr);
        QVERIFY(rebind != nullptr);
        BusDaemon daemon;
        if (!daemon.registered()) {
            QSKIP("The test needs the private session bus of the test isolation.");
        }
        QTRY_VERIFY(daemonRunning(harness));

        // Each Apply writes the file in the same pass of the event loop.
        QSignalSpy consentWrote(consent, SIGNAL(fileWritten()));
        QSignalSpy rebindWrote(rebind, SIGNAL(fileWritten()));
        stage(consent, QStringLiteral("manageKWinPerOutput"), true);
        consent->apply();
        stage(rebind, QStringLiteral("rebindKWinShortcuts"), false);
        rebind->apply();
        QCOMPARE(consentWrote.count(), 1);
        QCOMPARE(rebindWrote.count(), 1);
        QTRY_COMPARE(daemon.settings.reloads, 1);
        QTest::qWait(50);
        QCOMPARE(daemon.settings.reloads, 1);
    }

    /// An Apply that leaves the file as it is sends no reload.
    void applyThatWritesNothing_sendsNoReload()
    {
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));
        PhosphorControl::StagingDomain* rebind = harness.extension(QStringLiteral("workspacesRebindKWinShortcuts"));
        QVERIFY(rebind != nullptr);
        // The file exists, as it does after the first save.
        rebind->apply();
        BusDaemon daemon;
        if (!daemon.registered()) {
            QSKIP("The test needs the private session bus of the test isolation.");
        }
        QTRY_VERIFY(daemonRunning(harness));

        rebind->apply();
        QTest::qWait(50);
        QCOMPARE(daemon.settings.reloads, 0);
    }

    /// The application can close before the scheduled reload goes. The
    /// daemon still gets it.
    void closeBeforeTheReload_stillSendsIt()
    {
        auto harness = std::make_unique<PlasmaZonesModuleHarness>();
        QVERIFY2(harness->loaded, qPrintable(harness->error));
        PhosphorControl::StagingDomain* rebind = harness->extension(QStringLiteral("workspacesRebindKWinShortcuts"));
        QVERIFY(rebind != nullptr);
        BusDaemon daemon;
        if (!daemon.registered()) {
            QSKIP("The test needs the private session bus of the test isolation.");
        }
        QTRY_VERIFY(daemonRunning(*harness));

        stage(rebind, QStringLiteral("rebindKWinShortcuts"), false);
        rebind->apply();
        harness.reset();
        QTRY_COMPARE(daemon.settings.reloads, 1);
    }

    /// With no daemon, an Apply sends no reload.
    void applyWithNoDaemon_sendsNoReload()
    {
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));
        PhosphorControl::StagingDomain* rebind = harness.extension(QStringLiteral("workspacesRebindKWinShortcuts"));
        QVERIFY(rebind != nullptr);
        BusDaemon daemon;
        if (!daemon.registered()) {
            QSKIP("The test needs the private session bus of the test isolation.");
        }
        QTRY_VERIFY(daemonRunning(harness));
        daemon.stop();
        QTRY_VERIFY(!daemonRunning(harness));

        stage(rebind, QStringLiteral("rebindKWinShortcuts"), false);
        rebind->apply();
        QTest::qWait(50);
        QCOMPARE(daemon.settings.reloads, 0);
    }

    /// An Apply of all modules that saves a placement change and a staged
    /// key of a domain sends one reload. The save of the placement module
    /// sends it and writes the key of the domain too. Then the commit of the
    /// domain finds the file as it is, and sends no reload.
    void mixedApply_sendsOneReload()
    {
        if (!hasDynamicWorkspaces()) {
            QSKIP("The build has no dynamic workspaces, so the host does not show this section.");
        }
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));
        PhosphorControl::StagingDomain* rebind = harness.extension(QStringLiteral("workspacesRebindKWinShortcuts"));
        PhosphorControl::PageToggle* toggle = scrollingToggle(harness);
        QVERIFY(rebind != nullptr);
        QVERIFY(toggle != nullptr);
        BusDaemon daemon;
        if (!daemon.registered()) {
            QSKIP("The test needs the private session bus of the test isolation.");
        }
        QTRY_VERIFY(daemonRunning(harness));

        toggle->requestChecked(!toggle->isChecked());
        stage(rebind, QStringLiteral("rebindKWinShortcuts"), false);
        harness.app.applyAll();
        QTRY_VERIFY(!harness.app.isDirty());
        QTest::qWait(100);
        QCOMPARE(daemon.settings.reloads, 1);
        // The default is true, so the file holds the staged false.
        QCOMPARE(
            harness.fileValue(ConfigDefaults::workspacesBehaviorGroup(), HostSettings::rebindKWinDesktopShortcutsKey()),
            QJsonValue(false));
    }

    /// A value that another process saves for a key with a staged value
    /// becomes the baseline. The staged value stays, and so does the dirty
    /// state. The test needs three values of the rendering device: the
    /// default, the staged value and the value of the other writer.
    void rendering_anotherWriterKeepsAStagedValue()
    {
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));
        PhosphorControl::StagingDomain* domain = harness.extension(QStringLiteral("rendering"));
        QVERIFY(domain != nullptr);
        domain->apply();
        const QString name = QStringLiteral("gpuDevice");
        const QString staged = QStringLiteral("10de:2684");
        const QString other = QStringLiteral("1002:73bf");

        stage(domain, name, staged);
        QVERIFY(domain->isDirty());
        QSignalSpy savedSpy(domain, SIGNAL(savedValuesChanged()));
        QVERIFY(harness.writeFileValue(HostSettings::renderingGroup(), HostSettings::gpuKey(), other));
        QTRY_VERIFY(savedSpy.count() > 0);
        QCOMPARE(domain->property("startupGpuDevice").toString(), HostSettings::defaultGpuDevice());
        QCOMPARE(valueOf(domain, name).toString(), staged);
        QVERIFY(domain->isDirty());

        // Discard goes back to the new baseline.
        domain->discard();
        QCOMPARE(valueOf(domain, name).toString(), other);
        QVERIFY(!domain->isDirty());
    }

    void eachDomain_brokenFileChangesNothing_data()
    {
        addDomainRows();
    }

    /// A config file that does not parse is not a change by another writer. The values and the dirty
    /// state stay, and the saved values stay those of the last good read.
    void eachDomain_brokenFileChangesNothing()
    {
        QFETCH(int, index);
        const DomainKey k = domainKeys().at(index);
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));
        PhosphorControl::StagingDomain* domain = harness.extension(k.extension);
        QVERIFY(domain != nullptr);
        stage(domain, k.name, k.edited);
        domain->apply();
        QCOMPARE(harness.fileValue(k.group, k.key).toVariant(), k.edited);
        QVERIFY(!domain->isDirty());

        QSignalSpy valuesSpy(domain, SIGNAL(valuesChanged()));
        QSignalSpy dirtySpy(domain, &PhosphorControl::StagingDomain::dirtyChanged);
        QVERIFY(harness.writeRaw(QByteArrayLiteral("{ \"Rendering\": ")));
        // The watch sees the save. A read of the file is also asked for here.
        QMetaObject::invokeMethod(domain, "refresh", Q_ARG(bool, true));
        QTest::qWait(200);
        QCOMPARE(valuesSpy.count(), 0);
        QCOMPARE(dirtySpy.count(), 0);
        QCOMPARE(valueOf(domain, k.name), k.edited);
        QVERIFY(!domain->isDirty());
    }

    void eachDomain_applyOverAnUnreadableFileSaysSo_data()
    {
        addDomainRows();
    }

    /// When the config file did not read at start, an Apply writes nothing.
    /// It says that the file cannot be read, not that it cannot be written.
    void eachDomain_applyOverAnUnreadableFileSaysSo()
    {
        QFETCH(int, index);
        const DomainKey k = domainKeys().at(index);
        const QByteArray broken = QByteArrayLiteral("{ \"Rendering\": ");
        PlasmaZonesModuleHarness harness(broken);
        QVERIFY2(harness.loaded, qPrintable(harness.error));
        PhosphorControl::StagingDomain* domain = harness.extension(k.extension);
        QVERIFY(domain != nullptr);
        stage(domain, k.name, k.edited);
        QSignalSpy result(domain, &PhosphorControl::StagingDomain::applyResult);
        domain->apply();
        QCOMPARE(result.count(), 1);
        QCOMPARE(result.at(0).at(0).toBool(), false);
        QVERIFY2(result.at(0).at(1).toString().contains(QLatin1String("cannot be read")),
                 qPrintable(result.at(0).at(1).toString()));
        QFile file(harness.configPath);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), broken);
    }

    void eachDomain_placementEditLeavesItClean_data()
    {
        addDomainRows();
    }

    /// An edit of a placement key on the same document leaves the domain
    /// clean. An Apply of the placement module saves the value that the
    /// domain staged too, which leaves the domain clean.
    void eachDomain_placementEditLeavesItClean()
    {
        QFETCH(int, index);
        const DomainKey k = domainKeys().at(index);
        if (!hostShowsSection(k)) {
            QSKIP("The build has no dynamic workspaces, so the host does not show this section.");
        }
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));
        PhosphorControl::StagingDomain* domain = harness.extension(k.extension);
        PhosphorControl::PageToggle* toggle = scrollingToggle(harness);
        QVERIFY(domain != nullptr);
        QVERIFY(toggle != nullptr);

        const bool wasOn = toggle->isChecked();
        toggle->requestChecked(!wasOn);
        QCOMPARE(toggle->isChecked(), !wasOn);
        QVERIFY(harness.app.isDirty());
        QVERIFY(!domain->isDirty());

        stage(domain, k.name, k.edited);
        QVERIFY(domain->isDirty());
        harness.app.applyAll();
        QVERIFY(!domain->isDirty());
        QVERIFY(!harness.app.isDirty());
        QCOMPARE(harness.fileValue(k.group, k.key).toVariant(), k.edited);
        QCOMPARE(harness.fileValue(ConfigDefaults::scrollingGroup(), ConfigDefaults::enabledKey()).toBool(), !wasOn);
    }

    /// The consent message shows while these are both true:
    ///  - The placement switch of dynamic workspaces is on, before that is
    ///    saved.
    ///  - KWin's per-output desktops are off (no kwinrc in the test folders).
    ///
    /// The consent hides it, and so does the switch turned off.
    void consent_followsThePlacementSwitch()
    {
        if (!hasDynamicWorkspaces()) {
            QSKIP("The build has no dynamic workspaces, so the placement module has no switch for them.");
        }
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));
        PhosphorControl::StagingDomain* domain = harness.extension(QStringLiteral("workspacesKWinConsent"));
        PhosphorControl::PageToggle* toggle = workspacesToggle(harness);
        QVERIFY(domain != nullptr);
        QVERIFY(toggle != nullptr);
        QVERIFY(!domain->property("kwinPerOutputDesktops").toBool());

        toggle->requestChecked(false);
        QVERIFY(!domain->property("featureEnabled").toBool());
        QVERIFY(!domain->property("shown").toBool());

        toggle->requestChecked(true);
        QVERIFY(domain->property("featureEnabled").toBool());
        QVERIFY(domain->property("shown").toBool());

        QMetaObject::invokeMethod(domain, "consent");
        QVERIFY(!domain->property("shown").toBool());
        QVERIFY(domain->isDirty());

        domain->discard();
        QVERIFY(domain->property("shown").toBool());
        toggle->requestChecked(false);
        QVERIFY(!domain->property("shown").toBool());
    }

    /// The host places every section of the module. The Focused animation row
    /// goes to the extension point "focused-event" of the placement module.
    void everyExtension_isPlaced()
    {
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));
        // A build with no dynamic workspaces omits the workspace behavior
        // page, so the host refuses the two sections on it. It refuses no
        // other extension.
        const QStringList omitted = hasDynamicWorkspaces()
            ? QStringList()
            : QStringList{QStringLiteral("plasmazones:workspacesKWinConsent"),
                          QStringLiteral("plasmazones:workspacesRebindKWinShortcuts")};
        QStringList refusedIds;
        for (const PhosphorControl::ModuleHost::RefusedExtension& refused : harness.host->refusedExtensions()) {
            if (!omitted.contains(refused.id)) {
                QFAIL(qPrintable(refused.id + QStringLiteral(": ") + refused.reason));
            }
            refusedIds.append(refused.id);
        }
        refusedIds.sort();
        QCOMPARE(refusedIds, omitted);
        QVERIFY(harness.extension(QStringLiteral("focusedMode")) != nullptr);
    }

    /// The Focused animation picker lists the three choices of the key, with
    /// their labels.
    void focusedMode_listsTheChoices()
    {
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));
        PhosphorControl::StagingDomain* domain = harness.extension(QStringLiteral("focusedMode"));
        QVERIFY(domain != nullptr);
        const QVariantList options = domain->property("options").toList();
        QCOMPARE(options.size(), HostSettings::focusedModeOptions().size());
        for (int i = 0; i < options.size(); ++i) {
            const QVariantMap option = options.at(i).toMap();
            QCOMPARE(option.value(QStringLiteral("value")).toString(), HostSettings::focusedModeOptions().at(i));
            QVERIFY(!option.value(QStringLiteral("text")).toString().isEmpty());
            QVERIFY(option.value(QStringLiteral("text")) != option.value(QStringLiteral("value")));
        }
    }

    /// A Reset of the workspace behavior page keeps the consent that the user
    /// saved. Only a factory reset clears it. The other sections reset.
    void pageReset_keepsTheConsent()
    {
        if (!hasDynamicWorkspaces()) {
            QSKIP("The build has no dynamic workspaces, so the placement module has no workspace behavior page.");
        }
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));
        PhosphorControl::StagingDomain* consent = harness.extension(QStringLiteral("workspacesKWinConsent"));
        PhosphorControl::StagingDomain* rebind = harness.extension(QStringLiteral("workspacesRebindKWinShortcuts"));
        QVERIFY(consent != nullptr);
        QVERIFY(rebind != nullptr);
        stage(consent, QStringLiteral("manageKWinPerOutput"), true);
        stage(rebind, QStringLiteral("rebindKWinShortcuts"), false);
        consent->apply();
        rebind->apply();
        QVERIFY(!consent->isDirty());

        QVERIFY(!consent->supportsReset());
        QVERIFY(rebind->supportsReset());
        harness.app.setCurrentPageId(QStringLiteral("placement:workspaces-behavior"));
        QVERIFY(harness.app.canResetPage(QStringLiteral("placement:workspaces-behavior")));
        harness.app.resetCurrentPage();
        QVERIFY(!consent->isDirty());
        QCOMPARE(valueOf(consent, QStringLiteral("manageKWinPerOutput")).toBool(), true);
        QVERIFY(rebind->isDirty());
    }

    /// The Reset and the Discard of the windows animations page reach the
    /// Focused animation section, and so do those of the condensed animations
    /// page that covers it in the simple mode.
    void pageResetAndDiscard_reachTheFocusedMode_data()
    {
        QTest::addColumn<bool>("simpleMode");
        QTest::addColumn<QString>("pageId");
        QTest::newRow("windows page") << false << QStringLiteral("placement:animations-windows");
        QTest::newRow("condensed page") << true << QStringLiteral("placement:animations-simple");
    }

    void pageResetAndDiscard_reachTheFocusedMode()
    {
        QFETCH(bool, simpleMode);
        QFETCH(QString, pageId);
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));
        PhosphorControl::StagingDomain* focused = harness.extension(QStringLiteral("focusedMode"));
        QVERIFY(focused != nullptr);
        harness.app.registry()->setShowAdvanced(!simpleMode);
        QVERIFY(harness.app.registry()->hasPage(pageId));

        stage(focused, QStringLiteral("focusedMode"), QStringLiteral("covered"));
        focused->apply();
        QVERIFY(!focused->isDirty());
        harness.app.setCurrentPageId(pageId);
        QCOMPARE(harness.app.currentPageId(), pageId);
        QVERIFY(harness.app.canResetPage(pageId));
        harness.app.resetCurrentPage();
        QVERIFY(focused->isDirty());
        QCOMPARE(valueOf(focused, QStringLiteral("focusedMode")).toString(), HostSettings::defaultFocusedMode());
        QVERIFY(harness.app.isPageOwnDirty(pageId));

        harness.app.discardCurrentPage();
        QVERIFY(!focused->isDirty());
        QCOMPARE(valueOf(focused, QStringLiteral("focusedMode")).toString(), QStringLiteral("covered"));
    }

    /// The config backends of the modules save what is staged in them when
    /// the controller goes. The SettingsHost goes before the controller and
    /// discards the staged edits, so an edit that the user did not save
    /// never reaches the file, and no write replaces the file. Without the
    /// host, the edit reaches the file.
    void closingTheApp_leavesTheFileAsSaved_data()
    {
        QTest::addColumn<bool>("withHost");
        QTest::newRow("with the host") << true;
        QTest::newRow("without the host") << false;
    }

    void closingTheApp_leavesTheFileAsSaved()
    {
        QFETCH(bool, withHost);
        // The file exists, as it does after the first save, so a write would
        // replace it.
        auto harness = std::make_unique<PlasmaZonesModuleHarness>(QByteArrayLiteral("{\"_version\": ")
                                                                  + QByteArray::number(ConfigSchemaVersion) + '}');
        QVERIFY2(harness->loaded, qPrintable(harness->error));
        harness->root.setAutoRemove(false);
        const QString rootPath = harness->root.path();
        // The harness goes first: its config backends write when they go.
        const auto removeRoot = qScopeGuard([&harness, &rootPath] {
            harness.reset();
            QDir(rootPath).removeRecursively();
        });
        const QString path = harness->configPath;
        PhosphorControl::StagingDomain* focused = harness->extension(QStringLiteral("focusedMode"));
        QVERIFY(focused != nullptr);
        // A write replaces the file atomically, so the file then has another
        // inode.
        const auto inodeOf = [&path] {
            struct stat info{};
            return ::stat(QFile::encodeName(path).constData(), &info) == 0 ? static_cast<qint64>(info.st_ino) : -1;
        };
        const qint64 inodeBefore = inodeOf();
        QVERIFY(inodeBefore != -1);

        stage(focused, QStringLiteral("focusedMode"), QStringLiteral("covered"));
        QVERIFY(harness->app.isDirty());
        if (withHost) {
            Facet::SettingsHost host(&harness->app);
        }
        harness.reset();

        // The value of the key in the file, as the next start reads it.
        const QString stored = PlasmaZones::TestHelpers::configFileValue(path, ConfigDefaults::animationsGroup(),
                                                                         HostSettings::focusedModeKey())
                                   .toString();
        QCOMPARE(stored == QLatin1String("covered"), !withHost);
        if (withHost) {
            QCOMPARE(inodeOf(), inodeBefore);
        }
    }

    /// A Discard of a section, of a page or of all modules writes the saved
    /// value of the section back into the shared document. Then another
    /// process changes the file, and the app closes. The close keeps the
    /// change of the other process, and the next start of the placement
    /// module reads it.
    void closingAfterADiscard_keepsAnotherWritersChange_data()
    {
        QTest::addColumn<QString>("discard");
        QTest::newRow("section") << QStringLiteral("section");
        QTest::newRow("page") << QStringLiteral("page");
        QTest::newRow("all") << QStringLiteral("all");
    }

    void closingAfterADiscard_keepsAnotherWritersChange()
    {
        QFETCH(QString, discard);
        auto harness = std::make_unique<PlasmaZonesModuleHarness>(QByteArrayLiteral("{\"_version\": ")
                                                                  + QByteArray::number(ConfigSchemaVersion) + '}');
        QVERIFY2(harness->loaded, qPrintable(harness->error));
        harness->root.setAutoRemove(false);
        const QString rootPath = harness->root.path();
        // The harness goes first: its config backends write when they go.
        const auto removeRoot = qScopeGuard([&harness, &rootPath] {
            harness.reset();
            QDir(rootPath).removeRecursively();
        });
        const QString path = harness->configPath;
        PhosphorControl::StagingDomain* focused = harness->extension(QStringLiteral("focusedMode"));
        PhosphorControl::PageToggle* toggle = scrollingToggle(*harness);
        QVERIFY(focused != nullptr);
        QVERIFY(toggle != nullptr);
        const bool scrollingWasOn = toggle->isChecked();

        stage(focused, QStringLiteral("focusedMode"), QStringLiteral("covered"));
        QVERIFY(harness->app.isDirty());
        if (discard == QLatin1String("section")) {
            focused->discard();
        } else if (discard == QLatin1String("page")) {
            const QString pageId = QStringLiteral("placement:animations-windows");
            harness->app.registry()->setShowAdvanced(true);
            harness->app.setCurrentPageId(pageId);
            QCOMPARE(harness->app.currentPageId(), pageId);
            harness->app.discardCurrentPage();
        } else {
            harness->app.discardAll();
        }
        QVERIFY(!focused->isDirty());
        QVERIFY(!harness->app.isDirty());

        // Another process saves a placement key, as the daemon or a hand
        // edit does.
        QVERIFY(
            harness->writeFileValue(ConfigDefaults::scrollingGroup(), ConfigDefaults::enabledKey(), !scrollingWasOn));
        {
            Facet::SettingsHost host(&harness->app);
        }
        harness.reset();

        QCOMPARE(PlasmaZones::TestHelpers::configFileValue(path, ConfigDefaults::scrollingGroup(),
                                                           ConfigDefaults::enabledKey())
                     .toBool(scrollingWasOn),
                 !scrollingWasOn);
        QVERIFY(PlasmaZones::TestHelpers::configFileValue(path, ConfigDefaults::animationsGroup(),
                                                          HostSettings::focusedModeKey())
                    .toString()
                != QLatin1String("covered"));

        // The placement settings of the next start read the change.
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray saved = file.readAll();
        file.close();
        harness = std::make_unique<PlasmaZonesModuleHarness>(saved);
        QVERIFY2(harness->loaded, qPrintable(harness->error));
        PhosphorControl::PageToggle* reopened = scrollingToggle(*harness);
        QVERIFY(reopened != nullptr);
        QCOMPARE(reopened->isChecked(), !scrollingWasOn);
        const PhosphorControl::StagingDomain* reopenedFocused = harness->extension(QStringLiteral("focusedMode"));
        QVERIFY(reopenedFocused != nullptr);
        QVERIFY(valueOf(reopenedFocused, QStringLiteral("focusedMode")).toString() != QLatin1String("covered"));
    }

    /// The picker of the rendering section lists Automatic first. A
    /// stored value that names no GPU of the machine gets a row of its own.
    void rendering_listsAnUnknownStoredDevice()
    {
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));
        PhosphorControl::StagingDomain* domain = harness.extension(QStringLiteral("rendering"));
        QVERIFY(domain != nullptr);
        const auto values = [domain] {
            QStringList out;
            for (const QVariant& row : domain->property("availableGpus").toList()) {
                out.append(row.toMap().value(QStringLiteral("value")).toString());
            }
            return out;
        };
        const QStringList listed = values();
        QVERIFY(!listed.isEmpty());
        QCOMPARE(listed.constFirst(), HostSettings::defaultGpuDevice());
        QCOMPARE(domain->property("startupGpuDevice").toString(), HostSettings::defaultGpuDevice());

        stage(domain, QStringLiteral("gpuDevice"), QStringLiteral("ffff:0001"));
        QVERIFY(values().contains(QStringLiteral("ffff:0001")));
        // A value the schema cannot read is the default.
        stage(domain, QStringLiteral("gpuDevice"), QStringLiteral("not a device"));
        QCOMPARE(valueOf(domain, QStringLiteral("gpuDevice")).toString(), HostSettings::defaultGpuDevice());
        QVERIFY(!values().contains(QStringLiteral("ffff:0001")));
    }

    /// The QML of the About page and of each section loads over its
    /// controller or domain, with no warning from the QML of the module.
    void qml_loadsOverItsDomain_data()
    {
        QTest::addColumn<QString>("localId");
        QTest::addColumn<bool>("isPage");
        QTest::newRow("about") << QStringLiteral("about") << true;
        QTest::newRow("rendering") << QStringLiteral("rendering") << false;
        QTest::newRow("workspacesKWinConsent") << QStringLiteral("workspacesKWinConsent") << false;
        QTest::newRow("workspacesRebindKWinShortcuts") << QStringLiteral("workspacesRebindKWinShortcuts") << false;
    }

    void qml_loadsOverItsDomain()
    {
        QFETCH(QString, localId);
        QFETCH(bool, isPage);
        PlasmaZonesModuleHarness harness;
        QVERIFY2(harness.loaded, qPrintable(harness.error));
        QUrl source;
        QVariantMap properties;
        QObject* controller = nullptr;
        if (isPage) {
            const QString pageId = QStringLiteral("plasmazones:") + localId;
            source = harness.app.registry()->entry(pageId).qmlSource;
            // What PageHost gives a page that it loads.
            controller = harness.app.registry()->controller(pageId);
            QVERIFY(controller != nullptr);
            properties.insert(QStringLiteral("controller"), QVariant::fromValue(controller));
            properties.insert(QStringLiteral("settingsApp"), QVariant::fromValue<QObject*>(&harness.app));
        } else {
            for (const PhosphorControl::ModuleHost::ModuleExtension& section :
                 harness.host->moduleExtensions(QStringLiteral("plasmazones"))) {
                if (section.id == localId) {
                    source = section.qmlSource;
                    properties.insert(QStringLiteral("domain"), QVariant::fromValue<QObject*>(section.domain));
                }
            }
        }
        QVERIFY(source.isValid());

        QTest::failOnWarning(QRegularExpression(QStringLiteral("org/plasmazones/controlmodule")));
        QQmlEngine engine;
        engine.addImportPath(QStringLiteral(P_QML_IMPORT_DIR));
        QQmlComponent component(&engine, source);
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        const std::unique_ptr<QObject> object(component.createWithInitialProperties(properties));
        QVERIFY2(object != nullptr, qPrintable(component.errorString()));
        if (isPage) {
            // The About page shows the version of PlasmaZones from its
            // controller, not the version of the host program.
            const QString version = controller->property("version").toString();
            QVERIFY(!version.isEmpty());
            QCOMPARE(object->property("appVersion").toString(), QStringLiteral("Version ") + version);
        }
    }
};

QTEST_MAIN(TestPlasmaZonesModuleDomains)
#include "test_plasmazones_module_domains.moc"
