// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_editor_settings_flush.cpp
 * @brief EditorController writes editor settings to config.json without D-Bus
 *        reloadSettings() calls, and live-reloads external edits via its
 *        filesystem watcher.
 */

#include "EditorController.h"
#include "common/engineruntimenamespace.h"
#include "common/hostsettings.h"
#include "helpers/EditorOwnedConfig.h"
#include "helpers/IsolatedConfigGuard.h"

#include <PhosphorConfig/IBackend.h>
#include <PhosphorEngineRuntime/ConfigBackends.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/Settings.h>
#include <PhosphorProtocol/ServiceConstants.h>

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QSignalSpy>
#include <QTest>

#include <algorithm>
#include <memory>

using namespace PlasmaZones;
using PlasmaZones::TestHelpers::IsolatedConfigGuard;

namespace {

/// Minimal daemon Settings endpoint on the private test bus that counts
/// reloadSettings() calls.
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

class BusDaemon
{
public:
    BusDaemon()
        : m_bus(QDBusConnection::sessionBus())
    {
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
        m_bus.unregisterService(QString(PhosphorProtocol::Service::Name));
        m_bus.unregisterObject(QString(PhosphorProtocol::Service::ObjectPath));
    }

    BusDaemon(const BusDaemon&) = delete;
    BusDaemon& operator=(const BusDaemon&) = delete;

    bool registered() const
    {
        return m_registered;
    }

    FakeDaemonSettings settings;

private:
    QDBusConnection m_bus;
    bool m_onTestBus = false;
    bool m_registered = false;
};

} // namespace

