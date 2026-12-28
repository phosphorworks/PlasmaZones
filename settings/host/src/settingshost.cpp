// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "settingshost.h"

#include "hostidentity.h"
#include "hostlogging.h"

#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ModuleHost.h>
#include <PhosphorControl/PageRegistry.h>
#include <PhosphorPaths/Translations.h>

#include <QCoreApplication>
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
    // A quit that is not a close of the window: the window asks the user
    // about the staged edits only when the user closes it.
    if (QCoreApplication* application = QCoreApplication::instance()) {
        connect(application, &QCoreApplication::aboutToQuit, this, &SettingsHost::discardStagedEdits);
    }
}

SettingsHost::~SettingsHost()
{
    // Before the controller goes: its config backends save what is staged in
    // them when they are destroyed.
    discardStagedEdits();
}

void SettingsHost::discardStagedEdits()
{
    if (!m_controller) {
        return;
    }
    // discardAll() refuses while an async batch waits for a domain, and the
    // event loop no longer runs to finish it.
    if (m_controller->isApplying() || m_controller->isDiscarding()) {
        qCInfo(lcHost) << "Stopping the save or discard that still waits, because the application ends";
        m_controller->forceResetAsyncState();
    }
    if (m_controller->isDirty()) {
        qCInfo(lcHost) << "Discarding the unsaved changes, because the application ends";
        m_controller->discardAll();
    }
}

PhosphorControl::ApplicationController* SettingsHost::controller() const
{
    return m_controller;
}

void SettingsHost::setNavigator(Navigator navigator)
{
    m_navigator = std::move(navigator);
}

void SettingsHost::setAddressMap(AddressMap map)
{
    m_addressMap = std::move(map);
}

void SettingsHost::navigateTo(const QString& address)
{
    if (address.isEmpty()) {
        return;
    }
    QString target = m_modules ? m_modules->resolvePageAlias(address) : address;
    if (m_addressMap) {
        target = m_addressMap(target);
    }
    if (m_navigator) {
        m_navigator(target);
    } else {
        navigateController(target);
    }
}

QString SettingsHost::defaultStartAddress() const
{
    if (!m_controller || !m_controller->registry()) {
        return {};
    }
    const PhosphorControl::PageRegistry* registry = m_controller->registry();
    const bool advanced = registry->showAdvanced();
    QString fallback;
    for (const PhosphorControl::PageRegistry::Entry* entry : registry->pagesInTreeOrder()) {
        if (!entry || entry->qmlSource.isEmpty() || entry->isHidden) {
            continue;
        }
        if (registry->allowedInMode(entry->id, advanced)) {
            return entry->id;
        }
        if (fallback.isEmpty() && registry->allowedInMode(entry->id, !advanced)) {
            fallback = entry->id;
        }
    }
    return fallback;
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

HostLaunchController::AcquireResult
SettingsHost::claimInstance(const QStringList& arguments, const QString& activationToken, const QString& socketPath)
{
    if (!m_launcher) {
        const QString resolvedPath = socketPath.isEmpty()
            ? HostLaunchController::defaultSocketPath(QCoreApplication::applicationName())
            : socketPath;
        m_launcher = new HostLaunchController(
            resolvedPath,
            [this](const QString& address) {
                navigateTo(address);
            },
            this);
    }
    return m_launcher->acquireOrForward(arguments, activationToken);
}

} // namespace Facet
