// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_ipc_layout_service.cpp
 * @brief Verifies IpcLayoutService and EditorController async placement IPC
 *        operations over an isolated in-process IpcRouter.
 */

#include "EditorController.h"
#include "common/hostsettings.h"
#include "helpers/IsolatedConfigGuard.h"
#include "services/EditorIpcClient.h"
#include "services/IpcLayoutService.h"

#include <PhosphorEngineRuntime/Constants.h>
#include <PhosphorIpc/IpcCallContext.h>
#include <PhosphorIpc/IpcProtocol.h>
#include <PhosphorIpc/IpcRouter.h>
#include <PhosphorPlacementIpc/Names.h>
#include <PhosphorPlacementIpc/PlacementTypes.h>
#include <PhosphorZones/ScrollingTemplate.h>
#include <PhosphorZones/ZoneJsonKeys.h>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <memory>

using namespace PlasmaZones;
using PlasmaZones::TestHelpers::IsolatedConfigGuard;

namespace TestIpc {

namespace Target = PhosphorPlacementIpc::Target;
namespace Error = PhosphorPlacementIpc::Error;
namespace Mode = PhosphorPlacementIpc::Mode;
namespace AssignmentSource = PhosphorPlacementIpc::AssignmentSource;

class FakeLayoutsTarget : public QObject, protected PhosphorIpc::IpcCallContext
{
    Q_OBJECT

public:
    QJsonObject getResult;
    QString getErrorCode;
    QString lastGetId;
    QString getErrorMessage;

    QJsonObject saveResult;
    QString saveErrorCode;
    QString saveErrorMessage;
    QJsonObject saveErrorDetail;
    QJsonObject lastSavedPayload;
    int saveCalls = 0;

    QJsonObject importResult;
    QString importErrorCode;
    QString importErrorMessage;

    QString exportErrorCode;
    QString exportErrorMessage;
    QString lastExportId;
    QString lastExportPath;

    Q_INVOKABLE QJsonObject get(const QString& id)
    {
        lastGetId = id;
        if (!getErrorCode.isEmpty()) {
            sendErrorReply(getErrorCode, getErrorMessage);
            return {};
        }
        return getResult;
    }

    Q_INVOKABLE QJsonObject save(const QJsonObject& layout)
    {
        ++saveCalls;
        lastSavedPayload = layout;
        if (!saveErrorCode.isEmpty()) {
            sendErrorReply(saveErrorCode, saveErrorMessage, saveErrorDetail);
            return {};
        }
        return saveResult;
    }

    Q_INVOKABLE QJsonObject importFile(const QString& path)
    {
        Q_UNUSED(path)
        if (!importErrorCode.isEmpty()) {
            sendErrorReply(importErrorCode, importErrorMessage);
            return {};
        }
        return importResult;
    }

    Q_INVOKABLE void exportFile(const QString& id, const QString& path)
    {
        lastExportId = id;
        lastExportPath = path;
        if (!exportErrorCode.isEmpty()) {
            sendErrorReply(exportErrorCode, exportErrorMessage);
        }
    }

Q_SIGNALS:
    void changed(const QJsonObject& change);
};

class FakeAssignmentsTarget : public QObject, protected PhosphorIpc::IpcCallContext
{
    Q_OBJECT

public:
    PhosphorPlacementIpc::AssignmentInfo resolveResult;
    QString resolveErrorCode;
    QList<PhosphorPlacementIpc::ScreenStateInfo> stateList;
    QString statesErrorCode;
    QJsonArray lastApplyChanges;
    bool lastApplySessionOnly = true;
    int applyCalls = 0;
    QString applyErrorCode;
    QString applyErrorMessage;

    Q_INVOKABLE QJsonObject resolve(const QString& screen, int desktop, const QString& activity)
    {
        Q_UNUSED(screen)
        Q_UNUSED(desktop)
        Q_UNUSED(activity)
        if (!resolveErrorCode.isEmpty()) {
            sendErrorReply(resolveErrorCode, QStringLiteral("resolve failed"));
            return {};
        }
        return resolveResult.toJson();
    }

    Q_INVOKABLE QJsonArray states()
    {
        if (!statesErrorCode.isEmpty()) {
            sendErrorReply(statesErrorCode, QStringLiteral("states failed"));
            return {};
        }
        return PhosphorPlacementIpc::listToJson(stateList);
    }

    Q_INVOKABLE QJsonObject apply(const QJsonArray& changes, bool sessionOnly)
    {
        ++applyCalls;
        lastApplyChanges = changes;
        lastApplySessionOnly = sessionOnly;
        // Enforce assignmentchanges.cpp:148-159 validation: desktop < 1 and
        // empty activity keys are unconditionally rejected with INVALID_ARG.
        for (const QJsonValue& item : changes) {
            const QJsonObject obj = item.toObject();
            if (obj.contains(QStringLiteral("desktop")) && obj.value(QStringLiteral("desktop")).toInt(-1) < 1) {
                sendErrorReply(QString::fromLatin1(PhosphorIpc::ErrorCode::InvalidArg),
                               QStringLiteral("'desktop' is not a number from 1"));
                return {};
            }
            if (obj.contains(QStringLiteral("activity"))
                && obj.value(QStringLiteral("activity")).toString().isEmpty()) {
                sendErrorReply(QString::fromLatin1(PhosphorIpc::ErrorCode::InvalidArg),
                               QStringLiteral("'activity' is not the ID of an activity"));
                return {};
            }
        }
        if (!applyErrorCode.isEmpty()) {
            sendErrorReply(applyErrorCode, applyErrorMessage);
            return {};
        }
        return QJsonObject{{QStringLiteral("revision"), 1}};
    }

Q_SIGNALS:
    void changed(const QJsonObject& change);
};

class FakeScreensTarget : public QObject, protected PhosphorIpc::IpcCallContext
{
    Q_OBJECT

public:
    QList<PhosphorPlacementIpc::ScreenInfo> screenList;

