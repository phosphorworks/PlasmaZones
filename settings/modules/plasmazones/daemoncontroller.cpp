// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "daemoncontroller.h"
#include "common/engineruntimenamespace.h"
#include "common/plasmazoneslogging.h"

#include <PhosphorEngineRuntime/Constants.h>
#include <PhosphorEngineRuntime/Logging.h>
#include <PhosphorIpc/IpcReconnectingClient.h>
#include <PhosphorPlacementIpc/Names.h>

#include <QJsonArray>
#include <QPointer>
#include <QProcess>

#include <utility>

namespace PlasmaZones {

DaemonController::DaemonController(QObject* parent)
    : DaemonController(PhosphorPlacementIpc::roleSocketPath(), {}, parent)
{
}

DaemonController::DaemonController(QString socketPath, SystemctlRunner systemctlRunner, QObject* parent)
    : QObject(parent)
    , m_systemctlRunner(std::move(systemctlRunner))
{
    if (!socketPath.isEmpty()) {
        m_client = std::make_unique<PhosphorIpc::IpcReconnectingClient>(std::move(socketPath), this);
        // Subscribe to placement.statusChanged so ready() fires only once a live
        // placement host accepts the connection and owns the placement target.
        m_client->subscribe(QString(PhosphorPlacementIpc::Target::Placement),
                            QString(PhosphorPlacementIpc::Event::StatusChanged));
        connect(m_client.get(), &PhosphorIpc::IpcReconnectingClient::ready, this, [this]() {
            setRunning(true);
            // Re-check enabled state so other DaemonController instances stay in sync.
            refreshEnabledState();
        });
        connect(m_client.get(), &PhosphorIpc::IpcReconnectingClient::disconnected, this, [this](const QString&) {
            setRunning(false);
            // Re-check enabled state so other DaemonController instances stay in sync.
            refreshEnabledState();
        });
        m_client->start();
    }

    // Load initial enabled state. The header default for m_enabled is false;
    // the async refreshEnabledState() below is the sole source of truth and
    // will emit enabledChanged() iff the unit's actual on-disk state differs.
    // No optimistic guess from isRunning() — a running daemon that was manually
    // started against a disabled or masked unit is a real configuration and
    // "running" does not imply "enabled".
    refreshEnabledState();
}

DaemonController::~DaemonController()
{
    if (m_client) {
        m_client->disconnect(this);
        m_client->stop();
    }

    // Tear down any running systemctl processes before destruction. The Qt
    // connect() calls use `this` as receiver context, so QObject teardown
    // already disconnects the lambdas — the explicit disconnect() here is
    // belt-and-suspenders. The kill() + waitForFinished() pair stops any
    // process that would otherwise outlive the QObject parent and reparent
    // itself to the event loop's deletion queue.
    const auto children = findChildren<QProcess*>();
    for (auto* proc : children) {
        proc->disconnect();
        if (proc->state() != QProcess::NotRunning) {
            proc->kill();
            proc->waitForFinished(500);
        }
    }
}

bool DaemonController::isRunning() const
{
    return m_running;
}

bool DaemonController::isEnabled() const
{
    return m_enabled;
}

bool DaemonController::isBusy() const
{
    return m_chainInFlight;
}

bool DaemonController::workspacesAvailable() const
{
#ifdef PLASMAZONES_USE_KDE_FRAMEWORKS
    return true;
#else
    return false;
#endif
}

void DaemonController::setRunning(bool running)
{
    if (m_running == running) {
        return;
    }
    m_running = running;
    Q_EMIT runningChanged();
}

void DaemonController::setChainInFlight(bool inFlight)
{
    if (m_chainInFlight == inFlight) {
        return;
    }
    m_chainInFlight = inFlight;
    Q_EMIT busyChanged();
}

void DaemonController::setEnabled(bool enabled)
{
    // setAutostart runs unmask+enable / unmask+disable (see the rationale
    // there). Both sides chain the side-effect through onComplete so the
    // systemctl invocations run strictly sequenced and we never race:
    //   enable:  unmask -> enable -> start   (start needs the unit unmasked)
    //   disable: unmask -> disable -> stop   (unmasks any legacy 3.x mask,
    //                                         removes autostart, then stops)
    //
    // No optimistic m_enabled flip here: refreshEnabledState() in
    // setAutostart's tail reads the unit's real on-disk state and emits
    // enabledChanged() iff it actually changed. Flipping the property
    // synchronously before systemctl confirms would lie to QML for the
    // length of the chain (and stick a wrong value if the chain failed).
    //
    // Re-entrancy guard: dropping the optimistic flip means QML can re-fire
    // setEnabled() while the previous chain is still in flight. Running
    // parallel systemctl invocations on the same unit leaves the final
    // state ordering-dependent. Drop overlapping requests and let the
    // first chain land — refreshEnabledState() will then push the real
    // state to QML, and the user can retry if it still doesn't match.
    if (m_chainInFlight) {
        // qCWarning rather than qCInfo: a dropped toggle is a user-visible
        // regression (the QML switch flicks back), not a debug curiosity,
        // and it is the symptom anyone investigating a "toggle did nothing"
        // bug needs to find in logs. QML binds the toggle's `enabled` to
        // `!busy` so the UI path is unreachable; defense-in-depth for
        // programmatic callers (test harness).
        qCWarning(lcKcm) << "setEnabled(" << enabled << ") dropped — previous chain still in flight";
        return;
    }
    setChainInFlight(true);
    if (enabled) {
        setAutostart(true, [this]() {
            startDaemon();
        });
    } else {
        setAutostart(false, [this]() {
            stopDaemon();
        });
    }
}

void DaemonController::refreshEnabledState()
{
    const quint64 gen = ++m_enabledGen;
    runSystemctl(
        {QStringLiteral("--user"), QStringLiteral("is-enabled"), QLatin1String(KCMConstants::SystemdServiceName)},
        [this, gen](bool /*success*/, const QString& output) {
            if (gen != m_enabledGen) {
                return;
            }
            // systemctl is-enabled returns: enabled, enabled-runtime, static,
            // linked, indirect, disabled, masked, masked-runtime, not-found, etc.
            // Only unmask persistent user masks ("masked"), never runtime-only
            // masks ("masked-runtime").
            const bool masked = (output == QLatin1String("masked"));
            const bool enabled = output.startsWith(QLatin1String("enabled"));
            if (m_enabled != enabled) {
                m_enabled = enabled;
                Q_EMIT enabledChanged();
            }
            // PlasmaZones 3.x masked plasmazones.service when autostart was
            // turned off to prevent D-Bus activation. Now that
            // org.phosphor_works.Placement.service is retired, unmask any
            // previously masked unit once so upgrades leave a clean disabled
            // state. Guard with m_legacyUnmaskAttempted so a read-only system
            // mask cannot loop refreshEnabledState(), and avoid overlapping
            // any autostart or start/stop systemctl operation.
            if (masked && !m_legacyUnmaskAttempted && !m_chainInFlight && m_activeLifecycleOps == 0) {
                m_legacyUnmaskAttempted = true;
                setChainInFlight(true);
                const QLatin1String unit(KCMConstants::SystemdServiceName);
                runSystemctl({QStringLiteral("--user"), QStringLiteral("unmask"), unit},
                             [this](bool success, const QString& /*unmaskOutput*/) {
                                 if (!success) {
                                     qCDebug(lcKcm) << "systemctl --user unmask failed while cleaning up a masked unit";
                                 }
                                 setChainInFlight(false);
                                 refreshEnabledState();
                             });
            }
        });
}

void DaemonController::setAutostart(bool enabled, std::function<void()> onComplete)
{
    m_legacyUnmaskAttempted = true;
    // PlasmaZones 3.x masked plasmazones.service on disable because
    // org.phosphor_works.Placement.service could D-Bus-activate it again.
    // With that D-Bus activation file retired, plain disable stops autostart
    // cleanly without masking. Always run unmask first so a unit masked by 3.x
    // is cleanly unmasked on both enable and disable; unmask is a harmless
    // no-op on an already-unmasked unit.
    const QString primaryAction = QStringLiteral("unmask");
    const QString followupAction = enabled ? QStringLiteral("enable") : QStringLiteral("disable");
    const QLatin1String unit(KCMConstants::SystemdServiceName);
    runSystemctl({QStringLiteral("--user"), primaryAction, unit},
                 // mutable so the inner `std::move(onComplete)` actually moves —
                 // without it the outer capture is implicit-const and std::move
                 // silently degrades to a copy.
                 [this, primaryAction, followupAction, unit,
                  onComplete = std::move(onComplete)](bool success, const QString& /*output*/) mutable {
                     // Don't abort on primaryAction failure: unmask on an un-masked
                     // unit is a no-op (and systemctl can report a benign warning).
                     // Chain unconditionally so enable/disable always runs;
                     // refreshEnabledState then reconciles whatever the final on-disk
                     // state is.
                     if (!success) {
                         qCDebug(lcKcm) << "systemctl --user" << primaryAction
                                        << "reported failure (often a no-op when the unit is already unmasked); "
                                           "chaining followup anyway";
                     }
                     runSystemctl({QStringLiteral("--user"), followupAction, unit},
                                  [this, followupAction,
                                   onComplete = std::move(onComplete)](bool success, const QString& /*output*/) {
                                      // Always refresh against on-disk state — even
                                      // on a failed followup, QML must reflect the
                                      // unit's actual is-enabled value so the user
                                      // isn't stranded on a stale toggle position.
                                      // runSystemctl already logs the stderr for
                                      // failed invocations; the followup is the
                                      // load-bearing step (enable / disable) so a
                                      // failure here means the toggle did NOT
                                      // take full effect.
                                      if (!success) {
                                          qCWarning(lcKcm)
                                              << "systemctl --user" << followupAction
                                              << "failed — toggle may not have taken full effect; QML will reflect "
                                                 "actual on-disk state after refresh";
                                      }
                                      refreshEnabledState();
                                      // startDaemon() / stopDaemon() each issue
                                      // their own runSystemctl call (`start` / `stop`)
                                      // that is independent of the autostart chain
                                      // this guard is scoped to (`unmask`+`enable` /
                                      // `unmask`+`disable`). Clearing first releases
                                      // the guard the moment the chain it covers
                                      // has finished — the tail action's systemctl
                                      // does not need to run under it.
                                      setChainInFlight(false);
                                      // Invoke the caller's tail action AFTER the
                                      // followup action lands so a `start` issued
                                      // here never races a still-pending unmask
                                      // (and on disable: stop runs after disable
                                      // completes).
                                      if (onComplete) {
                                          onComplete();
                                      }
                                  });
                 });
}

void DaemonController::startDaemon()
{
    ++m_stopGen;
    if (isRunning()) {
        return;
    }
    m_legacyUnmaskAttempted = true;
    ++m_activeLifecycleOps;
    const quint64 gen = ++m_startGen;
    const QLatin1String unit(KCMConstants::SystemdServiceName);
    // Defensive unmask. In the setEnabled(true) flow setAutostart's
    // chain runs unmask+enable BEFORE invoking onComplete=startDaemon,
    // so by the time we reach here the unit is guaranteed unmasked
    // and this systemctl call is a cheap no-op. Keeping it makes
    // startDaemon safe to call OUTSIDE that orchestrated flow too —
    // test harness or a future code path — without depending on the
    // orchestrator's chain order. unmask is idempotent on an already-
    // unmasked unit.
    runSystemctl({QStringLiteral("--user"), QStringLiteral("unmask"), unit},
                 [this, unit, gen](bool /*success*/, const QString& /*output*/) {
                     if (gen != m_startGen) {
                         --m_activeLifecycleOps;
                         return;
                     }
                     // Clear any stuck failed-state before issuing start. This is needed when
                     // the user has run plasmazonesd manually (e.g. from a terminal for
                     // logging), which causes systemd's own managed instance to lose the
                     // startup race and exit; Restart=on-failure then retries until the
                     // unit's StartLimitBurst is exhausted, leaving it wedged in "failed"
                     // until a session restart or manual `systemctl reset-failed`. Without
                     // this, toggling PlasmaZones back on from the settings app silently
                     // does nothing, which was reported in discussion #271.
                     //
                     // reset-failed is a no-op on units not in failed state, so it's safe
                     // to issue unconditionally. Chain the start via callback so it only
                     // runs after reset completes — otherwise the two systemctl processes
                     // race and the start can still arrive at a failed unit.
                     runSystemctl({QStringLiteral("--user"), QStringLiteral("reset-failed"), unit},
                                  [this, unit, gen](bool /*success*/, const QString& /*output*/) {
                                      if (gen != m_startGen) {
                                          --m_activeLifecycleOps;
                                          return;
                                      }
                                      // Ignore reset-failed's exit code: the unit may not
                                      // exist yet (service file freshly installed, user's
                                      // systemd hasn't scanned) which is fine — start will
                                      // handle that error path via its own warning.
                                      //
                                      // Re-check isRunning() here: the IPC client may have
                                      // connected between the entry check and this callback
                                      // (e.g. a parallel toggle from another settings window,
                                      // or systemd's own restart path firing concurrently).
                                      // Issuing `start` against an already-active unit is
                                      // harmless but emits a "Unit is already active"
                                      // warning; skipping is cleaner.
                                      if (isRunning()) {
                                          --m_activeLifecycleOps;
                                          return;
                                      }
                                      runSystemctl({QStringLiteral("--user"), QStringLiteral("start"), unit},
                                                   [this](bool /*success*/, const QString& /*output*/) {
                                                       --m_activeLifecycleOps;
                                                   });
                                  });
                 });
}

void DaemonController::stopDaemon()
{
    ++m_startGen;
    if (!isRunning()) {
        return;
    }
    ++m_activeLifecycleOps;
    const quint64 gen = ++m_stopGen;
    runSystemctl({QStringLiteral("--user"), QStringLiteral("stop"), QLatin1String(KCMConstants::SystemdServiceName)},
                 [this, gen](bool /*success*/, const QString& /*output*/) {
                     --m_activeLifecycleOps;
                     if (gen != m_stopGen || !m_running || !m_client) {
                         return;
                     }
                     // If the placement host is still connected after `systemctl --user stop`
                     // (for example a daemon started manually outside systemd, or a
                     // non-systemd session), ask it to quit cleanly over IPC.
                     QPointer<DaemonController> self(this);
                     m_client->call(QString(PhosphorPlacementIpc::Target::Daemon), QStringLiteral("quit"), QJsonArray{},
                                    [self, gen](const PhosphorIpc::IpcReply& reply) {
                                        if (!self || gen != self->m_stopGen) {
                                            return;
                                        }
                                        if (reply.isError()) {
                                            qCDebug(lcKcm) << "daemon.quit IPC fallback failed:" << reply.errorCode
                                                           << reply.errorMessage;
                                        }
                                    });
                 });
}

void DaemonController::runSystemctl(const QStringList& args, SystemctlCallback callback)
{
    QPointer<DaemonController> self(this);
    SystemctlCallback guarded;
    if (callback) {
        guarded = [self, cb = std::move(callback)](bool success, const QString& output) {
            if (!self) {
                return;
            }
            cb(success, output);
        };
    }
    if (m_systemctlRunner) {
        m_systemctlRunner(args, std::move(guarded));
        return;
    }
    runSystemctlProcess(args, std::move(guarded));
}

void DaemonController::runSystemctlProcess(const QStringList& args, SystemctlCallback callback)
{
    auto* proc = new QProcess(this);
    // Shared latch: exactly one of {finished, errorOccurred(FailedToStart)}
    // is allowed to deliver the callback. Qt6's QProcess only emits
    // `finished` when the process actually ran — a spawn failure (systemctl
    // not on PATH, non-systemd init system, exec denied, etc.) ONLY emits
    // `errorOccurred(FailedToStart)`. Without an errorOccurred handler the
    // callback would never fire, the caller's onComplete chain would never
    // run, and m_chainInFlight (set in setEnabled) would stay true forever
    // — locking the QML daemon toggle permanently dead. Both branches
    // converge on the same callback/cleanup sequence so callers see exactly
    // one terminal event regardless of how the process ended.
    auto handled = std::make_shared<bool>(false);
    connect(proc, &QProcess::finished, this,
            [proc, callback, args, handled](int exitCode, QProcess::ExitStatus status) {
                if (*handled) {
                    return;
                }
                *handled = true;
                bool success = (status == QProcess::NormalExit && exitCode == 0);
                QString output = QString::fromUtf8(proc->readAllStandardOutput()).trimmed();
                if (!success) {
                    QString errorOutput = QString::fromUtf8(proc->readAllStandardError()).trimmed();
                    qCWarning(lcKcm) << "systemctl" << args << "failed:" << errorOutput;
                }
                if (callback) {
                    callback(success, output);
                }
                proc->deleteLater();
            });
    connect(proc, &QProcess::errorOccurred, this, [proc, callback, args, handled](QProcess::ProcessError err) {
        // Only FailedToStart needs explicit handling — every other error
        // value (Crashed / Timedout / WriteError / ReadError / UnknownError)
        // is followed by `finished`, which the lambda above already covers.
        if (err != QProcess::FailedToStart || *handled) {
            return;
        }
        *handled = true;
        qCWarning(lcKcm) << "systemctl" << args << "failed to start:" << proc->errorString();
        if (callback) {
            callback(false, QString());
        }
        proc->deleteLater();
    });
    proc->start(QStringLiteral("systemctl"), args);
}

} // namespace PlasmaZones
