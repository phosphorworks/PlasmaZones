// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

#include <functional>

namespace PlasmaZones {

/**
 * @brief Resolves and launches Facet from the KCM.
 *
 * Kept free of KCMUtils and plasmazones_core so unit tests run in both
 * KDE Frameworks and portable builds.
 */
class KcmSettingsLauncher
{
public:
    using ExecutableResolver = std::move_only_function<QString(const QString& name)>;
    using ProcessLauncher = std::move_only_function<bool(const QString& program, const QStringList& arguments,
                                                         const QProcessEnvironment& env)>;

    explicit KcmSettingsLauncher(ExecutableResolver resolver = {}, ProcessLauncher launcher = {});

    /// Locates @p name on PATH, or in @p applicationDir (defaults to
    /// QCoreApplication::applicationDirPath() when empty). Returns an empty
    /// string when no executable file exists.
    [[nodiscard]] static QString findExecutable(const QString& name, const QString& applicationDir = {});

    /// Command-line arguments for `facet`: `{"--module", "placement"}` when @p page
    /// is empty, or `{"--page", page}` when non-empty.
    [[nodiscard]] static QStringList facetArguments(const QString& page);

    /// Builds the child environment, inserting `XDG_ACTIVATION_TOKEN` when
    /// @p activationToken is non-empty and preserving any inherited token otherwise.
    [[nodiscard]] static QProcessEnvironment buildEnvironment(const QString& activationToken = {});

    /// Launches `facet` with `--module placement` (or `--page <page>`).
    /// Returns true when `facet` starts.
    [[nodiscard]] bool launch(const QString& page = {}, const QString& activationToken = {});

private:
    ExecutableResolver m_resolver;
    ProcessLauncher m_launcher;
};

} // namespace PlasmaZones
