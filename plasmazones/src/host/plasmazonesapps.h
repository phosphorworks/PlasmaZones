// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/engineruntimenamespace.h"
#include <PhosphorEngineRuntime/IHostApps.h>

#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

#include <functional>

namespace PlasmaZones {

/**
 * @brief IHostApps for plasmazonesd: facet (fallback plasmazones-settings) and mullion
 *
 * Each starts with the environment the daemon inherited rather than the one it
 * runs with (childProcessEnvironment): the GPU-preference variables the daemon
 * exported come out, since an inherited DRI_PRIME or QT_VK_PHYSICAL_DEVICE_INDEX
 * would trip the child's pre-set-value guards and freeze it on this process's
 * stale pin, and so do the variables the daemon set for itself as a background
 * service, while what it cleared is put back. Only what the daemon changed is
 * touched, so the user's own session exports (including XDG_ACTIVATION_TOKEN)
 * still reach the child.
 */
class PlasmaZonesApps : public IHostApps
{
public:
    using ProcessLauncher = std::move_only_function<bool(const QString& program, const QStringList& arguments,
                                                         const QProcessEnvironment& env)>;
    using ExecutableResolver = std::move_only_function<QString()>;
    using NamedExecutableResolver = std::move_only_function<QString(const QString& name)>;
    using FailureNotifier = std::move_only_function<void()>;

    explicit PlasmaZonesApps(ProcessLauncher launcher = {}, ExecutableResolver executableResolver = {},
                             NamedExecutableResolver settingsExecutableResolver = {},
                             FailureNotifier onSettingsLaunchFailed = {});

    /// Launches facet (`--module placement`), falling back to plasmazones-settings
    /// while present, in its own systemd scope (systemd-run --user --scope) so
    /// stopping the daemon's service does not take the settings app with it;
    /// started directly when systemd-run is unavailable. Returns false when
    /// neither settings binary can be started.
    bool openSettings() override;
    /// The Desktop Effects page of System Settings, started in the same way.
    static bool openDesktopEffects();
    /// Launches mullion from PATH, or beside the daemon's binary, in its own
    /// systemd scope (falling back to direct start when systemd-run is
    /// unavailable) so stopping the daemon does not close an open editor.
    /// Returns false when mullion is missing or fails to start.
    bool openEditor(const EditorRequest& request) override;

    /// Locates @p name on PATH, or in @p applicationDir (or the daemon's binary
    /// directory when empty). Returns an empty string when no executable binary
    /// exists.
    [[nodiscard]] static QString findExecutable(const QString& name, const QString& applicationDir = {});

    /// Locates the mullion executable on PATH, or in @p applicationDir (or the
    /// daemon's binary directory when empty). Returns an empty string when no
    /// executable binary exists.
    [[nodiscard]] static QString findEditorExecutable(const QString& applicationDir = {});

    /// Builds Mullion command-line arguments for @p request.
    [[nodiscard]] static QStringList buildEditorArguments(const EditorRequest& request);

private:
    ProcessLauncher m_launcher;
    ExecutableResolver m_executableResolver;
    NamedExecutableResolver m_settingsExecutableResolver;
    FailureNotifier m_onSettingsLaunchFailed;
};

} // namespace PlasmaZones