    Q_INVOKABLE QJsonArray list()
    {
        return PhosphorPlacementIpc::listToJson(screenList);
    }

    Q_INVOKABLE QJsonObject get(const QString& screen)
    {
        for (const auto& info : std::as_const(screenList)) {
            if (info.screen == screen) {
                return info.toJson();
            }
            for (const auto& part : info.parts) {
                if (part.screen == screen) {
                    PhosphorPlacementIpc::ScreenInfo partInfo;
                    partInfo.screen = part.screen;
                    partInfo.name = part.name;
                    partInfo.geometry = part.geometry;
                    partInfo.availableGeometry = part.availableGeometry;
                    partInfo.primary = part.primary;
                    partInfo.pixelSize = part.pixelSize;
                    partInfo.pixelSizeKnown = part.pixelSizeKnown;
                    partInfo.monitor = info.screen;
                    partInfo.index = part.index;
                    partInfo.region = part.region;
                    return partInfo.toJson();
                }
            }
        }
        sendErrorReply(QString::fromLatin1(PhosphorIpc::ErrorCode::NoScreen), QStringLiteral("no screen"));
        return {};
    }

Q_SIGNALS:
    void changed(const QJsonObject& change);
};

class FakeDesktopsTarget : public QObject, protected PhosphorIpc::IpcCallContext
{
    Q_OBJECT

public:
    QList<PhosphorPlacementIpc::DesktopInfo> desktopList;
    PhosphorPlacementIpc::ActivityList activityList;

    Q_INVOKABLE QJsonArray list()
    {
        return PhosphorPlacementIpc::listToJson(desktopList);
    }

    Q_INVOKABLE QJsonObject activities()
    {
        return activityList.toJson();
    }

Q_SIGNALS:
    void changed(const QJsonObject& change);
    void activitiesChanged(const QJsonObject& change);
};

class FakeSettingsTarget : public QObject, protected PhosphorIpc::IpcCallContext
{
    Q_OBJECT

public:
    QJsonObject values;

    Q_INVOKABLE QJsonObject get(const QJsonArray& keys)
    {
        if (keys.isEmpty()) {
            return values;
        }
        QJsonObject out;
        for (const QJsonValue& keyVal : keys) {
            const QString key = keyVal.toString();
            if (values.contains(key)) {
                out.insert(key, values.value(key));
            }
        }
        return out;
    }

Q_SIGNALS:
    void changed(const QJsonObject& change);
};

/// In-process fake placement IPC server over an isolated socket.
/// Declares IpcRouter LAST so targets always outlive router registration.
struct FakePlacementServer
{
    QTemporaryDir dir;
    QString socketPath;
    FakeLayoutsTarget layouts;
    FakeAssignmentsTarget assignments;
    FakeScreensTarget screens;
    FakeDesktopsTarget desktops;
    FakeSettingsTarget settings;
    PhosphorIpc::IpcRouter router;

    FakePlacementServer()
    {
        if (!dir.isValid()) {
            return;
        }
        socketPath = dir.filePath(QStringLiteral("placement.sock"));
        (void)router.registerTarget(QString(Target::Layouts), &layouts);
        (void)router.registerTarget(QString(Target::Assignments), &assignments);
        (void)router.registerTarget(QString(Target::Screens), &screens);
        (void)router.registerTarget(QString(Target::Desktops), &desktops);
        (void)router.registerTarget(QString(Target::Settings), &settings);
    }

    ~FakePlacementServer()
    {
        router.stop();
    }

    bool start()
    {
        return !socketPath.isEmpty() && router.start(socketPath);
    }
};

} // namespace TestIpc

using TestIpc::FakePlacementServer;
namespace Error = PhosphorPlacementIpc::Error;
namespace Mode = PhosphorPlacementIpc::Mode;
namespace AssignmentSource = PhosphorPlacementIpc::AssignmentSource;

