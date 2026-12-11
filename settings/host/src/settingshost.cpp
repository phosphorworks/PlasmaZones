// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "settingshost.h"

#include "hostidentity.h"
#include "hostlogging.h"

#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ModuleHost.h>
#include <PhosphorPaths/Translations.h>

#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlEngine>
#include <QQuickStyle>

namespace Facet {

void SettingsHost::setUpApplication(QGuiApplication& app, const HostOptions& options)
{
    PhosphorPaths::loadTranslations(&app, options.appCatalogs, options.commonCatalogs);

    app.setApplicationName(options.applicationName);
    app.setApplicationVersion(options.version);
    app.setOrganizationName(QStringLiteral("phosphor-works"));
    app.setOrganizationDomain(QStringLiteral("phosphor-works.org"));
    app.setDesktopFileName(HostIdentity::AppId);
    QGuiApplication::setWindowIcon(QIcon::fromTheme(HostIdentity::AppId));
}

void SettingsHost::setUpStyle()
{
    if (!qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE")) {
        return;
    }
    const QString desktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP").toLower();
    if (desktop.contains(QLatin1String("kde")) || desktop.contains(QLatin1String("plasma"))) {
        QQuickStyle::setStyle(QStringLiteral("org.kde.desktop"));
    } else {
        QQuickStyle::setStyle(QStringLiteral("Fusion"));
    }
}

bool SettingsHost::addSharedQmlImportDirectory(QQmlEngine& engine, const QString& relativeDirectory)
{
    const QString directory = QDir::cleanPath(QDir(QCoreApplication::applicationDirPath()).filePath(relativeDirectory));
    if (!QFileInfo::exists(directory)) {
        qCWarning(lcHost) << "The QML import directory" << directory
                          << "is missing: the shared QML modules will not load";
        return false;
    }
    engine.addImportPath(directory);
    return true;
}

SettingsHost::SettingsHost(PhosphorControl::ApplicationController* controller, QObject* parent)
    : QObject(parent)
    , m_controller(controller)
    , m_modules(new PhosphorControl::ModuleHost(controller, this))
{
    Q_ASSERT(controller);
}

SettingsHost::~SettingsHost() = default;

PhosphorControl::ApplicationController* SettingsHost::controller() const
{
    return m_controller;
}

void SettingsHost::setNavigator(Navigator navigator)
{
    m_navigator = std::move(navigator);
}

void SettingsHost::navigateTo(const QString& address)
{
    if (address.isEmpty()) {
        return;
    }
    if (m_navigator) {
        m_navigator(address);
    } else {
        navigateController(address);
    }
}

void SettingsHost::navigateController(const QString& address)
{
    if (!m_controller) {
        return;
    }
    const qsizetype hash = address.indexOf(QLatin1Char('#'));
    const QString page = hash < 0 ? address : address.left(hash);
    const QString anchor = hash < 0 ? QString() : address.mid(hash + 1);
    // The anchor first: the page takes it when it is built, and the page
    // change below builds it.
    m_controller->setPendingAnchor(page, anchor);
    m_controller->setCurrentPageId(page);
}

bool SettingsHost::claimInstance()
{
    // A second call claims again through the same launcher. A second
    // launcher would export a second object at the same path, fail, and
    // release the name that the first one holds.
    if (m_launcher) {
        return m_launcher->claim();
    }
    m_launcher = new HostLaunchController(
        [this](const QString& address) {
            navigateTo(address);
        },
        this);
    return m_launcher->claim();
}

} // namespace Facet
