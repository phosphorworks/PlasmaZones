// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "settingslauncher.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>

#include <utility>

namespace PlasmaZones {

namespace {

bool startDetachedWithEnv(const QString& program, const QStringList& arguments, const QProcessEnvironment& env)
{
    QProcess process;
    process.setProgram(program);
    process.setArguments(arguments);
    process.setProcessEnvironment(env);
    return process.startDetached();
}

} // namespace

KcmSettingsLauncher::KcmSettingsLauncher(ExecutableResolver resolver, ProcessLauncher launcher)
    : m_resolver(std::move(resolver))
    , m_launcher(std::move(launcher))
{
}

QString KcmSettingsLauncher::findExecutable(const QString& name, const QString& applicationDir)
{
    if (name.isEmpty()) {
        return {};
    }
    const QString fromPath = QStandardPaths::findExecutable(name);
    if (!fromPath.isEmpty()) {
        return fromPath;
    }
    const QString dir = applicationDir.isEmpty() ? QCoreApplication::applicationDirPath() : applicationDir;
    if (!dir.isEmpty()) {
        const QFileInfo local(QDir(dir).filePath(name));
        if (local.isFile() && local.isExecutable()) {
            return local.filePath();
        }
    }
    return {};
}

QStringList KcmSettingsLauncher::facetArguments(const QString& page)
{
    if (page.isEmpty()) {
        return {QStringLiteral("--module"), QStringLiteral("placement")};
    }
    return {QStringLiteral("--page"), page};
}

QStringList KcmSettingsLauncher::legacyArguments(const QString& page)
{
    if (page.isEmpty()) {
        return {};
    }
    return {QStringLiteral("--page"), page};
}

QProcessEnvironment KcmSettingsLauncher::buildEnvironment(const QString& activationToken)
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    if (!activationToken.isEmpty()) {
        env.insert(QStringLiteral("XDG_ACTIVATION_TOKEN"), activationToken);
    }
    return env;
}

bool KcmSettingsLauncher::launch(const QString& page, const QString& activationToken)
{
    const QProcessEnvironment env = buildEnvironment(activationToken);
    const auto resolve = [this](const QString& name) {
        return m_resolver ? m_resolver(name) : findExecutable(name);
    };
    const auto start = [this, &env](const QString& program, const QStringList& arguments) {
        return m_launcher ? m_launcher(program, arguments, env) : startDetachedWithEnv(program, arguments, env);
    };

    const QString facet = resolve(QStringLiteral("facet"));
    if (!facet.isEmpty()) {
        const QStringList args = facetArguments(page);
        if (start(facet, args)) {
            return true;
        }
        qWarning() << "Cannot start settings application" << facet << args << "Falling back to plasmazones-settings.";
    }

    const QString legacy = resolve(QStringLiteral("plasmazones-settings"));
    if (!legacy.isEmpty()) {
        const QStringList args = legacyArguments(page);
        if (start(legacy, args)) {
            return true;
        }
        qWarning() << "Cannot start legacy settings application" << legacy << args;
    }

    qWarning() << "Cannot open settings because neither facet nor plasmazones-settings starts. Install the facet "
                  "package.";
    return false;
}

} // namespace PlasmaZones
