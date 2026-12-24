// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>

#include <functional>

namespace PlasmaZones::Ctl {

struct SocketDiscoveryCallbacks
{
    std::function<QString(const char*)> readEnv = {};
    std::function<QString(const QString&)> displaySocketPath = {};
    std::function<bool(const QString&)> socketExists = {};
    std::function<bool(const QString&)> isSocketStale = {};
};

// Returns true when path resolves to an existing Unix domain socket on disk.
[[nodiscard]] bool socketExistsOnDisk(const QString& path);

// Returns true when a non-blocking connect to path fails with ECONNREFUSED.
[[nodiscard]] bool isSocketStaleOnDisk(const QString& path);

// Resolves the default IPC socket path in precedence order:
// 1. $PLASMAZONES_SOCKET when non-empty.
// 2. $PHOSPHOR_PLACEMENT_SOCKET when non-empty.
// 3. Display socket for "plasmazones" when present and not stale beside a
//    present "phosphor-placement" socket.
// 4. Display socket for "phosphor-placement" when present on disk.
// 5. Fallback to the "plasmazones" display socket path (or empty when unavailable).
[[nodiscard]] QString resolveDefaultSocket(const SocketDiscoveryCallbacks& callbacks);

// Resolves the default IPC socket path from the current process environment
// and filesystem.
[[nodiscard]] QString resolveDefaultSocket();

} // namespace PlasmaZones::Ctl