class TestIpcLayoutService : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        PlasmaZones::initPlasmaZonesHost();
    }

    void updateLayoutReportsDaemonRefusal()
    {
        FakePlacementServer server;
        QVERIFY(server.start());
        server.layouts.saveErrorCode = QString::fromLatin1(PhosphorIpc::ErrorCode::InvalidArg);
        server.layouts.saveErrorMessage = QStringLiteral("bad layout");

        EditorIpcClient client(server.socketPath);
        client.start();
        QTRY_VERIFY(client.isConnected());

        IpcLayoutService service(&client);
        QSignalSpy errors(&service, &ILayoutService::errorOccurred);

        bool callbackRan = false;
        bool result = true;
        service.updateLayout(QStringLiteral("{\"id\":\"x\"}"), this, [&](bool ok) {
            callbackRan = true;
            result = ok;
        });

        QTRY_VERIFY(callbackRan);
        QVERIFY(!result);
        QCOMPARE(errors.count(), 1);
        QVERIFY(!errors.constFirst().constFirst().toString().isEmpty());
    }

    void updateLayoutRejectsEmptyObjectResult()
    {
        FakePlacementServer server;
        QVERIFY(server.start());
        server.layouts.saveResult = QJsonObject{};

        EditorIpcClient client(server.socketPath);
        client.start();
        QTRY_VERIFY(client.isConnected());

        IpcLayoutService service(&client);
        QSignalSpy errors(&service, &ILayoutService::errorOccurred);

        bool callbackRan = false;
        bool result = true;
        service.updateLayout(QStringLiteral("{\"id\":\"x\"}"), this, [&](bool ok) {
            callbackRan = true;
            result = ok;
        });

        QTRY_VERIFY(callbackRan);
        QVERIFY(!result);
        QCOMPARE(errors.count(), 1);
    }

    void updateLayoutReportsDaemonAcceptance()
    {
        FakePlacementServer server;
        QVERIFY(server.start());
        server.layouts.saveResult = QJsonObject{{QStringLiteral("id"), QStringLiteral("layout-1")}};

        EditorIpcClient client(server.socketPath);
        client.start();
        QTRY_VERIFY(client.isConnected());

        IpcLayoutService service(&client);
        QSignalSpy errors(&service, &ILayoutService::errorOccurred);

        bool callbackRan = false;
        bool result = false;
        service.updateLayout(QStringLiteral("{\"id\":\"layout-1\"}"), this, [&](bool ok) {
            callbackRan = true;
            result = ok;
        });

        QTRY_VERIFY(callbackRan);
        QVERIFY(result);
        QCOMPARE(errors.count(), 0);
        QCOMPARE(server.layouts.lastSavedPayload.value(QStringLiteral("id")).toString(), QStringLiteral("layout-1"));
    }

    void createLayoutOmitsIdAndReturnsCreatedId()
    {
        FakePlacementServer server;
        QVERIFY(server.start());
        const QString createdId = QUuid::createUuid().toString();
        server.layouts.saveResult = QJsonObject{{QStringLiteral("id"), createdId}};

        EditorIpcClient client(server.socketPath);
        client.start();
        QTRY_VERIFY(client.isConnected());

        IpcLayoutService service(&client);
        QSignalSpy errors(&service, &ILayoutService::errorOccurred);

        bool callbackRan = false;
        QString returnedId;
        service.createLayout(QStringLiteral("{\"id\":\"draft-id\",\"name\":\"Grid\"}"), this, [&](const QString& id) {
            callbackRan = true;
            returnedId = id;
        });

        QTRY_VERIFY(callbackRan);
        QCOMPARE(returnedId, createdId);
        QCOMPARE(errors.count(), 0);
        QVERIFY(!server.layouts.lastSavedPayload.contains(QStringLiteral("id")));
    }

    void loadLayoutReportsMissingLayoutAndReturnsDocument()
    {
        FakePlacementServer server;
        QVERIFY(server.start());
        server.layouts.getErrorCode = QString::fromLatin1(PhosphorIpc::ErrorCode::NoLayout);
        server.layouts.getErrorMessage = QStringLiteral("no layout");

        EditorIpcClient client(server.socketPath);
        client.start();
        QTRY_VERIFY(client.isConnected());

        IpcLayoutService service(&client);
        QSignalSpy errors(&service, &ILayoutService::errorOccurred);

        bool callbackRan = false;
        QString doc;
        service.loadLayout(QStringLiteral("missing"), this, [&](const QString& json) {
            callbackRan = true;
            doc = json;
        });
        QTRY_VERIFY(callbackRan);
        QVERIFY(doc.isEmpty());
        QCOMPARE(errors.count(), 1);

        server.layouts.getErrorCode.clear();
        server.layouts.getResult =
            QJsonObject{{QStringLiteral("id"), QStringLiteral("x")}, {QStringLiteral("name"), QStringLiteral("Demo")}};
        callbackRan = false;
        service.loadLayout(QStringLiteral("x"), this, [&](const QString& json) {
            callbackRan = true;
            doc = json;
        });
        QTRY_VERIFY(callbackRan);
        QCOMPARE(QJsonDocument::fromJson(doc.toUtf8()).object().value(QStringLiteral("name")).toString(),
                 QStringLiteral("Demo"));
        QCOMPARE(errors.count(), 1);
    }

    void getLayoutIdForScreenFiltersDefaultAndNonSnapping()
    {
        FakePlacementServer server;
        QVERIFY(server.start());

        EditorIpcClient client(server.socketPath);
        client.start();
        QTRY_VERIFY(client.isConnected());

        IpcLayoutService service(&client);

        const auto makeAssignment = [](const QString& screen, const QString& mode, const QString& layout,
                                       const QString& source) {
            PhosphorPlacementIpc::AssignmentInfo info;
            info.screen = screen;
            info.mode = mode;
            info.layout = layout;
            info.source = source;
            return info;
        };

        const auto resolveOnce = [&](const PhosphorPlacementIpc::AssignmentInfo& info) {
            server.assignments.resolveResult = info;
            bool done = false;
            QString out;
            service.getLayoutIdForScreen(QStringLiteral("DP-1"), this, [&](const QString& id) {
                done = true;
                out = id;
            });
            const bool completed = QTest::qWaitFor([&done] {
                return done;
            });
            return completed ? out : QStringLiteral("<timeout>");
        };

        // Default source must return empty so the editor never opens the default layout in place.
        QCOMPARE(resolveOnce(makeAssignment(QStringLiteral("DP-1"), QString(Mode::Snapping),
                                            QStringLiteral("{11111111-1111-1111-1111-111111111111}"),
                                            QString(AssignmentSource::Default))),
                 QString());

        // Tiling mode must return empty.
        QCOMPARE(resolveOnce(makeAssignment(QStringLiteral("DP-1"), QString(Mode::Tiling),
                                            QStringLiteral("autotile:master-stack"), QString(AssignmentSource::Saved))),
                 QString());

        // Saved snapping assignment with mode-only pin (states() carries empty
        // snappingLayoutId) must return empty per discussion #858.
        const QString defaultId = QStringLiteral("{11111111-1111-1111-1111-111111111111}");
        PhosphorPlacementIpc::ScreenStateInfo modePinState;
        modePinState.screen = QStringLiteral("DP-1");
        modePinState.mode = QString(Mode::Snapping);
        modePinState.assignedMode = modePinState.mode;
        modePinState.layoutId = defaultId;
        modePinState.snappingLayoutId = QString();
        server.assignments.stateList = {modePinState};
        QCOMPARE(resolveOnce(makeAssignment(QStringLiteral("DP-1"), QString(Mode::Snapping), defaultId,
                                            QString(AssignmentSource::Saved))),
                 QString());

        // Saved snapping assignment with explicit snappingLayoutId returns the UUID.
        const QString assignedId = QStringLiteral("{22222222-2222-2222-2222-222222222222}");
        PhosphorPlacementIpc::ScreenStateInfo assignedState;
        assignedState.screen = QStringLiteral("DP-1");
        assignedState.mode = QString(Mode::Snapping);
        assignedState.assignedMode = assignedState.mode;
        assignedState.layoutId = assignedId;
        assignedState.snappingLayoutId = assignedId;
        server.assignments.stateList = {assignedState};
        QCOMPARE(resolveOnce(makeAssignment(QStringLiteral("DP-1"), QString(Mode::Snapping), assignedId,
                                            QString(AssignmentSource::Saved))),
                 assignedId);

        // Where the user turned the placement off, the screen keeps its assignment. The editor opens its layout.
        assignedState.mode = QString(Mode::Off);
        server.assignments.stateList = {assignedState};
        auto offAssignment = makeAssignment(QStringLiteral("DP-1"), QString(Mode::Snapping), assignedId,
                                            QString(AssignmentSource::Saved));
        offAssignment.enabled = false;
        QCOMPARE(resolveOnce(offAssignment), assignedId);
    }

    void assignLayoutToScreenOmitsDesktopAndActivity()
    {
        FakePlacementServer server;
        QVERIFY(server.start());

        EditorIpcClient client(server.socketPath);
        client.start();
        QTRY_VERIFY(client.isConnected());

        IpcLayoutService service(&client);
        QSignalSpy errors(&service, &ILayoutService::errorOccurred);

        const QString layoutId = QUuid::createUuid().toString();
        service.assignLayoutToScreen(QStringLiteral("MON-1"), layoutId);
        QTRY_COMPARE(server.assignments.applyCalls, 1);

        // FIFO fence to ensure the apply reply has arrived on the client.
        bool fenceDone = false;
        server.layouts.getResult = QJsonObject{{QStringLiteral("id"), layoutId}};
        service.loadLayout(layoutId, this, [&](const QString&) {
            fenceDone = true;
        });
        QTRY_VERIFY(fenceDone);

        QCOMPARE(errors.count(), 0);
        QCOMPARE(server.assignments.lastApplySessionOnly, false);
        QCOMPARE(server.assignments.lastApplyChanges.size(), 1);
        const QJsonObject change = server.assignments.lastApplyChanges.first().toObject();
        QCOMPARE(change.value(QStringLiteral("screen")).toString(), QStringLiteral("MON-1"));
        QCOMPARE(change.value(QStringLiteral("mode")).toString(), QString(Mode::Snapping));
        QCOMPARE(change.value(QStringLiteral("layout")).toString(), layoutId);
        QVERIFY(!change.contains(QStringLiteral("desktop")));
        QVERIFY(!change.contains(QStringLiteral("activity")));
    }

    void destroyedContextSkipsAsyncCallback()
    {
        FakePlacementServer server;
        QVERIFY(server.start());
        server.layouts.getResult = QJsonObject{{QStringLiteral("id"), QStringLiteral("x")}};

        EditorIpcClient client(server.socketPath);
        client.start();
        QTRY_VERIFY(client.isConnected());

        IpcLayoutService service(&client);
        auto context = std::make_unique<QObject>();
        bool callbackRan = false;
        service.loadLayout(QStringLiteral("x"), context.get(), [&](const QString&) {
            callbackRan = true;
        });
        context.reset();

        // FIFO fence call on the same connection to ensure the earlier reply has been processed.
        bool fenceDone = false;
        service.loadLayout(QStringLiteral("x"), this, [&](const QString&) {
            fenceDone = true;
        });
        QTRY_VERIFY(fenceDone);
        QVERIFY(!callbackRan);
    }

    void editorControllerAsyncScreensDesktopsGapsAndSaveAndClose()
    {
        IsolatedConfigGuard guard;
        FakePlacementServer server;
        QVERIFY(server.start());

        PhosphorPlacementIpc::ScreenInfo monitor;
        monitor.screen = QStringLiteral("MON-1");
        monitor.output = QStringLiteral("DP-1");
        monitor.name = QStringLiteral("Monitor 1");
        monitor.geometry = QRect(0, 0, 2560, 1440);
        monitor.availableGeometry = QRect(0, 40, 2560, 1400);
        monitor.primary = true;
        monitor.pixelSize = QSize(3840, 2160);
        monitor.pixelSizeKnown = true;
        server.screens.screenList = {monitor};

        PhosphorPlacementIpc::DesktopInfo d1;
        d1.number = 1;
        d1.id = QStringLiteral("d1");
        d1.name = QStringLiteral("One");
        PhosphorPlacementIpc::DesktopInfo d2;
        d2.number = 2;
        d2.id = QStringLiteral("d2");
        d2.name = QStringLiteral("Two");
        server.desktops.desktopList = {d1, d2};

        PhosphorPlacementIpc::ActivityInfo act1;
        act1.id = QStringLiteral("act-1");
        act1.name = QStringLiteral("Work");
        server.desktops.activityList.available = true;
        server.desktops.activityList.current = QStringLiteral("act-1");
        server.desktops.activityList.activities = {act1};
        server.settings.values = QJsonObject{
            {QStringLiteral("innerGap"), 14},
            {QStringLiteral("outerGap"), 22},
            {QStringLiteral("usePerSideOuterGap"), false},
            {QStringLiteral("outerGapTop"), 22},
            {QStringLiteral("outerGapBottom"), 22},
            {QStringLiteral("outerGapLeft"), 22},
            {QStringLiteral("outerGapRight"), 22},
            {QStringLiteral("overlayDisplayMode"), 1},
        };

        EditorController controller(server.socketPath);
        QTRY_COMPARE(controller.availableScreenIds(), QStringList{QStringLiteral("MON-1")});
        QTRY_COMPARE(controller.virtualDesktopCount(), 2);
        QCOMPARE(controller.virtualDesktopNames(), (QStringList{QStringLiteral("One"), QStringLiteral("Two")}));
        QTRY_VERIFY(controller.activitiesAvailable());
        QCOMPARE(controller.availableActivities().size(), 1);
        QTRY_COMPARE(controller.gaps()->globalZonePadding(), 14);
        QCOMPARE(controller.globalOverlayDisplayMode(), 1);

        // Create a new layout, add a zone, and verify saveAndClose rejects on error and closes on success.
        controller.createNewLayout();
        controller.addZone(0.0, 0.0, 0.5, 1.0);
        QVERIFY(controller.hasUnsavedChanges());

        QSignalSpy closedSpy(&controller, &EditorController::editorClosed);
        QSignalSpy savedSpy(&controller, &EditorController::layoutSaved);
        QSignalSpy serviceErrSpy(&controller, &EditorController::serviceErrorOccurred);

        server.layouts.saveErrorCode = QString::fromLatin1(PhosphorIpc::ErrorCode::WriteFailed);
        server.layouts.saveErrorMessage = QStringLiteral("disk full");
        controller.saveAndClose();
        QTRY_COMPARE(serviceErrSpy.count(), 1);
        QVERIFY(!controller.isSaving());
        QVERIFY(controller.hasUnsavedChanges());
        QCOMPARE(closedSpy.count(), 0);

        // Now accept the save -> layoutSaved + editorClosed fire and dirty clears.
        const QString savedId = QUuid::createUuid().toString();
        server.layouts.saveErrorCode.clear();
        server.layouts.saveResult = QJsonObject{{QStringLiteral("id"), savedId}};
        controller.saveAndClose();
        QTRY_COMPARE(savedSpy.count(), 1);
        QCOMPARE(closedSpy.count(), 1);
        QVERIFY(!controller.isSaving());
        QVERIFY(!controller.hasUnsavedChanges());
        QCOMPARE(controller.layoutId(), savedId);
    }

    void editorControllerAsyncImportAndExport()
    {
        IsolatedConfigGuard guard;
        FakePlacementServer server;
        QVERIFY(server.start());

        EditorController controller(server.socketPath);
        // Wait until IPC connection settles before issuing import/export.
        PhosphorPlacementIpc::ScreenInfo monitor;
        monitor.screen = QStringLiteral("MON-1");
        monitor.output = QStringLiteral("DP-1");
        monitor.geometry = QRect(0, 0, 1920, 1080);
        monitor.availableGeometry = QRect(0, 0, 1920, 1080);
        monitor.primary = true;
        server.screens.screenList = {monitor};
        QTRY_COMPARE(controller.availableScreenIds(), QStringList{QStringLiteral("MON-1")});

        const QString importedId = QUuid::createUuid().toString();
        const QJsonObject zone{
            {QLatin1String(::PhosphorZones::ZoneJsonKeys::Id), QUuid::createUuid().toString()},
            {QLatin1String(::PhosphorZones::ZoneJsonKeys::Name), QStringLiteral("Zone 1")},
            {QLatin1String(::PhosphorZones::ZoneJsonKeys::ZoneNumber), 1},
            {QLatin1String(::PhosphorZones::ZoneJsonKeys::RelativeGeometry),
             QJsonObject{{QStringLiteral("x"), 0.0},
                         {QStringLiteral("y"), 0.0},
                         {QStringLiteral("width"), 1.0},
                         {QStringLiteral("height"), 1.0}}},
        };
        server.layouts.importResult = QJsonObject{
            {QLatin1String(::PhosphorZones::ZoneJsonKeys::Id), importedId},
            {QLatin1String(::PhosphorZones::ZoneJsonKeys::Name), QStringLiteral("Imported")},
            {QLatin1String(::PhosphorZones::ZoneJsonKeys::Zones), QJsonArray{zone}},
            {QStringLiteral("kind"), QString(PhosphorPlacementIpc::LayoutKind::Zones)},
        };

        controller.importLayout(QStringLiteral("/tmp/imported.json"));
        QTRY_COMPARE(controller.layoutId(), importedId);
        QCOMPARE(controller.layoutName(), QStringLiteral("Imported"));
        QVERIFY(!controller.hasUnsavedChanges());

        // Export succeeds cleanly.
        QSignalSpy exportedSpy(&controller, &EditorController::layoutExported);
        QSignalSpy exportFailSpy(&controller, &EditorController::layoutExportFailed);
        controller.exportLayout(QStringLiteral("/tmp/exported.json"));
        QTRY_COMPARE(exportedSpy.count(), 1);
        QCOMPARE(exportFailSpy.count(), 0);
        QCOMPARE(server.layouts.lastExportId, importedId);
        QCOMPARE(server.layouts.lastExportPath, QStringLiteral("/tmp/exported.json"));

        // Export failure surfaces layoutExportFailed.
        server.layouts.exportErrorCode = QString(Error::FileError);
        server.layouts.exportErrorMessage = QStringLiteral("permission denied");
        controller.exportLayout(QStringLiteral("/tmp/readonly.json"));
        QTRY_COMPARE(exportFailSpy.count(), 1);
    }

    void startupRequestLaunchLoadsAssignedLayoutWithoutClobber()
    {
        IsolatedConfigGuard guard;
        FakePlacementServer server;
        QVERIFY(server.start());

        const QString assignedId = QUuid::createUuid().toString();
        server.assignments.resolveResult.screen = QStringLiteral("MON-1");
        server.assignments.resolveResult.mode = QString(Mode::Snapping);
        server.assignments.resolveResult.layout = assignedId;
        server.assignments.resolveResult.source = QString(AssignmentSource::Saved);

        PhosphorPlacementIpc::ScreenStateInfo state;
        state.screen = QStringLiteral("MON-1");
        state.mode = QString(Mode::Snapping);
        state.assignedMode = state.mode;
        state.layoutId = assignedId;
        state.snappingLayoutId = assignedId;
        server.assignments.stateList = {state};

        const QJsonObject zone{
            {QLatin1String(::PhosphorZones::ZoneJsonKeys::Id), QUuid::createUuid().toString()},
            {QLatin1String(::PhosphorZones::ZoneJsonKeys::Name), QStringLiteral("Main")},
            {QLatin1String(::PhosphorZones::ZoneJsonKeys::ZoneNumber), 1},
            {QLatin1String(::PhosphorZones::ZoneJsonKeys::RelativeGeometry),
             QJsonObject{{QStringLiteral("x"), 0.0},
                         {QStringLiteral("y"), 0.0},
                         {QStringLiteral("width"), 1.0},
                         {QStringLiteral("height"), 1.0}}},
        };
        server.layouts.getResult = QJsonObject{
            {QLatin1String(::PhosphorZones::ZoneJsonKeys::Id), assignedId},
            {QLatin1String(::PhosphorZones::ZoneJsonKeys::Name), QStringLiteral("Assigned Layout")},
            {QLatin1String(::PhosphorZones::ZoneJsonKeys::Zones), QJsonArray{zone}},
        };

        EditorController controller(server.socketPath);
        controller.requestLaunch(QStringLiteral("MON-1"), QString(), /*createNew*/ false, /*preview*/ false);
        // EditorWindow.qml's Component.onCompleted checks !controller.loading
        // before calling createNewLayout(); loading must already be true here.
        QVERIFY(controller.isLoading());

        QTRY_COMPARE(controller.layoutId(), assignedId);
        QCOMPARE(controller.layoutName(), QStringLiteral("Assigned Layout"));
        QVERIFY(!controller.isLoading());
        QVERIFY(!controller.hasUnsavedChanges());
    }

    void applyTargetScreenFallbackCreatesNewLayoutWhenLoadFails()
    {
        IsolatedConfigGuard guard;
        FakePlacementServer server;
        QVERIFY(server.start());

        const QString missingId = QUuid::createUuid().toString();
        server.assignments.resolveResult.screen = QStringLiteral("MON-2");
        server.assignments.resolveResult.mode = QString(Mode::Snapping);
        server.assignments.resolveResult.layout = missingId;
        server.assignments.resolveResult.source = QString(AssignmentSource::Saved);

        PhosphorPlacementIpc::ScreenStateInfo state;
        state.screen = QStringLiteral("MON-2");
        state.mode = QString(Mode::Snapping);
        state.assignedMode = state.mode;
        state.layoutId = missingId;
        state.snappingLayoutId = missingId;
        server.assignments.stateList = {state};

        server.layouts.getErrorCode = QString::fromLatin1(PhosphorIpc::ErrorCode::NoLayout);
        server.layouts.getErrorMessage = QStringLiteral("missing");

        EditorController controller(server.socketPath);
        controller.setTargetScreen(QStringLiteral("MON-2"));
        QVERIFY(controller.isLoading());

        QTRY_VERIFY(!controller.isLoading());
        QVERIFY(!controller.layoutId().isEmpty());
        QVERIFY(controller.layoutId() != missingId);
        QCOMPARE(server.layouts.lastGetId, missingId);
        QVERIFY(controller.hasUnsavedChanges());
    }

    void autotileAlgorithmSaveOmitsZonesAndReadOnlyFields()
    {
        IsolatedConfigGuard guard;
        FakePlacementServer server;
        QVERIFY(server.start());

        const QString algoId = QStringLiteral("autotile:master-stack");
        server.layouts.getResult = QJsonObject{
            {QLatin1String(::PhosphorZones::ZoneJsonKeys::Id), algoId},
            {QLatin1String(::PhosphorZones::ZoneJsonKeys::Name), QStringLiteral("Master Stack")},
            {QLatin1String(::PhosphorZones::ZoneJsonKeys::Zones), QJsonArray{}},
        };
        server.layouts.saveResult = QJsonObject{{QStringLiteral("id"), algoId}};

        EditorController controller(server.socketPath);
        controller.loadLayout(algoId);
        QTRY_COMPARE(controller.layoutId(), algoId);

        controller.gaps()->setZonePadding(16);
        QVERIFY(controller.hasUnsavedChanges());

        QSignalSpy savedSpy(&controller, &EditorController::layoutSaved);
        controller.saveLayout();
        QTRY_COMPARE(savedSpy.count(), 1);
        QVERIFY(!controller.hasUnsavedChanges());

        const QJsonObject saved = server.layouts.lastSavedPayload;
        QCOMPARE(saved.value(QLatin1String(::PhosphorZones::ZoneJsonKeys::Id)).toString(), algoId);
        QCOMPARE(saved.value(QLatin1String(::PhosphorZones::ZoneJsonKeys::ZonePadding)).toInt(), 16);
        QVERIFY(!saved.contains(QLatin1String(::PhosphorZones::ZoneJsonKeys::Zones)));
        QVERIFY(!saved.contains(QLatin1String(::PhosphorZones::ZoneJsonKeys::Name)));
        QVERIFY(!saved.contains(QLatin1String(::PhosphorZones::ZoneJsonKeys::UseFullScreenGeometry)));
        QVERIFY(!saved.contains(QLatin1String(::PhosphorZones::ZoneJsonKeys::FixedGeometryInDevicePixels)));
        QVERIFY(!saved.contains(QLatin1String(::PhosphorZones::ZoneJsonKeys::AspectRatioClassKey)));
    }

    void scrollingTemplateSaveNormalizesEmptyPresetsAndOverlongDescription()
    {
        IsolatedConfigGuard guard;
        FakePlacementServer server;
        QVERIFY(server.start());

        const QString savedId = QUuid::createUuid().toString();
        server.layouts.saveResult = QJsonObject{{QStringLiteral("id"), savedId}};

        EditorController controller(server.socketPath);
        // Wait for IPC connection so template save routes over IPC instead of offline fallback.
        PhosphorPlacementIpc::ScreenInfo monitor;
        monitor.screen = QStringLiteral("MON-1");
        monitor.geometry = QRect(0, 0, 1920, 1080);
        monitor.availableGeometry = QRect(0, 0, 1920, 1080);
        monitor.primary = true;
        server.screens.screenList = {monitor};
        QTRY_COMPARE(controller.availableScreenIds(), QStringList{QStringLiteral("MON-1")});

        controller.createNewScrollingTemplate();
        controller.setLayoutName(QStringLiteral("  Trimmed Name  "));
        const QString longDesc = QString(PhosphorEngineRuntime::MaxTemplateDescriptionLength + 40, QLatin1Char('a'));
        // Seed an overlong untrimmed description through resetState (as a
        // legacy file on disk could carry) so toWirePayload() itself must trim
        // and clamp it before layouts.save().
        QVariantMap state = controller.scrollingTemplate()->snapshot();
        const QString paddedDesc = QStringLiteral("  ") + longDesc + QStringLiteral("  ");
        state[QStringLiteral("description")] = paddedDesc;
        controller.scrollingTemplate()->resetState(state, /*isSystem*/ false);
        // Clear all preset widths while default width kind is still Preset.
        controller.scrollingTemplate()->setPresetWidths(QVariantList{});

        QSignalSpy savedSpy(&controller, &EditorController::layoutSaved);
        controller.saveLayout();
        QTRY_COMPARE(savedSpy.count(), 1);
        QCOMPARE(controller.layoutId(), savedId);
        QCOMPARE(controller.layoutName(), QStringLiteral("Trimmed Name"));

        const QJsonObject payload = server.layouts.lastSavedPayload;
        QCOMPARE(payload.value(QStringLiteral("kind")).toString(), QString(PhosphorPlacementIpc::LayoutKind::Template));
        QCOMPARE(payload.value(QStringLiteral("name")).toString(), QStringLiteral("Trimmed Name"));
        QCOMPARE(payload.value(QStringLiteral("description")).toString().size(),
                 PhosphorEngineRuntime::MaxTemplateDescriptionLength);
        const QJsonObject widthObj = payload.value(QStringLiteral("defaultColumnWidth")).toObject();
        QCOMPARE(widthObj.value(QStringLiteral("kind")).toInt(),
                 static_cast<int>(PhosphorZones::DefaultWidthKindProportion));
        QCOMPARE(widthObj.value(QStringLiteral("presetIndex")).toInt(), 0);
    }

    void inFlightEditDuringSavePreservesDirtyAndSkipsClose()
    {
        IsolatedConfigGuard guard;
        FakePlacementServer server;
        QVERIFY(server.start());

        const QString savedId = QUuid::createUuid().toString();
        server.layouts.saveResult = QJsonObject{{QStringLiteral("id"), savedId}};

        EditorController controller(server.socketPath);
        PhosphorPlacementIpc::ScreenInfo monitor;
        monitor.screen = QStringLiteral("MON-1");
        monitor.geometry = QRect(0, 0, 1920, 1080);
        monitor.availableGeometry = QRect(0, 0, 1920, 1080);
        monitor.primary = true;
        server.screens.screenList = {monitor};
        QTRY_COMPARE(controller.availableScreenIds(), QStringList{QStringLiteral("MON-1")});

        controller.createNewLayout();
        controller.addZone(0.0, 0.0, 0.5, 1.0);

        QSignalSpy savedSpy(&controller, &EditorController::layoutSaved);
        QSignalSpy closedSpy(&controller, &EditorController::editorClosed);

        controller.saveAndClose();
        QVERIFY(controller.isSaving());
        // Mutate the layout synchronously before the IPC reply arrives on the event loop.
        controller.addZone(0.5, 0.0, 0.5, 1.0);

        QTRY_COMPARE(savedSpy.count(), 1);
        QVERIFY(!controller.isSaving());
        QVERIFY(controller.hasUnsavedChanges());
        QCOMPARE(closedSpy.count(), 0);
        QCOMPARE(controller.layoutId(), savedId);
    }

    void selectionChangeDuringSaveDoesNotAbortCloseOrMarkDirty()
    {
        IsolatedConfigGuard guard;
        FakePlacementServer server;
        QVERIFY(server.start());

        const QString savedId = QUuid::createUuid().toString();
        server.layouts.saveResult = QJsonObject{{QStringLiteral("id"), savedId}};

        EditorController controller(server.socketPath);
        PhosphorPlacementIpc::ScreenInfo monitor;
        monitor.screen = QStringLiteral("MON-1");
        monitor.geometry = QRect(0, 0, 1920, 1080);
        monitor.availableGeometry = QRect(0, 0, 1920, 1080);
        monitor.primary = true;
        server.screens.screenList = {monitor};
        QTRY_COMPARE(controller.availableScreenIds(), QStringList{QStringLiteral("MON-1")});

        controller.createNewLayout();
        const QString zoneA = controller.addZone(0.0, 0.0, 0.5, 1.0);
        const QString zoneB = controller.addZone(0.5, 0.0, 0.5, 1.0);
        QVERIFY(!zoneA.isEmpty());
        QVERIFY(!zoneB.isEmpty());

        QSignalSpy savedSpy(&controller, &EditorController::layoutSaved);
        QSignalSpy closedSpy(&controller, &EditorController::editorClosed);

        controller.saveAndClose();
        QVERIFY(controller.isSaving());
        // Selection-only ChangeSelectionCommand during an in-flight save must
        // NOT advance m_editRevision, mark dirty, or abort the post-save close.
        controller.setSelectedZoneIds(QStringList{zoneA});
        controller.setSelectedZoneIds(QStringList{zoneB});

        QTRY_COMPARE(savedSpy.count(), 1);
        QCOMPARE(closedSpy.count(), 1);
        QVERIFY(!controller.isSaving());
        QVERIFY(!controller.hasUnsavedChanges());
        QCOMPARE(controller.layoutId(), savedId);
    }
};

QTEST_MAIN(TestIpcLayoutService)
#include "test_ipc_layout_service.moc"
