// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "socketdiscovery.h"

#include <PhosphorIpcCli/PhosphorIpcCli.h>

#include <QString>

int main(int argc, char** argv)
{
    PhosphorIpcCli::Program program;
    program.name = QStringLiteral("plasmazonesctl");
    program.version = QStringLiteral(PLASMAZONES_VERSION);
    program.description = QStringLiteral("Control a running PlasmaZones placement daemon over its IPC socket.");
    program.defaultSocket = []() -> QString {
        return PlasmaZones::Ctl::resolveDefaultSocket();
    };
    program.socketHelp = QStringLiteral(
        "Default socket: $PLASMAZONES_SOCKET, $PHOSPHOR_PLACEMENT_SOCKET, "
        "$XDG_RUNTIME_DIR/plasmazones-$WAYLAND_DISPLAY.sock, or "
        "$XDG_RUNTIME_DIR/phosphor-placement-$WAYLAND_DISPLAY.sock.");
    return PhosphorIpcCli::run(program, argc, argv);
}
