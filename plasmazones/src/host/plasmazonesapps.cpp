// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plasmazonesapps.h"

#include "host/childprocessenvironment.h"
#include <PhosphorEngineRuntime/Logging.h>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QStringList>

#include <utility>

namespace PlasmaZones {

namespace {
bool startInScope(const QString& program, const QStringList& arguments)
{
    const QProcessEnvironment env = childProcessEnvironment();
    // Only route through systemd-run --user --scope when a user systemd
    // instance is reachable in XDG_RUNTIME_DIR. Otherwise startDetached()
    // returns true and systemd-run exits non-zero asynchronously (for example
    // in nested-kwin or non-systemd sessions).
    const QString runtimeDir = env.value(QStringLiteral("XDG_RUNTIME_DIR"));
    if (!runtimeDir.isEmpty() && QFileInfo::exists(QDir(runtimeDir).filePath(QStringLiteral("systemd/private")))) {
        // systemd-run --scope runs the command as a child of this call, so the
        // environment set here is what the application inherits.
        QProcess scoped;
        scoped.setProgram(QStringLiteral("systemd-run"));
        scoped.setArguments(
            QStringList{QStringLiteral("--user"), QStringLiteral("--scope"), QStringLiteral("--"), program}
            + arguments);
        scoped.setProcessEnvironment(env);
        if (scoped.startDetached()) {
            return true;
        }
    }
    QProcess direct;
    direct.setProgram(program);
    direct.setArguments(arguments);
    direct.setProcessEnvironment(env);
    return direct.startDetached();
}
} // namespace

PlasmaZonesApps::PlasmaZonesApps(ProcessLauncher launcher, ExecutableResolver executableResolver)
    : m_launcher(std::move(launcher))
    , m_executableResolver(std::move(executableResolver))
{
}

bool PlasmaZonesApps::openSettings()
{
    return startInScope(QStringLiteral("plasmazones-settings"), {});
}

bool PlasmaZonesApps::openDesktopEffects()
{
    return startInScope(QStringLiteral("systemsettings"), {QStringLiteral("kcm_kwin_effects")});
}

QString PlasmaZonesApps::findEditorExecutable(const QString& applicationDir)
{
    // Resolve dynamically on every call so installing Mullion after daemon
    // start works without restarting plasmazonesd.
    const QString fromPath = QStandardPaths::findExecutable(QStringLiteral("mullion"));
    if (!fromPath.isEmpty()) {
        return fromPath;
    }
    const QString dir = applicationDir.isEmpty() ? QCoreApplication::applicationDirPath() : applicationDir;
    if (!dir.isEmpty()) {
        const QFileInfo local(QDir(dir).filePath(QStringLiteral("mullion")));
        if (local.isFile() && local.isExecutable()) {
            return local.filePath();
        }
    }
    return {};
}

QStringList PlasmaZonesApps::buildEditorArguments(const EditorRequest& request)
{
    // Match Mullion's EditorCommandLine. A screen id goes through verbatim:
    // Mullion matches it against QScreen::name() and looks the geometry up.
    QStringList args;
    if (request.newScrollingTemplate) {
        args << QStringLiteral("--new-scrolling-template");
    } else if (!request.scrollingTemplateId.isEmpty()) {
        args << QStringLiteral("--scrolling-template") << request.scrollingTemplateId;
    } else {
        if (!request.layoutId.isEmpty()) {
            args << QStringLiteral("--layout") << request.layoutId;
        }
        if (!request.screenId.isEmpty()) {
            args << QStringLiteral("--screen") << request.screenId;
        }
    }
    return args;
}

bool PlasmaZonesApps::openEditor(const EditorRequest& request)
{
    const QString program = m_executableResolver ? m_executableResolver() : findEditorExecutable();
    if (program.isEmpty()) {
        qCWarning(lcDaemon) << "Cannot open layout editor because the mullion executable is missing";
        return false;
    }

    const QStringList args = buildEditorArguments(request);

    if (m_launcher) {
        if (!m_launcher(program, args, childProcessEnvironment())) {
            qCWarning(lcDaemon) << "Cannot start layout editor" << program << args;
            return false;
        }
        return true;
    }

    if (!startInScope(program, args)) {
        qCWarning(lcDaemon) << "Cannot start layout editor" << program << args;
        return false;
    }
    return true;
}

} // namespace PlasmaZones
