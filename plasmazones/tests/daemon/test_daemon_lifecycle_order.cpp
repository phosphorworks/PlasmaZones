// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_daemon_lifecycle_order.cpp
 * @brief Ordering contracts in plasmazonesd's startup and shutdown that no
 *        fixture can observe, pinned by reading the source.
 *
 * Neither main() nor a running Daemon can be stood up in a unit test (both
 * need a Wayland compositor, KWin on the bus and kglobalacceld), so, like
 * test_connect_sweep_ordering, this pins a textual ORDER, not a behavior. It
 * is brittle against renaming the calls it looks for, and fails loudly when
 * one of them is not found rather than passing on a missing match.
 *
 *  - Shutdown releases the shortcut grabs before stopping placement IPC.
 *    KGlobalAccel keys a shortcut by component and action name alone, so the
 *    setInactive and unregister calls the release sends would ungrab the keys
 *    of a --replace successor that registered first. The release is in
 *    EngineRuntime::stop(), the IPC sockets are plasmazonesd's: the runtime
 *    emits servicesClosing() after the release, and Daemon stops placement IPC
 *    in the handler (withdrawFromIpc), directly connected.
 *  - EngineRuntime::stop() tears dynamic workspaces down before both. The
 *    teardown unregisters the named-workspace chords and gives KWin back its
 *    desktop chords, which needs the shortcut Registry still alive, and a
 *    restore sent after IPC stops could hand the chords back to KWin
 *    underneath a successor that already took them.
 *  - main() selects Vulkan before the Daemon builds the first QQuickWindow,
 *    and stops with a status the unit does not restart when Vulkan is not
 *    available.
 *  - The exit status main() uses for a session it does not serve is listed in
 *    RestartPreventExitStatus= of plasmazones.service and of the units the
 *    Nix and Home Manager modules declare, so systemd neither restarts the
 *    daemon for it nor reports the start as a success.
 *  - org.phosphor_works.Placement.service.in is retired and absent. Every unit
 *    definition gates startup in its unit section with
 *    AssertEnvironment=XDG_CURRENT_DESKTOP=KDE, not ConditionEnvironment=.
 */

#include <QFile>
#include <QList>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QTest>

#include <utility>

namespace {

QString readFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    return QString::fromUtf8(file.readAll());
}

/// A file of this tree, relative to plasmazones/.
QString readSource(const QString& relativePath)
{
    return readFile(QStringLiteral(P_SOURCE_DIR) + relativePath);
}

/// A file of the engine runtime in the pinned phosphor-engine-libs tree, relative to
/// libs/phosphor-engine-runtime.
QString readRuntimeSource(const QString& relativePath)
{
    return readFile(QStringLiteral(P_RUNTIME_SOURCE_DIR) + relativePath);
}

/// The body of the free or member function whose definition starts with
/// @p signature: from the signature to the first closing brace in column 0.
QString functionBody(const QString& source, const QString& signature)
{
    const qsizetype start = source.indexOf(signature);
    if (start < 0) {
        return {};
    }
    const qsizetype end = source.indexOf(QStringLiteral("\n}\n"), start);
    if (end < 0) {
        return {};
    }
    // Whole-line comments out, so a comment that names a call cannot stand in
    // for the call when the order is checked.
    static const QRegularExpression commentLine(QStringLiteral(R"(^[ \t]*/{2}.*$)"),
                                                QRegularExpression::MultilineOption);
    return source.mid(start, end - start).remove(commentLine);
}

/// The statuses a unit lists in RestartPreventExitStatus=, matched by
/// @p pattern, whose first capture is the space-separated list.
QStringList restartPreventStatuses(const QString& unit, const QString& pattern)
{
    const QRegularExpression re(pattern, QRegularExpression::MultilineOption);
    const QRegularExpressionMatch match = re.match(unit);
    return match.hasMatch() ? match.captured(1).split(QLatin1Char(' '), Qt::SkipEmptyParts) : QStringList();
}

