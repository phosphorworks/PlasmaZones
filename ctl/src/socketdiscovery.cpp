// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "socketdiscovery.h"

#include <PhosphorIpc/IpcRouter.h>

#include <QByteArray>
#include <QFile>
#include <QScopeGuard>
#include <QString>
#include <QtEnvironmentVariables>

#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace PlasmaZones::Ctl {

bool socketExistsOnDisk(const QString& path)
{
    if (path.isEmpty()) {
        return false;
    }
    const QByteArray encoded = QFile::encodeName(path);
    struct stat info{};
    return ::stat(encoded.constData(), &info) == 0 && S_ISSOCK(info.st_mode);
}

bool isSocketStaleOnDisk(const QString& path)
{
    if (path.isEmpty()) {
        return false;
    }
    const QByteArray encoded = QFile::encodeName(path);
    if (static_cast<size_t>(encoded.size()) >= sizeof(sockaddr_un::sun_path)) {
        return false;
    }

    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        return false;
    }
    const auto closeGuard = qScopeGuard([fd]() {
        ::close(fd);
    });

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, encoded.constData(), static_cast<size_t>(encoded.size()) + 1);

    if (::connect(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == 0) {
        return false;
    }
    return errno == ECONNREFUSED;
}

QString resolveDefaultSocket(const SocketDiscoveryCallbacks& callbacks)
{
    if (callbacks.readEnv) {
        const QString pzSocket = callbacks.readEnv("PLASMAZONES_SOCKET");
        if (!pzSocket.isEmpty()) {
            return pzSocket;
        }
        const QString placementSocket = callbacks.readEnv("PHOSPHOR_PLACEMENT_SOCKET");
        if (!placementSocket.isEmpty()) {
            return placementSocket;
        }
    }

    if (!callbacks.displaySocketPath) {
        return {};
    }

    const QString pzDisplay = callbacks.displaySocketPath(QStringLiteral("plasmazones"));
    const QString placementDisplay = callbacks.displaySocketPath(QStringLiteral("phosphor-placement"));
    const bool pzExists = !pzDisplay.isEmpty() && callbacks.socketExists && callbacks.socketExists(pzDisplay);
    const bool placementExists =
        !placementDisplay.isEmpty() && callbacks.socketExists && callbacks.socketExists(placementDisplay);

    if (pzExists && placementExists) {
        if (callbacks.isSocketStale && callbacks.isSocketStale(pzDisplay)) {
            return placementDisplay;
        }
        return pzDisplay;
    }
    if (pzExists) {
        return pzDisplay;
    }
    if (placementExists) {
        return placementDisplay;
    }
    return pzDisplay;
}

QString resolveDefaultSocket()
{
    const SocketDiscoveryCallbacks callbacks{
        [](const char* name) {
            return qEnvironmentVariable(name);
        },
        [](const QString& appName) {
            return PhosphorIpc::IpcRouter::displaySocketPath(appName);
        },
        &socketExistsOnDisk,
        &isSocketStaleOnDisk,
    };
    return resolveDefaultSocket(callbacks);
}

} // namespace PlasmaZones::Ctl