class TestEditorSettingsFlush : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        PlasmaZones::initPlasmaZonesHost();
    }

    /// A debounced edit writes to config.json and makes zero D-Bus
    /// reloadSettings() calls.
    void debouncedFlush_writesWithoutReloadingDaemon()
    {
        IsolatedConfigGuard guard;
        BusDaemon daemon;
        if (!daemon.registered()) {
            QSKIP("The test needs the private session bus of the test isolation.");
        }

        EditorController controller;
        const double targetOpacity = 0.35;
        QVERIFY(!qFuzzyCompare(1.0 + controller.backgroundOpacity(), 1.0 + targetOpacity));
        controller.setBackgroundOpacity(targetOpacity);

        QTRY_VERIFY_WITH_TIMEOUT(
            [targetOpacity]() {
                auto backend = createDefaultConfigBackend();
                return qFuzzyCompare(1.0 + EditorOwnedConfig::read(*backend).backgroundOpacity, 1.0 + targetOpacity);
            }(),
            2000);

        QTest::qWait(100);
        QCOMPARE(daemon.settings.reloads, 0);
    }

    /// Shutdown flushes pending edits to config.json synchronously and makes
    /// zero D-Bus reloadSettings() calls.
    void shutdownFlush_writesWithoutReloadingDaemon()
    {
        IsolatedConfigGuard guard;
        BusDaemon daemon;
        if (!daemon.registered()) {
            QSKIP("The test needs the private session bus of the test isolation.");
        }

        const bool targetFillOnDrop = !ConfigDefaults::fillOnDropEnabled();
        {
            EditorController controller;
            controller.setFillOnDropEnabled(targetFillOnDrop);
            controller.flushEditorSettingsForShutdown();
        }

        auto backend = createDefaultConfigBackend();
        QCOMPARE(EditorOwnedConfig::read(*backend).fillOnDropEnabled, targetFillOnDrop);
        QTest::qWait(100);
        QCOMPARE(daemon.settings.reloads, 0);
    }

    /// An external write to config.json reloads live in EditorController via
    /// its filesystem watcher with no daemon D-Bus signal.
    void externalConfigEdit_reloadsLiveWithoutDaemonSignal()
    {
        IsolatedConfigGuard guard;
        EditorController controller;
        const QString updatedShortcut = QStringLiteral("Ctrl+Alt+Shift+D");
        QVERIFY(controller.editorDuplicateShortcut() != updatedShortcut);

        {
            Settings externalWriter;
            externalWriter.setEditorDuplicateShortcut(updatedShortcut);
            QVERIFY(externalWriter.save());
        }

        QTRY_COMPARE_WITH_TIMEOUT(controller.editorDuplicateShortcut(), updatedShortcut, 2000);
    }

    /// A self-write echo from the config file watcher emits no extra property
    /// signals and keeps the saved value stable.
    void selfWriteEcho_emitsNoSpuriousSignals()
    {
        IsolatedConfigGuard guard;
        EditorController controller;

        const double targetOpacity = 0.35;
        QVERIFY(!qFuzzyCompare(1.0 + controller.backgroundOpacity(), 1.0 + targetOpacity));

        QSignalSpy opacitySpy(&controller, &EditorController::backgroundOpacityChanged);
        QSignalSpy fillSpy(&controller, &EditorController::fillOnDropEnabledChanged);
        QSignalSpy shortcutSpy(&controller, &EditorController::editorDuplicateShortcutChanged);

        controller.setBackgroundOpacity(targetOpacity);
        QCOMPARE(opacitySpy.count(), 1);

        QTRY_VERIFY_WITH_TIMEOUT(
            [targetOpacity]() {
                auto backend = createDefaultConfigBackend();
                return qFuzzyCompare(1.0 + EditorOwnedConfig::read(*backend).backgroundOpacity, 1.0 + targetOpacity);
            }(),
            2000);

        // Wait past the 100 ms watcher debounce and the 250 ms config reload
        // timer so any self-write echo runs reloadLiveConfig().
        QTest::qWait(500);
        QCOMPARE(opacitySpy.count(), 1);
        QCOMPARE(fillSpy.count(), 0);
        QCOMPARE(shortcutSpy.count(), 0);
        QVERIFY(qFuzzyCompare(1.0 + controller.backgroundOpacity(), 1.0 + targetOpacity));
    }

    /// An external edit to one key reloads cleanly while another key holds a
    /// pending local edit. Both values persist on flush.
    void externalEdit_preservesPendingLocalEditOnAnotherKey()
    {
        IsolatedConfigGuard guard;
        EditorController controller;

        const double targetOpacity = 0.42;
        const QString updatedShortcut = QStringLiteral("Ctrl+Alt+Shift+E");
        QVERIFY(!qFuzzyCompare(1.0 + controller.backgroundOpacity(), 1.0 + targetOpacity));
        QVERIFY(controller.editorDuplicateShortcut() != updatedShortcut);

        // Stage a local edit so m_editorKeysEdited holds BackgroundOpacity.
        controller.setBackgroundOpacity(targetOpacity);

        // Write a different Editor.* key externally and reload before the
        // local flush lands.
        {
            Settings externalWriter;
            externalWriter.setEditorDuplicateShortcut(updatedShortcut);
            QVERIFY(externalWriter.save());
        }
        controller.reloadLiveConfig();

        QCOMPARE(controller.editorDuplicateShortcut(), updatedShortcut);
        QVERIFY(qFuzzyCompare(1.0 + controller.backgroundOpacity(), 1.0 + targetOpacity));

        // Wait for the debounced local flush and confirm both keys persist.
        const auto bothOnDisk = [targetOpacity, &updatedShortcut]() {
            auto backend = createDefaultConfigBackend();
            const EditorOwnedConfig onDisk = EditorOwnedConfig::read(*backend);
            return qFuzzyCompare(1.0 + onDisk.backgroundOpacity, 1.0 + targetOpacity)
                && onDisk.duplicateShortcut == updatedShortcut;
        };
        QTRY_VERIFY_WITH_TIMEOUT(bothOnDisk(), 2000);

        // Confirm the watcher echo leaves both values intact in memory.
        QTest::qWait(500);
        QCOMPARE(controller.editorDuplicateShortcut(), updatedShortcut);
        QVERIFY(qFuzzyCompare(1.0 + controller.backgroundOpacity(), 1.0 + targetOpacity));
    }
};

QTEST_MAIN(TestEditorSettingsFlush)
#include "test_editor_settings_flush.moc"
