// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "EditorCommandLine.h"
#include "EditorController.h"
#include "common/plasmazoneslogging.h"
#include "common/engineruntimenamespace.h"
#include "EditorLaunchController.h"
#include <PhosphorEngineRuntime/AnimationBootstrap.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include "common/hostsettings.h"
#include "common/interfacefontwidgets.h"
#include <PhosphorEngineRuntime/Constants.h>
#include "config/configmigration.h"
#include <PhosphorEngineRuntime/Settings.h>
#include <PhosphorEngineRuntime/Logging.h>
#include "common/appidentity.h"
#include <PhosphorAnimation/PhosphorCurve.h>
#include <PhosphorAnimation/QtQuickClockManager.h>
#include <PhosphorScreens/Resolver.h>
#include "common/translationcatalogs.h"
#include <PhosphorPaths/QmlRuntime.h>
#include "version.h"

#include <QApplication>
#include <QFile>
#include <QScopeGuard>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QObject>
#include <QtQml/qqmlextensionplugin.h>

#include "phosphor_qml_i18n.h"

Q_IMPORT_QML_PLUGIN(Phosphor_DesignPlugin)

using namespace PlasmaZones;

int main(int argc, char* argv[])
{
    // Before anything reads a config or data path.
    PlasmaZones::initPlasmaZonesHost();

    // Ensure D-Bus session bus is reachable when launched from CLI (e.g. IDE terminal)
    // where DBUS_SESSION_BUS_ADDRESS may be unset. Use systemd default path.
    if (qEnvironmentVariableIsEmpty("DBUS_SESSION_BUS_ADDRESS")) {
        const QString runtimeDir = qEnvironmentVariable("XDG_RUNTIME_DIR");
        if (!runtimeDir.isEmpty()) {
            const QString busPath = runtimeDir + QStringLiteral("/bus");
            if (QFile::exists(busPath)) {
                qputenv("DBUS_SESSION_BUS_ADDRESS", QByteArray("unix:path=" + busPath.toUtf8()));
            }
        }
    }

    // The layer-shell QPA registration and the daemon-matched Vulkan /
    // GPU-pin bootstrap that used to sit here existed for the in-editor
    // shader preview, which moved to the settings app along with shader
    // assignment. The editor window is a plain xdg_toplevel rendering on
    // Qt's default OpenGL backend, so it needs neither.

    // Before the first QML engine: the incremental garbage collector of Qt up
    // to 6.12.1 can destroy the wrapper of a live object (QTBUG-152364).
    PhosphorPaths::applyQmlRuntimeFixes();

    // QApplication (not QGuiApplication): the org.kde.desktop QtQuick Controls
    // style (qqc2-desktop-style) renders every control through a QtWidgets
    // QStyle via KQuickStyleItem. That path calls qApp->style(), which requires
    // a QApplication — under a plain QGuiApplication it operates in a degenerate
    // context that fragile third-party QStyle plugins (e.g. Darkly) dereference
    // into a crash on the first paint frame. See discussion #262.
    QApplication app(argc, argv);
    // Before anything can construct a Settings or run the migration: this
    // process may start while the daemon runs on the last readable config,
    // so an unparseable config.json is left in place rather than moved aside
    // (see ConfigMigration::CorruptConfigHandling).
    PlasmaZones::ConfigMigration::setCorruptConfigHandling(
        PlasmaZones::ConfigMigration::CorruptConfigHandling::LeaveInPlace);
    PlasmaZones::loadTranslations(&app);

    app.setApplicationName(QStringLiteral("plasmazones-editor"));
    app.setApplicationVersion(PlasmaZones::VERSION_STRING);
    app.setOrganizationName(QStringLiteral("phosphor-works"));
    app.setOrganizationDomain(QStringLiteral("phosphor-works.org"));
    app.setDesktopFileName(PlasmaZones::AppIdentity::EditorAppId);

    EditorCommandLine commandLine;
    commandLine.process(app);

    // Single-instance: acquire the per-display socket before heavy setup or
    // daemon queries. A second launch forwards its arguments and XDG
    // activation token and exits.
    EditorLaunchController launcher(EditorLaunchController::defaultSocketPath());
    const auto acquireResult = launcher.acquireOrForward(app.arguments(), qEnvironmentVariable("XDG_ACTIVATION_TOKEN"));
    if (acquireResult == EditorLaunchController::AcquireResult::Forwarded) {
        return 0;
    }
    if (acquireResult == EditorLaunchController::AcquireResult::Failed) {
        qCCritical(lcEditor)
            << "Cannot acquire single-instance socket and cannot reach existing editor instance. Exiting.";
        return 1;
    }

    // Extract normalized launch options only in the primary instance so
    // secondary launches do not log duplicate conflict warnings.
    EditorLaunchOptions initialOptions = commandLine.options();

    // Use platform style if available, fall back to Fusion for non-KDE environments
    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) {
        const QString desktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP").toLower();
        if (desktop.contains(QLatin1String("kde")) || desktop.contains(QLatin1String("plasma"))) {
            QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));
        } else {
            QQuickStyle::setStyle(QStringLiteral("Fusion"));
        }
    }

    // Resolve target screen when --screen was omitted. ScreenResolver wraps
    // the daemon call and QGuiApplication::screenAt fallback for virtual
    // screen support.
    if (initialOptions.screenId.isEmpty()) {
        initialOptions.screenId = PhosphorScreens::ScreenResolver::effectiveScreenAtCursor();
    }

    // Bootstrap the per-process PhosphorProfileRegistry so QML
    // `PhosphorMotionAnimation { profile: "..." }` lookups resolve. The
    // shipped tree carries no bundled profile JSONs; the bootstrap loads
    // curves and seeds the animation families, and the per-event timing
    // overrides are applied from config just below. Must outlive the QML
    // engine (Behavior bindings keep registry handles).
    PlasmaZones::AnimationBootstrap animationBootstrap;

    // The editor has no settings UI of its own, but it does animate, and its
    // per-event timing overrides live in the same config key the daemon and
    // the settings app read (`Animations/MotionProfileTree`). Read them once
    // at start-up through a standalone Settings; the editor is a short-lived
    // modal process, so there is nothing to keep live.
    //
    // NOTE the standalone ctor is not a cheap read: it owns a freshly migrated
    // config backend, so constructing it runs the whole migration chain and can
    // WRITE config.json. That is acceptable here — the chain is idempotent and
    // latches per process — but it is a side effect, not a lookup, and it is
    // why this is constructed once rather than on demand.
    // Declared after the bootstrap for the reason bindToSettings documents,
    // even though this call passes keepLive=false and wires no connections:
    // the ordering is what makes a later change to true safe.
    PlasmaZones::Settings editorMotionSettings;
    // The same wiring the settings app does, through the same helper. keepLive
    // is false because this is a short-lived modal process: it reads once at
    // start-up and has nothing to keep current.
    animationBootstrap.bindToSettings(editorMotionSettings, /*keepLive=*/false);

    // Publish the bootstrap-owned registries + a fresh clock manager as
    // the QML-side defaults. Phase A3 of the architecture refactor
    // retired the prior `PhosphorProfileRegistry::instance()` /
    // `QtQuickClockManager::instance()` Meyers singletons — composition
    // roots own and publish their own.
    PhosphorAnimation::QtQuickClockManager clockManager;
    PhosphorAnimation::PhosphorCurve::setDefaultRegistry(animationBootstrap.curveRegistry());
    PhosphorAnimation::PhosphorProfileRegistry::setDefaultRegistry(animationBootstrap.profileRegistry());
    PhosphorAnimation::QtQuickClockManager::setDefaultManager(&clockManager);
    auto unpublishAnimationDefaults = qScopeGuard([] {
        PhosphorAnimation::PhosphorCurve::setDefaultRegistry(nullptr);
        PhosphorAnimation::PhosphorProfileRegistry::setDefaultRegistry(nullptr);
        PhosphorAnimation::QtQuickClockManager::setDefaultManager(nullptr);
    });

    // Create the editor controller. It wires up services and loads the local
    // JSON config and layouts, and makes only a fixed number of bounded
    // blocking D-Bus round trips to the daemon: the batched gap and overlay
    // settings read, and the primary screen's scale for the local layout
    // recalc. Each is capped by the daemon call timeout and fails fast when
    // the daemon is not on the bus. Heavy daemon work (loadLayout,
    // createNewLayout) runs only when controller.requestLaunch() executes.
    EditorController controller;

    // Apply the initial launch options before loading QML so the window opens
    // on the target screen and layout.
    controller.requestLaunch(initialOptions.screenId, initialOptions.layoutId, initialOptions.createNew,
                             initialOptions.preview, initialOptions.templateId, initialOptions.newTemplate);

    // Set up QML engine
    QQmlApplicationEngine engine;

    // Set up i18n for QML (makes i18n() available in QML)
    auto* localizedContext = new PhosphorLocalizedContext(&engine);
    engine.rootContext()->setContextObject(localizedContext);

    // Expose controller to QML
    engine.rootContext()->setContextProperty(QStringLiteral("editorController"), &controller);

    // Screen list: editorController.screenModel provides VS-aware entries.
    // Legacy "availableScreens" context property removed — QML uses screenModel directly.

    // Before the window loads, so that it shows in the interface font at once.
    const auto interfaceFont = PlasmaZones::makeWidgetInterfaceFont(engine);

    // Load main QML (Window starts with visible:false — QML calls
    // editorController.showFullScreenOnTargetScreen() which sets screen from C++)
    engine.loadFromModule("org.plasmazones.editor", "EditorWindow");

    if (engine.rootObjects().isEmpty()) {
        qCCritical(PlasmaZones::lcEditor) << "Editor: Failed to load EditorWindow.qml";
        return -1;
    }

    // Attach the controller after EditorWindow.qml loads so any activation
    // parked during startup delivers after the QWindow and QML Connections
    // exist. EditorLaunchController holds a QPointer to controller, so reverse
    // destruction order at shutdown is safe.
    launcher.setController(&controller);

    // Ensure QML objects are destroyed cleanly before the engine goes out of scope.
    // Without this, the C++ destruction order (engine before controller) can race
    // with deferred-delete processing of QML items that have KDE style helpers,
    // causing a crash in QQmlData::destroyed() (QTBUG-style lifecycle issue).
    QObject::connect(&app, &QGuiApplication::aboutToQuit, &engine, [&engine, &controller]() {
        // Write any queued editor-settings change first and stop the save
        // timer before tearing down QML.
        controller.flushEditorSettingsForShutdown();
        // Process any pending deferred deletes before tearing down the engine
        QCoreApplication::processEvents(QEventLoop::AllEvents);
        // Explicitly delete root QML objects while the engine is still alive
        const auto roots = engine.rootObjects();
        for (QObject* obj : roots) {
            delete obj;
        }
    });

    return app.exec();
}
