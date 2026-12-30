// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Placement role socket resolution for the KWin effect.
//
// kwin_wayland is the Wayland server, so its own $WAYLAND_DISPLAY is unset in
// headless nested sessions, points to the host compositor in visible nested
// sessions, and may be unset in non-wayland-0 Plasma sessions. The effect
// resolves the socket name from KWin::waylandServer()->socketName() first,
// honoring PHOSPHOR_PLACEMENT_SOCKET overrides and falling back to
// PhosphorPlacementIpc::roleSocketPath() only when no server socket name is
// available. Plain QtCore + PhosphorIpc, with no KWin includes, so unit tests
// cover every branch without a running compositor.

#include <PhosphorIpc/IpcRouter.h>
#include <PhosphorPlacementIpc/Names.h>

#include <QFile>
#include <QLatin1Char>
#include <QLatin1StringView>
#include <QString>

#include <cstddef>
#include <sys/un.h>

namespace PlasmaZones::PlacementSocketPath {

inline constexpr QLatin1StringView WindowScreenSocketName("plasmazones-screens");

/// Resolve a named display-scoped socket path for a Wayland compositor effect.
[[nodiscard]] inline QString resolveNamedDisplaySocketPath(QLatin1StringView socketName, const QString& envOverride,
                                                           const QString& waylandServerSocketName,
                                                           const QString& runtimeDir, const QString& fallbackPath = {})
{
    const QString trimmedOverride = envOverride.trimmed();
    if (!trimmedOverride.isEmpty()) {
        return trimmedOverride;
    }

    if (!waylandServerSocketName.isEmpty()) {
        if (!runtimeDir.startsWith(QLatin1Char('/'))) {
            return {};
        }
        QString trimmedRuntime = runtimeDir;
        while (trimmedRuntime.size() > 1 && trimmedRuntime.endsWith(QLatin1Char('/'))) {
            trimmedRuntime.chop(1);
        }
        const QString display = PhosphorIpc::IpcRouter::displayName(waylandServerSocketName, trimmedRuntime);
        const QString fileName = QString(socketName) + QLatin1Char('-') + display + QStringLiteral(".sock");
        if (!trimmedRuntime.endsWith(QLatin1Char('/'))) {
            trimmedRuntime += QLatin1Char('/');
        }
        const QString path = trimmedRuntime + fileName;
        if (static_cast<std::size_t>(QFile::encodeName(path).size()) >= sizeof(sockaddr_un::sun_path)) {
            return {};
        }
        return path;
    }

    return fallbackPath;
}

/// Resolve the placement role socket path for a Wayland compositor effect.
///
/// Precedence:
///   1. Trimmed @p envOverride (from PHOSPHOR_PLACEMENT_SOCKET), when non-empty.
///   2. <runtimeDir>/phosphor-placement-<displayName(waylandServerSocketName, runtimeDir)>.sock
///      when @p waylandServerSocketName is non-empty, @p runtimeDir is an absolute
///      path, and the encoded path fits within sockaddr_un::sun_path. Returns an
///      empty string when @p runtimeDir is invalid or the path is too long.
///   3. @p fallbackPath (PhosphorPlacementIpc::roleSocketPath()) when
///      @p waylandServerSocketName is empty.
[[nodiscard]] inline QString resolveEffectPlacementSocketPath(const QString& envOverride,
                                                              const QString& waylandServerSocketName,
                                                              const QString& runtimeDir,
                                                              const QString& fallbackPath = {})
{
    return resolveNamedDisplaySocketPath(PhosphorPlacementIpc::SocketRole, envOverride, waylandServerSocketName,
                                         runtimeDir, fallbackPath);
}

/// Resolve the compositor-private window-screen socket path for a Wayland
/// compositor effect. Follows the same precedence as
/// resolveEffectPlacementSocketPath with socket name "plasmazones-screens".
[[nodiscard]] inline QString resolveEffectWindowScreenSocketPath(const QString& envOverride,
                                                                 const QString& waylandServerSocketName,
                                                                 const QString& runtimeDir,
                                                                 const QString& fallbackPath = {})
{
    return resolveNamedDisplaySocketPath(WindowScreenSocketName, envOverride, waylandServerSocketName, runtimeDir,
                                         fallbackPath);
}

} // namespace PlasmaZones::PlacementSocketPath
