// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "hostlaunchcontroller.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

class QGuiApplication;
class QQmlEngine;

namespace PhosphorControl {
class ApplicationController;
class ModuleHost;
} // namespace PhosphorControl

namespace Facet {

/// What the app tells the host about itself.
struct HostOptions
{
    /// The application name. The window keeps its settings under it.
    QString applicationName;
    QString version;
    /// The catalogs of the app and of its modules, from the app's
    /// translation directories, in the order of
    /// PhosphorPaths::loadTranslations(). The app sets its directory name
    /// (PhosphorPaths::setAppDirectoryName) first.
    QStringList appCatalogs;
    /// The catalogs that the apps of the suite share.
    QStringList commonCatalogs;
};

/// The host tier of the settings app: what Facet needs whatever modules it
/// shows. It holds the navigation of the window through the
/// ApplicationController of phosphor-control, the ModuleHost over it, the
/// deep links (from the command line and from a second launch through the
/// org.phosphor_works.Facet adaptor), the single-instance claim, the
/// translations and the setup of the window's QML engine.
///
/// The host links only phosphor-libs and Qt, and loads the shared QML modules
/// from the app's import directory. The host firewall
/// (settings/host/cmake/SettingsHostFirewall.cmake) fails the configure when
/// it links or includes anything of the app.
///
/// The pages of PlasmaZones are still built into the app (settings/src), and
/// the app gives them to the host as the ApplicationController that they
/// register into and the navigator that opens an address among them. So the
/// ModuleHost is made, but not started: modules load when the app switches
/// from its built-in pages to the loader.
///
/// GUI thread only.
class SettingsHost : public QObject
{
    Q_OBJECT

public:
    using Navigator = HostLaunchController::Navigator;

    /// Installs the catalogs of @p options on @p app, then gives it the names
    /// of the host: the application name and version of @p options, the
    /// organization, the desktop entry and the window icon. Call it once,
    /// right after the application object is made, before anything that
    /// translates.
    static void setUpApplication(QGuiApplication& app, const HostOptions& options);

    /// Picks the Qt Quick Controls style when QT_QUICK_CONTROLS_STYLE does not
    /// name one: org.kde.desktop in a Plasma session, else Fusion. Call it
    /// before the first QML file loads.
    static void setUpStyle();

    /// Adds the import directory of the shared QML modules (Phosphor.Components,
    /// org.phosphor.zonerendering and phosphor-libs' modules) to @p engine.
    /// @p relativeDirectory is relative to the program's directory, so an
    /// install under any prefix finds it. The process links no copy of these
    /// modules, so a module loaded as a plugin imports the same ones by URI.
    /// Returns false, with a warning, when the directory is missing.
    static bool addSharedQmlImportDirectory(QQmlEngine& engine, const QString& relativeDirectory);

    /// @p controller holds the page tree and the navigation of the window. It
    /// must outlive the host.
    explicit SettingsHost(PhosphorControl::ApplicationController* controller, QObject* parent = nullptr);
    ~SettingsHost() override;

    /// Defined in the source file, because QPointer needs the complete type.
    [[nodiscard]] PhosphorControl::ApplicationController* controller() const;
    /// The module host over controller(). Not started (see the class
    /// comment).
    [[nodiscard]] PhosphorControl::ModuleHost* modules() const
    {
        return m_modules;
    }

    /// Replaces the navigator that navigateTo() calls. The default opens the
    /// page of the address in controller() and hands its anchor to the page.
    /// An empty navigator restores the default. @p navigator must stay
    /// callable for the life of the host.
    void setNavigator(Navigator navigator);

    /// Opens @p address: a page id with an optional "#anchor". Every deep link
    /// comes through here.
    void navigateTo(const QString& address);

    /// Claims the single-instance D-Bus name and exports the deep-link
    /// adaptor, which calls navigateTo(). Returns false when another process
    /// holds the name: then call forwardToRunningInstance() and exit. A later
    /// call claims again with the same adaptor, and returns true while the
    /// name is held.
    bool claimInstance();

private:
    void navigateController(const QString& address);

    QPointer<PhosphorControl::ApplicationController> m_controller;
    PhosphorControl::ModuleHost* m_modules = nullptr;
    Navigator m_navigator;
    HostLaunchController* m_launcher = nullptr;
};

} // namespace Facet
