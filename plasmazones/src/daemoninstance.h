// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorIpc/SingleInstanceSocket.h>

#include <QObject>
#include <QString>
#include <QStringList>
#include <QtCore/qtclasshelpermacros.h>

#include <memory>

namespace PlasmaZones {

/// Returns the per-display single-instance socket path for plasmazonesd.
/// Uses PLASMAZONESD_SOCKET when set, or XDG_RUNTIME_DIR with WAYLAND_DISPLAY.
[[nodiscard]] QString defaultDaemonInstanceSocketPath();

/// Owns the single-instance Unix socket lock for plasmazonesd.
///
/// The primary daemon holds the lock until process exit and emits
/// replaceRequested() when a later --replace launch connects.
class DaemonInstance : public QObject
{
    Q_OBJECT

public:
    enum class Outcome {
        Primary,
        AlreadyRunning,
        Error,
    };
    Q_ENUM(Outcome)

    /// Default wait budget in ms for --replace until the running daemon exits.
    static constexpr int DefaultReplaceWaitMs = 15000;

    /// Creates a daemon instance guard bound to @p socketPath. Connects
    /// SingleInstanceSocket::activated immediately so this instance misses no
    /// replace request.
    explicit DaemonInstance(const QString& socketPath = defaultDaemonInstanceSocketPath(), QObject* parent = nullptr);
    ~DaemonInstance() override;
    Q_DISABLE_COPY_MOVE(DaemonInstance)

    /// Acquires the single-instance lock. When another daemon holds the lock
    /// and @p replace is true, sends --replace to that instance. Then waits up
    /// to @p replaceWaitMs ms for the incumbent process to exit and release
    /// the lock.
    [[nodiscard]] Outcome acquire(bool replace, int replaceWaitMs = DefaultReplaceWaitMs);

    /// Returns true once a --replace request triggers shutdown on this primary.
    [[nodiscard]] bool isReplaceRequested() const;

    /// Returns the configured socket path.
    [[nodiscard]] QString socketPath() const;

Q_SIGNALS:
    /// Fires once in the primary daemon when a secondary --replace launch
    /// asks this instance to shut down.
    void replaceRequested();

private:
    void handleActivated(const QStringList& arguments, const QString& activationToken);

    QString m_socketPath;
    std::unique_ptr<PhosphorIpc::SingleInstanceSocket> m_socket;
    bool m_replaceRequested = false;
};

} // namespace PlasmaZones