/// Extract a systemd INI section (from `[Section]` until the next `[Header]` or EOF).
QString iniSection(const QString& unit, const QString& header)
{
    const QRegularExpression startRe(QStringLiteral(R"(^\[%1\]\s*$)").arg(QRegularExpression::escape(header)),
                                     QRegularExpression::MultilineOption);
    const QRegularExpressionMatch startMatch = startRe.match(unit);
    if (!startMatch.hasMatch()) {
        return {};
    }
    const qsizetype bodyStart = startMatch.capturedEnd();
    const QRegularExpression nextHeader(QStringLiteral(R"(^\[[^\]]+\]\s*$)"), QRegularExpression::MultilineOption);
    const QRegularExpressionMatch nextMatch = nextHeader.match(unit, bodyStart);
    return nextMatch.hasMatch() ? unit.mid(bodyStart, nextMatch.capturedStart() - bodyStart) : unit.mid(bodyStart);
}

/// Extract the body of a Nix attribute block (`<name> = { ... };`) using brace depth.
QString nixAttrBlock(const QString& source, const QString& attrName)
{
    const QRegularExpression startRe(QStringLiteral(R"(^\s*%1\s*=\s*\{)").arg(QRegularExpression::escape(attrName)),
                                     QRegularExpression::MultilineOption);
    const QRegularExpressionMatch startMatch = startRe.match(source);
    if (!startMatch.hasMatch()) {
        return {};
    }
    const qsizetype bodyStart = startMatch.capturedEnd();
    int depth = 1;
    for (qsizetype i = bodyStart; i < source.size(); ++i) {
        const QChar ch = source.at(i);
        if (ch == QLatin1Char('{')) {
            ++depth;
        } else if (ch == QLatin1Char('}')) {
            --depth;
            if (depth == 0) {
                return source.mid(bodyStart, i - bodyStart);
            }
        }
    }
    return {};
}

} // namespace

