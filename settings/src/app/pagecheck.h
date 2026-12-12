// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QStringList>

#include <memory>
#include <vector>

class QQmlApplicationEngine;
class QQmlComponent;

namespace PhosphorControl {
class ApplicationController;
}

namespace Facet {
class SettingsHost;
}

namespace PlasmaZones {

/// The page check of the settings app (`plasmazones-settings --check-pages`),
/// which the test suite runs on the Qt of each CI job.
///
/// A QML file that uses a type or a property that the installed Qt does not
/// have fails only when it loads, and on that Qt only. The page check loads
/// every QML file of the app and both modules through the loader. It shows
/// every page in both modes and checks that each section that a module adds
/// to a page shows with its caption. Then it fails on each QML error and each
/// warning that names a QML file.
namespace PageCheck {

/// Starts to record the warnings that name a QML file. Call before the engine
/// loads anything.
void install();

/// Waits for @p components (every QML file of the app, compiled), loads the
/// modules @p moduleIds of the ModuleHost of @p host, and shows each page of
/// @p app with QML in the simple and the advanced mode, one at a time. Where
/// KDE Frameworks are built in, it also shows the KWin consent section in both
/// of its states, and checks that the Discard of its page discards it. Prints each failure, QML error and recorded
/// warning. Returns the exit code of the process: 0 when there were none, else 1.
int run(QQmlApplicationEngine& engine, PhosphorControl::ApplicationController& app, Facet::SettingsHost& host,
        const QStringList& moduleIds, const std::vector<std::unique_ptr<QQmlComponent>>& components);

} // namespace PageCheck
} // namespace PlasmaZones
