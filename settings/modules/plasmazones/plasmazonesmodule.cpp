// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plasmazonesmodule.h"

#include "common/engineruntimenamespace.h"
#include "common/hostsettings.h"
#include "config/configmigration.h"
#include "daemoncontroller.h"
#include "phosphor_i18n.h"
#include "plasmazonescomposition.h"
#include "plasmazonesmodulelogging.h"
#include "plasmazonesplacementhost.h"
#include "settingsaddress.h"
#include "shortcutreference.h"
#include "version.h"

#include <PhosphorAnimation/PhosphorCurve.h>
#include <PhosphorAnimation/PhosphorProfileRegistry.h>
#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ModuleContext.h>
#include <PhosphorControl/ModuleReleaseNotes.h>
#include <PhosphorControl/Notice.h>
#include <PhosphorEngineRuntime/AnimationBootstrap.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/PlacementSettingsHost.h>
#include <PhosphorFsLoader/ReleaseNotes.h>
#include <PhosphorPaths/SuiteDirectories.h>

#include <QCoreApplication>
#include <QFile>
#include <QLocale>
#include <QPointer>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QTranslator>
#include <QUrl>

#include <utility>

namespace PlasmaZones {

Q_LOGGING_CATEGORY(lcPlasmaZonesModule, "plasmazones.settings.module", QtInfoMsg)

namespace {

constexpr QLatin1StringView kEmbeddedWhatsNewPath(":/plasmazones/whatsnew.json");
constexpr QLatin1StringView kIssuesUrl("https://github.com/phosphorworks/PlasmaZones/issues");

QUrl moduleQmlSource(const char* file)
{
    return QUrl(QStringLiteral("qrc:/qt/qml/org/plasmazones/controlmodule/qml/") + QLatin1String(file));
}

/// One-time migration from the legacy QSettings last-seen release version to
/// PlasmaZones' shared JSON release notes state file. Runs only when the shared
/// state file does not exist yet and a legacy value is present.
void seedLegacyWhatsNewIfNeeded()
{
    const QString stateDir = PhosphorPaths::appStateDirFor(QString(AppDirectoryName));
    if (stateDir.isEmpty()) {
        return;
    }
    const QString stateFilePath = stateDir + QStringLiteral("/whatsnew.json");
    if (QFile::exists(stateFilePath)) {
        return;
    }
    const QString legacySeed = QSettings(QStringLiteral("phosphor-works"), QStringLiteral("plasmazones-settings"))
                                   .value(ConfigDefaults::settingsAppLastSeenWhatsNewVersionKey())
                                   .toString()
                                   .trimmed();
    if (legacySeed.isEmpty()) {
        return;
    }
    PhosphorFsLoader::ReleaseNotesStore store(PhosphorFsLoader::ReleaseNotesStoreOptions{
        .stateFilePath = stateFilePath,
        .releaseFilePath = QString(kEmbeddedWhatsNewPath),
        .appVersion = VERSION_STRING,
        .appName = QStringLiteral("PlasmaZones"),
        .legacySeedVersion = legacySeed,
        .category = &lcPlasmaZonesModule(),
    });
    Q_UNUSED(store);
}

void updateDaemonNotice(PhosphorControl::Notice* notice, const DaemonController* daemon, bool plasmaZonesHostActive)
{
    if (!notice || !daemon) {
        return;
    }
    if (!plasmaZonesHostActive || daemon->isRunning() || daemon->isOtherPlacementHostRunning()) {
        notice->setText(QString());
        notice->setDetail(QString());
        return;
    }
    notice->setText(PhosphorI18n::tr("PlasmaZones is not running."));
    notice->setDetail(PhosphorI18n::tr("Saved settings apply when it starts."));
}

} // namespace

PlasmaZonesModule::PlasmaZonesModule(QObject* parent)
    : QObject(parent)
{
}

PlasmaZonesModule::~PlasmaZonesModule()
{
    m_compositions.clear();
    if (m_translator) {
        if (QCoreApplication* app = QCoreApplication::instance()) {
            app->removeTranslator(m_translator);
        }
        m_translator.clear();
    }
    if (m_animationBootstrap) {
        if (PhosphorAnimation::PhosphorCurve::defaultRegistry() == m_animationBootstrap->curveRegistry()) {
            PhosphorAnimation::PhosphorCurve::setDefaultRegistry(nullptr);
        }
        if (PhosphorAnimation::PhosphorProfileRegistry::defaultRegistry() == m_animationBootstrap->profileRegistry()) {
            PhosphorAnimation::PhosphorProfileRegistry::setDefaultRegistry(nullptr);
        }
        m_animationBootstrap.reset();
    }
}

void PlasmaZonesModule::loadModuleTranslations()
{
    if (m_translationsLoaded) {
        return;
    }
    QCoreApplication* app = QCoreApplication::instance();
    if (!app) {
        return;
    }

    const QString subdir = QLatin1Char('/') + PhosphorPaths::suiteDirectoryName() + QLatin1Char('/')
        + QString(AppDirectoryName) + QStringLiteral("/translations");
    QStringList searchDirs;
    const QStringList dataDirs = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
    searchDirs.reserve(dataDirs.size() + 2);
    for (const QString& dir : dataDirs) {
        const QString candidate = dir + subdir;
        if (!searchDirs.contains(candidate)) {
            searchDirs.append(candidate);
        }
    }
    const QString programDir = QCoreApplication::applicationDirPath();
    if (!programDir.isEmpty()) {
        const QString prefixCandidate = programDir + QStringLiteral("/../share") + subdir;
        if (!searchDirs.contains(prefixCandidate)) {
            searchDirs.append(prefixCandidate);
        }
        const QString buildCandidate = programDir + QStringLiteral("/..");
        if (!searchDirs.contains(buildCandidate)) {
            searchDirs.append(buildCandidate);
        }
    }

    auto translator = std::make_unique<QTranslator>();
    const QLocale locale;
    for (const QString& dir : std::as_const(searchDirs)) {
        if (translator->load(locale, QStringLiteral("control-module-plasmazones"), QStringLiteral("_"), dir)) {
            m_translator = translator.release();
            m_translator->setParent(this);
            app->installTranslator(m_translator);
            qCDebug(lcPlasmaZonesModule) << "Loaded control-module-plasmazones translations from" << dir << "for locale"
                                         << locale.name();
            break;
        }
    }
    m_translationsLoaded = true;
}

void PlasmaZonesModule::prepare(PhosphorControl::ModulePrepareContext& context)
{
    loadModuleTranslations();

    // Register PlasmaZones' engine extensions (host settings schema, migration
    // hooks, shader pack subdirs, decoration surfaces, rule vocabulary) without
    // mutating the host process's PhosphorPaths::appDirectoryName().
    initPlasmaZonesEngineEnvironment();

    // Leave an unparseable config.json in place rather than quarantining it
    // while plasmazonesd may still be running on its last readable state.
    ConfigMigration::setCorruptConfigHandling(ConfigMigration::CorruptConfigHandling::LeaveInPlace);
    if (!ConfigMigration::ensureJsonConfig()) {
        qCWarning(lcPlasmaZonesModule)
            << "Config migration reported a failure. Continuing with whatever the backend can load."
            << "An unparseable config.json stays in place and saves are refused until it is repaired.";
    }

    // Publish PlasmaZones' animation registries so motion previews resolve
    // user curves and per-event timing overrides at daemon timing.
    if (!m_animationBootstrap) {
        m_animationBootstrap = std::make_unique<PhosphorEngineRuntime::AnimationBootstrap>();
    }
    PhosphorAnimation::PhosphorCurve::setDefaultRegistry(m_animationBootstrap->curveRegistry());
    PhosphorAnimation::PhosphorProfileRegistry::setDefaultRegistry(m_animationBootstrap->profileRegistry());

    // Install PlasmaZones' PlacementSettingsHost (wobble lattice, dynamic
    // workspaces prerequisite, KZones importer, and animation timing binding)
    // before the placement module loads, unless another host is already
    // installed or HostDirectory does not resolve PlasmaZones.
    const bool plasmaZonesHostActive = shouldInstallPlasmaZonesPlacementHost();
    if (!m_placementHostInstalled && !PhosphorEngineRuntime::hasPlacementSettingsHost()) {
        if (plasmaZonesHostActive) {
            PhosphorEngineRuntime::PlacementSettingsHost placementHost = plasmaZonesPlacementSettingsHost();
            QPointer<PlasmaZonesModule> self(this);
            placementHost.settingsCreated = [self](PhosphorEngineRuntime::Settings& settings) {
                if (self && self->m_animationBootstrap) {
                    self->m_animationBootstrap->bindToSettings(settings, /*keepLive=*/true);
                }
            };
            PhosphorEngineRuntime::setPlacementSettingsHost(std::move(placementHost));
            m_placementHostInstalled = true;
        } else {
            qCDebug(lcPlasmaZonesModule) << "Active placement host is not plasmazones. Skipping PlacementSettingsHost.";
        }
    }

    seedLegacyWhatsNewIfNeeded();

    // Per-application host chrome objects. Parented to the ApplicationController
    // so they are destroyed cleanly with that window's controller.
    QObject* owner = context.application() ? static_cast<QObject*>(context.application()) : static_cast<QObject*>(this);
    auto* state = new QObject(owner);
    auto* daemon = new DaemonController(state);
    auto* daemonNotice = new PhosphorControl::Notice(state);
    auto* shortcuts = new ShortcutReference(plasmaZonesConfigFilePath(), state);

    const auto refreshNotice = [daemonNotice, daemon, plasmaZonesHostActive] {
        updateDaemonNotice(daemonNotice, daemon, plasmaZonesHostActive);
    };
    connect(daemon, &DaemonController::runningChanged, daemonNotice, refreshNotice);
    connect(daemon, &DaemonController::otherPlacementHostRunningChanged, daemonNotice, refreshNotice);
    refreshNotice();

    PhosphorControl::ReleaseNotesSource releaseNotes;
    releaseNotes.releaseFilePath = QString(kEmbeddedWhatsNewPath);
    releaseNotes.appDirectory = QString(AppDirectoryName);
    releaseNotes.appVersion = VERSION_STRING;
    releaseNotes.issuesUrl = QString(kIssuesUrl);
    releaseNotes.appName = QStringLiteral("PlasmaZones");

    bool allRegistered = true;
    allRegistered = context.registerHeaderControl(moduleQmlSource("DaemonHeaderControl.qml"), daemon) && allRegistered;
    allRegistered = context.registerNotice(daemonNotice) && allRegistered;
    allRegistered = context.registerPageAliases(plasmaZonesPageAliases()) && allRegistered;
    allRegistered = context.registerShortcutReferenceProvider(shortcuts) && allRegistered;
    allRegistered = context.registerReleaseNotes(releaseNotes) && allRegistered;
    if (!allRegistered) {
        disconnect(daemon, nullptr, daemonNotice, nullptr);
        state->deleteLater();
    }
}

void PlasmaZonesModule::registerInto(PhosphorControl::ModuleContext& context)
{
    dropRefused();
    Entry entry;
    entry.composition = std::make_unique<PlasmaZonesComposition>(context, nullptr);
    // The config backend that the domains read belongs to the application.
    // So the composition goes with it, at once. A deferred delete would wait
    // for an event loop that may never run again. The application emits
    // destroyed() from its own destructor, before it destroys the backend.
    // So the composition first cuts what connects its objects to the
    // application, because their destruction must not call it.
    if (PhosphorControl::ApplicationController* app = context.application()) {
        const PlasmaZonesComposition* composition = entry.composition.get();
        entry.applicationGone = connect(app, &QObject::destroyed, this, [this, composition](QObject* application) {
            dropApplication(composition, application);
        });
    }
    m_compositions.push_back(std::move(entry));
    // The host binds or refuses the registration once this call returns.
    QTimer::singleShot(0, this, [this] {
        dropRefused();
    });
}

void PlasmaZonesModule::dropRefused()
{
    for (std::size_t i = m_compositions.size(); i-- > 0;) {
        // No host reads a refused registration, and the host adopted nothing
        // of it. A composition with no application is never bound either.
        if (!m_compositions[i].composition->isBound()) {
            disconnect(m_compositions[i].applicationGone);
            m_compositions.erase(m_compositions.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }
}

void PlasmaZonesModule::dropApplication(const PlasmaZonesComposition* composition, QObject* application)
{
    for (std::size_t i = 0; i < m_compositions.size(); ++i) {
        if (m_compositions[i].composition.get() == composition) {
            m_compositions[i].composition->detachFrom(application);
            disconnect(m_compositions[i].applicationGone);
            m_compositions.erase(m_compositions.begin() + static_cast<std::ptrdiff_t>(i));
            return;
        }
    }
}

} // namespace PlasmaZones
