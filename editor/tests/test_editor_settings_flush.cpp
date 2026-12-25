// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_editor_settings_flush.cpp
 * @brief EditorController writes editor settings to config.json directly
 *        without calling settings.set() on the daemon over IPC, and
 *        live-reloads external edits via its filesystem watcher.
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
#include <PhosphorIpc/IpcClient.h>
#include <PhosphorIpc/IpcRouter.h>
#include <PhosphorPlacementIpc/Names.h>

#include <QJsonArray>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace PlasmaZones;
using PlasmaZones::TestHelpers::IsolatedConfigGuard;

namespace {

/// Minimal fake daemon settings target over IPC that counts reads/writes
/// and provides a FIFO fence method.
class FakeDaemonSettings : public QObject
{
    Q_OBJECT

public:
    int getCalls = 0;
    int setCalls = 0;

    Q_INVOKABLE QJsonObject get(const QJsonArray& /*keys*/)
    {
        ++getCalls;
        return {};
    }

    Q_INVOKABLE QJsonObject set(const QJsonObject& values)
    {
        ++setCalls;
        return values;
    }

    Q_INVOKABLE bool ping()
    {
        return true;
    }

Q_SIGNALS:
    void changed(const QJsonObject& change);
};

class StubLayoutsTarget : public QObject
{
    Q_OBJECT

Q_SIGNALS:
    void changed(const QJsonObject& change);
};

class StubScreensTarget : public QObject
{
    Q_OBJECT

public:
    Q_INVOKABLE QJsonArray list()
    {
        return {};
    }

Q_SIGNALS:
    void changed(const QJsonObject& change);
};

class StubDesktopsTarget : public QObject
{
    Q_OBJECT

public:
    Q_INVOKABLE QJsonArray list()
    {
        return {};
    }

    Q_INVOKABLE QJsonObject activities()
    {
        return QJsonObject{{QStringLiteral("available"), false}, {QStringLiteral("activities"), QJsonArray{}}};
    }

Q_SIGNALS:
    void changed(const QJsonObject& change);
    void activitiesChanged(const QJsonObject& change);
};

class IpcDaemon
{
public:
    IpcDaemon()
    {
        if (!m_dir.isValid()) {
            return;
        }
        m_socketPath = m_dir.filePath(QStringLiteral("placement.sock"));
        m_started = m_router.registerTarget(QString(PhosphorPlacementIpc::Target::Layouts), &layouts)
            && m_router.registerTarget(QString(PhosphorPlacementIpc::Target::Screens), &screens)
            && m_router.registerTarget(QString(PhosphorPlacementIpc::Target::Desktops), &desktops)
            && m_router.registerTarget(QString(PhosphorPlacementIpc::Target::Settings), &settings)
            && m_router.start(m_socketPath);
    }

    ~IpcDaemon()
    {
        m_router.stop();
    }

    IpcDaemon(const IpcDaemon&) = delete;
    IpcDaemon& operator=(const IpcDaemon&) = delete;

    bool started() const
    {
        return m_started;
    }

    QString socketPath() const
    {
        return m_socketPath;
    }

    /// Round-trip a call on the same router so queued IPC messages settle.
    bool fence()
    {
        PhosphorIpc::IpcClient probe;
        if (!probe.connectToServer(m_socketPath)) {
            return false;
        }
        bool done = false;
        probe.call(QString(PhosphorPlacementIpc::Target::Settings), QStringLiteral("ping"), QJsonArray{},
                   [&done](const PhosphorIpc::IpcReply&) {
                       done = true;
                   });
        return QTest::qWaitFor([&done] {
            return done;
        });
    }

    StubLayoutsTarget layouts;
    StubScreensTarget screens;
    StubDesktopsTarget desktops;
    FakeDaemonSettings settings;

private:
    QTemporaryDir m_dir;
    QString m_socketPath;
    // Declared AFTER all targets so they outlive router teardown.
    PhosphorIpc::IpcRouter m_router;
    bool m_started = false;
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

    /// A debounced edit writes to config.json and makes zero settings.set IPC calls.
    void debouncedFlush_writesWithoutReloadingDaemon()
    {
        IsolatedConfigGuard guard;
        IpcDaemon daemon;
        QVERIFY(daemon.started());

        EditorController controller(daemon.socketPath());
        QTRY_VERIFY(daemon.settings.getCalls > 0);
        const double targetOpacity = 0.35;
        QVERIFY(!qFuzzyCompare(1.0 + controller.backgroundOpacity(), 1.0 + targetOpacity));
        controller.setBackgroundOpacity(targetOpacity);

        QTRY_VERIFY_WITH_TIMEOUT(
            [targetOpacity]() {
                auto backend = createDefaultConfigBackend();
                return qFuzzyCompare(1.0 + EditorOwnedConfig::read(*backend).backgroundOpacity, 1.0 + targetOpacity);
            }(),
            2000);

        QVERIFY(daemon.fence());
        QCOMPARE(daemon.settings.setCalls, 0);
    }

    /// Shutdown flushes pending edits to config.json synchronously and makes
    /// zero settings.set IPC calls.
    void shutdownFlush_writesWithoutReloadingDaemon()
    {
        IsolatedConfigGuard guard;
        IpcDaemon daemon;
        QVERIFY(daemon.started());

        const bool targetFillOnDrop = !ConfigDefaults::fillOnDropEnabled();
        {
            EditorController controller(daemon.socketPath());
            QTRY_VERIFY(daemon.settings.getCalls > 0);
            controller.setFillOnDropEnabled(targetFillOnDrop);
            controller.flushEditorSettingsForShutdown();
        }

        auto backend = createDefaultConfigBackend();
        QCOMPARE(EditorOwnedConfig::read(*backend).fillOnDropEnabled, targetFillOnDrop);
        QVERIFY(daemon.fence());
        QCOMPARE(daemon.settings.setCalls, 0);
    }

    /// An external write to config.json reloads live in EditorController via
    /// its filesystem watcher with no daemon IPC event.
    void externalConfigEdit_reloadsLiveWithoutDaemonSignal()
    {
        IsolatedConfigGuard guard;
        EditorController controller(QString{});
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
        EditorController controller(QString{});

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
        EditorController controller(QString{});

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