class TestDaemonLifecycleOrder : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void stopReleasesShortcutsBeforeTheServicesClose()
    {
        const QString source = readRuntimeSource(QStringLiteral("/src/runtime/engine/lifecycle.cpp"));
        QVERIFY2(!source.isEmpty(), "could not read runtime/engine/lifecycle.cpp");
        const QString stop = functionBody(source, QStringLiteral("void EngineRuntime::stop()"));
        QVERIFY2(!stop.isEmpty(), "EngineRuntime::stop() not found in lifecycle.cpp");

        const QString release = QStringLiteral("m_shortcutManager->unregisterShortcuts()");
        const QString closing = QStringLiteral("Q_EMIT servicesClosing()");
        const qsizetype releaseAt = stop.indexOf(release);
        const qsizetype closingAt = stop.indexOf(closing);
        QVERIFY2(releaseAt >= 0, "EngineRuntime::stop() no longer calls m_shortcutManager->unregisterShortcuts()");
        QVERIFY2(closingAt >= 0, "EngineRuntime::stop() no longer emits servicesClosing()");
        QVERIFY2(releaseAt < closingAt,
                 "EngineRuntime::stop() must release the shortcut grabs before the host stops placement IPC");
        QVERIFY2(stop.indexOf(release, releaseAt + 1) < 0,
                 "EngineRuntime::stop() releases the shortcuts twice; a second release after IPC stops reopens "
                 "the race");
        QVERIFY2(stop.indexOf(closing, closingAt + 1) < 0, "EngineRuntime::stop() emits servicesClosing() twice");
    }

    void stopTearsWorkspacesDownBeforeTheShortcutsAndTheServicesClose()
    {
        const QString source = readRuntimeSource(QStringLiteral("/src/runtime/engine/lifecycle.cpp"));
        QVERIFY2(!source.isEmpty(), "could not read runtime/engine/lifecycle.cpp");
        const QString stop = functionBody(source, QStringLiteral("void EngineRuntime::stop()"));
        QVERIFY2(!stop.isEmpty(), "EngineRuntime::stop() not found in lifecycle.cpp");

        const QString teardown = QStringLiteral("teardownWorkspaces()");
        const qsizetype teardownAt = stop.indexOf(teardown);
        const qsizetype releaseAt = stop.indexOf(QStringLiteral("m_shortcutManager->unregisterShortcuts()"));
        const qsizetype closingAt = stop.indexOf(QStringLiteral("Q_EMIT servicesClosing()"));
        QVERIFY2(teardownAt >= 0, "EngineRuntime::stop() no longer calls teardownWorkspaces()");
        QVERIFY2(releaseAt >= 0, "EngineRuntime::stop() no longer calls m_shortcutManager->unregisterShortcuts()");
        QVERIFY2(closingAt >= 0, "EngineRuntime::stop() no longer emits servicesClosing()");
        QVERIFY2(teardownAt < releaseAt,
                 "EngineRuntime::stop() must tear workspaces down while the shortcut Registry is still alive");
        QVERIFY2(teardownAt < closingAt,
                 "EngineRuntime::stop() must tear workspaces down before the host stops placement IPC");
        QVERIFY2(stop.indexOf(teardown, teardownAt + 1) < 0,
                 "EngineRuntime::stop() tears workspaces down twice; a second teardown after the release finds no "
                 "Registry");
    }

    void daemonStopsIpcWhenTheServicesCloseAndHasNoPlacementDBusHost()
    {
        const QString source = readSource(QStringLiteral("/plasmazones/src/daemon.cpp"));
        QVERIFY2(!source.isEmpty(), "could not read plasmazones/src/daemon.cpp");

        const QString withdraw = functionBody(source, QStringLiteral("void Daemon::withdrawFromIpc()"));
        QVERIFY2(!withdraw.isEmpty(), "Daemon::withdrawFromIpc() not found in daemon.cpp");
        QVERIFY2(withdraw.contains(QStringLiteral("m_ipcServer->stop()")),
                 "Daemon::withdrawFromIpc() no longer stops m_ipcServer");

        QVERIFY2(!source.contains(QStringLiteral("PlacementDBusHost")),
                 "daemon.cpp must not construct or hold PlacementDBusHost");
        QVERIFY2(!source.contains(QStringLiteral("registerService("))
                     && !source.contains(QStringLiteral("unregisterService(")),
                 "daemon.cpp must not register or unregister the retired placement D-Bus service");

        // Queued, the handler would run after stop() returned, and the IPC
        // sockets would outlive the teardown they are supposed to precede.
        static const QRegularExpression wiring(QStringLiteral(
            R"(connect\(\s*m_runtime\.get\(\),\s*&EngineRuntime::servicesClosing,\s*this,\s*&Daemon::withdrawFromIpc,\s*Qt::DirectConnection\s*\))"));
        QVERIFY2(wiring.match(source).hasMatch(),
                 "Daemon no longer connects servicesClosing to withdrawFromIpc with Qt::DirectConnection");
    }

    // The runtime is ready inside start() when the list of the desktops is there, so the server waits before that.
    void daemonOpensItsSocketsWhenTheRuntimeIsReady()
    {
        const QString source = readSource(QStringLiteral("/plasmazones/src/daemon.cpp"));
        QVERIFY2(!source.isEmpty(), "could not read plasmazones/src/daemon.cpp");
        const QString body = functionBody(source, QStringLiteral("void Daemon::start()"));
        const qsizetype waitAt = body.indexOf(QStringLiteral("m_ipcServer->startWhenReady("));
        const qsizetype runtimeAt = body.indexOf(QStringLiteral("m_runtime->start()"));
        QVERIFY2(waitAt >= 0 && runtimeAt > waitAt, "Daemon::start() must wait for the runtime before it starts it");
        QVERIFY2(!body.contains(QStringLiteral("m_ipcServer->start(")), "Daemon::start() must not open the sockets");
    }

    // The daemon renders through Vulkan only. createAndRegisterVulkanInstance()
    // selects the Vulkan RHI, which Qt requires before the Daemon builds the
    // first QQuickWindow, and main() stops with kExitVulkanUnavailable when it
    // fails. That status is kExitSessionNotServed, which
    // sessionNotServedStatusIsNotRestarted ties to RestartPreventExitStatus=.
    void mainSelectsVulkanBeforeTheDaemon()
    {
        const QString source = readSource(QStringLiteral("/plasmazones/src/main.cpp"));
        QVERIFY2(!source.isEmpty(), "could not read daemon/main.cpp");
        const QString mainBody = functionBody(source, QStringLiteral("int main(int argc, char* argv[])"));
        QVERIFY2(!mainBody.isEmpty(), "main() not found in daemon/main.cpp");

        const qsizetype vulkanAt = mainBody.indexOf(QStringLiteral("createAndRegisterVulkanInstance("));
        const qsizetype exitAt = mainBody.indexOf(QStringLiteral("return kExitVulkanUnavailable;"));
        const qsizetype daemonAt = mainBody.indexOf(QStringLiteral("Daemon daemon;"));
        QVERIFY2(vulkanAt >= 0, "main() no longer calls createAndRegisterVulkanInstance(");
        QVERIFY2(exitAt >= 0, "main() no longer stops with kExitVulkanUnavailable without Vulkan");
        QVERIFY2(daemonAt >= 0, "main() no longer constructs `Daemon daemon;`");
        QVERIFY2(vulkanAt < daemonAt, "main() must select Vulkan before the Daemon builds a QQuickWindow");
        QVERIFY2(exitAt < daemonAt, "main() must stop before the Daemon when Vulkan is not available");
        QVERIFY2(!mainBody.contains(QStringLiteral("OpenGL")), "the daemon must not select an OpenGL backend");

        QVERIFY2(source.contains(QStringLiteral("constexpr int kExitVulkanUnavailable = kExitSessionNotServed;")),
                 "kExitVulkanUnavailable must be the status the unit does not restart");
    }

    void sessionNotServedStatusIsNotRestarted()
    {
        const QString source = readSource(QStringLiteral("/plasmazones/src/main.cpp"));
        QVERIFY2(!source.isEmpty(), "could not read daemon/main.cpp");
        static const QRegularExpression statusRe(QStringLiteral(R"(constexpr int kExitSessionNotServed = (\d+);)"));
        const QRegularExpressionMatch status = statusRe.match(source);
        QVERIFY2(status.hasMatch(), "kExitSessionNotServed not found in daemon/main.cpp");
        const QString code = status.captured(1);
        QVERIFY2(code != QLatin1String("0"), "a session that is not served must not exit 0 (see main.cpp)");

        // The packaged unit, and the two Nix modules, which declare their own
        // unit with Restart=on-failure under graphical-session.target, a
        // target GNOME, Sway and X11 sessions reach too.
        const QString systemdForm = QStringLiteral(R"(^RestartPreventExitStatus=(.*)$)");
        const QString nixForm = QStringLiteral("^\\s*RestartPreventExitStatus = \"([^\"]*)\";$");
        const QList<std::pair<QString, QString>> units{
            {QStringLiteral("/plasmazones/data/plasmazones.service.in"), systemdForm},
            {QStringLiteral("/nix/module.nix"), nixForm},
            {QStringLiteral("/nix/hm-module.nix"), nixForm},
        };
        for (const auto& [path, pattern] : units) {
            const QString unit = readSource(path);
            QVERIFY2(!unit.isEmpty(), qPrintable(QStringLiteral("could not read %1").arg(path)));
            QVERIFY2(restartPreventStatuses(unit, pattern).contains(code),
                     qPrintable(QStringLiteral("%1: RestartPreventExitStatus must list kExitSessionNotServed (%2)")
                                    .arg(path, code)));
        }
    }

    // org.phosphor_works.Placement.service is retired. Every systemd unit
    // definition sets AssertEnvironment=XDG_CURRENT_DESKTOP=KDE in its unit
    // section so non-KDE sessions never spawn plasmazonesd.
    void systemdUnitIsGatedToKdeSessions()
    {
        QVERIFY2(
            !QFile::exists(QStringLiteral(P_SOURCE_DIR "/plasmazones/data/org.phosphor_works.Placement.service.in")),
            "retired org.phosphor_works.Placement.service.in must not exist");

        struct UnitSpec
        {
            QString path;
            QString section;
            bool isIni;
            QString assertPattern;
        };
        const QString systemdAssert = QStringLiteral(R"(^AssertEnvironment=XDG_CURRENT_DESKTOP=KDE$)");
        const QString nixAssert = QStringLiteral(R"(^\s*AssertEnvironment = "XDG_CURRENT_DESKTOP=KDE";$)");
        const QList<UnitSpec> units{
            {QStringLiteral("/plasmazones/data/plasmazones.service.in"), QStringLiteral("Unit"), true, systemdAssert},
            {QStringLiteral("/nix/module.nix"), QStringLiteral("unitConfig"), false, nixAssert},
            {QStringLiteral("/nix/hm-module.nix"), QStringLiteral("Unit"), false, nixAssert},
        };
        for (const UnitSpec& spec : units) {
            const QString unit = readSource(spec.path);
            QVERIFY2(!unit.isEmpty(), qPrintable(QStringLiteral("could not read %1").arg(spec.path)));
            const QString unitSection = spec.isIni ? iniSection(unit, spec.section) : nixAttrBlock(unit, spec.section);
            QVERIFY2(!unitSection.isEmpty(),
                     qPrintable(QStringLiteral("%1: missing %2 section").arg(spec.path, spec.section)));
            QVERIFY2(unitSection.contains(QRegularExpression(spec.assertPattern, QRegularExpression::MultilineOption)),
                     qPrintable(QStringLiteral("%1: %2 section must gate startup with "
                                               "AssertEnvironment=XDG_CURRENT_DESKTOP=KDE")
                                    .arg(spec.path, spec.section)));
            QVERIFY2(!unit.contains(QRegularExpression(QStringLiteral(R"(^\s*ConditionEnvironment\s*=)"),
                                                       QRegularExpression::MultilineOption)),
                     qPrintable(QStringLiteral("%1: must use AssertEnvironment=, not ConditionEnvironment=, so "
                                               "non-KDE sessions report a clean assertion failure")
                                    .arg(spec.path)));
        }
    }

    // The KWin effect connects over IpcPlacementTransport (target `bridge`).
    // BridgeTarget refuses every bridge.call before CompositorBridge.registerBridge,
    // and IpcPlacementTransport requires every signal to be connected before start().
    void effectBringupRegistersBridgeBeforeLoadingSettings()
    {
        const QString lifecycle = readSource(QStringLiteral("/kwin-effect/plasmazoneseffect/lifecycle.cpp"));
        const QString wiring = readSource(QStringLiteral("/kwin-effect/plasmazoneseffect/lifecycle_wiring_daemon.cpp"));
        const QString bringup = readSource(QStringLiteral("/kwin-effect/plasmazoneseffect/daemon_bringup.cpp"));
        QVERIFY2(!lifecycle.isEmpty(), "could not read kwin-effect/plasmazoneseffect/lifecycle.cpp");
        QVERIFY2(!wiring.isEmpty(), "could not read kwin-effect/plasmazoneseffect/lifecycle_wiring_daemon.cpp");
        QVERIFY2(!bringup.isEmpty(), "could not read kwin-effect/plasmazoneseffect/daemon_bringup.cpp");

        // No D-Bus placement transport, service watcher, or Introspect probe in the effect bringup.
        QVERIFY2(!lifecycle.contains(QStringLiteral("DBusPlacementTransport")),
                 "kwin-effect must construct IpcPlacementTransport, not DBusPlacementTransport");
        QVERIFY2(lifecycle.contains(QStringLiteral("IpcPlacementTransport")),
                 "kwin-effect/plasmazoneseffect/lifecycle.cpp must construct IpcPlacementTransport");
        QVERIFY2(!wiring.contains(QStringLiteral("QDBusServiceWatcher")),
                 "kwin-effect must watch IpcPlacementTransport connected/disconnected, not QDBusServiceWatcher");
        QVERIFY2(!wiring.contains(QStringLiteral("org.freedesktop.DBus.Introspectable")),
                 "kwin-effect must rely on IpcPlacementTransport connected/daemonReady, not D-Bus Introspect");

        // connectDaemonSubscriptions connects signals and lifecycle handlers,
        // and never calls loadSettings() ahead of registerBridge.
        const QString subBody =
            functionBody(wiring, QStringLiteral("void PlasmaZonesEffect::connectDaemonSubscriptions()"));
        QVERIFY2(!subBody.isEmpty(), "PlasmaZonesEffect::connectDaemonSubscriptions() not found");
        QVERIFY2(subBody.contains(QStringLiteral("&PhosphorPlacementIpc::IpcPlacementTransport::connected")),
                 "connectDaemonSubscriptions() must connect IpcPlacementTransport::connected");
        QVERIFY2(subBody.contains(QStringLiteral("&PhosphorPlacementIpc::IpcPlacementTransport::disconnected")),
                 "connectDaemonSubscriptions() must connect IpcPlacementTransport::disconnected");
        QVERIFY2(subBody.contains(QStringLiteral("QStringLiteral(\"daemonReady\")")),
                 "connectDaemonSubscriptions() must connect LayoutRegistry.daemonReady before start()");
        QVERIFY2(!subBody.contains(QStringLiteral("loadSettings()")),
                 "connectDaemonSubscriptions() must not call loadSettings() before registerBridge completes");

        // Constructor resolves the socket via KWin::waylandServer()->socketName(),
        // wires subscriptions and existing windows before calling start(), and skips
        // start() when the resolved socket path is empty.
        QVERIFY2(lifecycle.contains(QStringLiteral("KWin::waylandServer()")),
                 "kwin-effect must resolve the placement socket from KWin::waylandServer()->socketName()");
        const QString ctorBody = functionBody(lifecycle, QStringLiteral("PlasmaZonesEffect::PlasmaZonesEffect()"));
        QVERIFY2(!ctorBody.isEmpty(), "PlasmaZonesEffect::PlasmaZonesEffect() not found");
        const qsizetype subAt = ctorBody.indexOf(QStringLiteral("connectDaemonSubscriptions()"));
        const qsizetype existingAt = ctorBody.indexOf(QStringLiteral("initExistingWindowsAndInput()"));
        const qsizetype startAt = ctorBody.indexOf(QStringLiteral("m_placementTransport->start()"));
        const qsizetype emptyGuardAt = ctorBody.indexOf(QStringLiteral("m_placementSocketPath.isEmpty()"));
        QVERIFY2(subAt >= 0 && existingAt >= 0 && startAt >= 0 && emptyGuardAt >= 0,
                 "PlasmaZonesEffect constructor must call connectDaemonSubscriptions, initExistingWindowsAndInput, "
                 "guard empty m_placementSocketPath, and call m_placementTransport->start()");
        QVERIFY2(subAt < startAt && existingAt < startAt && emptyGuardAt < startAt,
                 "PlasmaZonesEffect constructor must wire all signals and guard empty socket before start()");

        // slotDaemonReady registers the bridge before calling continueDaemonReadySetup(),
        // and processDaemonReadyWindowState triggers m_tilingHandler->onDaemonReady().
        const QString readyBody = functionBody(bringup, QStringLiteral("void PlasmaZonesEffect::slotDaemonReady()"));
        QVERIFY2(!readyBody.isEmpty(), "PlasmaZonesEffect::slotDaemonReady() not found");
        const qsizetype regAt = readyBody.indexOf(QStringLiteral("QStringLiteral(\"registerBridge\")"));
        const qsizetype contAt = readyBody.indexOf(QStringLiteral("continueDaemonReadySetup()"));
        QVERIFY2(regAt >= 0 && contAt >= 0 && regAt < contAt,
                 "slotDaemonReady() must complete registerBridge before continueDaemonReadySetup()");

        const QString stateBody =
            functionBody(bringup, QStringLiteral("void PlasmaZonesEffect::processDaemonReadyWindowState()"));
        QVERIFY2(!stateBody.isEmpty(), "PlasmaZonesEffect::processDaemonReadyWindowState() not found");
        QVERIFY2(stateBody.contains(QStringLiteral("m_tilingHandler->onDaemonReady()")),
                 "processDaemonReadyWindowState() must invoke m_tilingHandler->onDaemonReady() after registerBridge");
    }
};

QTEST_GUILESS_MAIN(TestDaemonLifecycleOrder)
#include "test_daemon_lifecycle_order.moc"
