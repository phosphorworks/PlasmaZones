// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <memory>
#include <vector>

class QQmlApplicationEngine;
class QQmlComponent;

namespace PlasmaZones {

class CompositionRoot;

/// The page check of the settings app (`plasmazones-settings --check-pages`),
/// which the test suite runs on the Qt of each CI job.
///
/// A QML file that uses a type or a property that the installed Qt does not
/// have fails only when it loads, and on that Qt only. The page check loads
/// every QML file of the app and shows every page in both modes, then fails on
/// each QML error and each warning that names a QML file.
namespace PageCheck {

/// Starts to record the warnings that name a QML file. Call before the engine
/// loads anything.
void install();

/// Waits for @p components (every QML file of the app, compiled) and shows
/// each page with QML in the simple and the advanced mode, one at a time.
/// Prints each QML error and each recorded warning. Returns the exit code of
/// the process: 0 when there were none, else 1.
int run(QQmlApplicationEngine& engine, CompositionRoot& root,
        const std::vector<std::unique_ptr<QQmlComponent>>& components);

} // namespace PageCheck
} // namespace PlasmaZones
