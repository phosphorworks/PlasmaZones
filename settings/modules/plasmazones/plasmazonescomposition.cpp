// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "plasmazonescomposition.h"

#include "aboutpagecontroller.h"
#include "common/engineruntimenamespace.h"
#include "daemonwatcher.h"
#include "phosphor_i18n.h"
#include "plasmazonesmodulelogging.h"
#include "sectiondomains.h"

#include <PhosphorConfig/JsonBackend.h>
#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/ModuleContext.h>
#include <PhosphorControl/Notice.h>
#include <PhosphorControl/PageRegistry.h>
#include <PhosphorEngineRuntime/ConfigBackends.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorProtocol/ClientHelpers.h>

#include <QTimer>
#include <QUrl>

namespace PlasmaZones {

namespace {

/// The QML of the module, in its static QML module org.plasmazones.controlmodule.
QUrl qmlSource(const char* file)
{
    return QUrl(QStringLiteral("qrc:/qt/qml/org/plasmazones/controlmodule/qml/") + QLatin1String(file));
}

} // namespace

QString PlasmaZonesComposition::aboutPageId()
{
    return QStringLiteral("about");
}

PlasmaZonesComposition::PlasmaZonesComposition(PhosphorControl::ModuleContext& context, QObject* parent)
    : QObject(parent)
    , m_app(context.application())
    , m_aboutScopedId(context.pageId(aboutPageId()))
{
    // The config file that the module shares with the placement module, so
    // one Apply writes the keys of both. The host runs the config migration
    // before it loads a module.
    PhosphorConfig::IBackend* backend =
        context.configBackend(ConfigDefaults::configFilePath(), [](const QString& path) {
            return createConfigBackend(path);
        });
    const auto* json = dynamic_cast<const PhosphorConfig::JsonBackend*>(backend);
    if (json == nullptr) {
        qCWarning(lcPlasmaZonesModule)
            << "The host gave no config backend over a file, so the module registers nothing";
        return;
    }
    const QString configFile = json->filePath();

    m_daemon = new DaemonWatcher(this);
    m_daemonNotice = new PhosphorControl::Notice(this);
    m_about = new AboutPageController(m_aboutScopedId, this);
    m_rendering = new RenderingDomain(*backend, configFile, *m_daemon, m_app, this);
    m_consent = new KWinConsentDomain(*backend, configFile, m_app, this);
    m_rebind = createRebindShortcutsDomain(*backend, configFile, m_app, this);
    m_focusedMode = new FocusedModeDomain(*backend, configFile, m_app, this);

    connect(m_daemon, &DaemonWatcher::runningChanged, this, &PlasmaZonesComposition::refreshDaemonNotice);
    refreshDaemonNotice();
    // The daemon reads the config file only when it is told to. The placement
    // module tells it after its own save, but an Apply that changes only keys
    // of this module does not run that save.
    for (HostKeyDomain* domain : {static_cast<HostKeyDomain*>(m_rendering), static_cast<HostKeyDomain*>(m_consent),
                                  m_rebind, static_cast<HostKeyDomain*>(m_focusedMode)}) {
        connect(domain, &HostKeyDomain::fileWritten, this, &PlasmaZonesComposition::scheduleDaemonReload);
    }

    context.registerPage(aboutPageId(), m_about, qmlSource("AboutPage.qml"));
    context.registerExtension(QStringLiteral("rendering"), m_rendering, qmlSource("RenderingSection.qml"));
    context.registerExtension(QStringLiteral("workspacesKWinConsent"), m_consent, qmlSource("KWinConsentSection.qml"));
    context.registerExtension(QStringLiteral("workspacesRebindKWinShortcuts"), m_rebind,
                              qmlSource("KWinDesktopShortcutsSection.qml"));
    context.registerExtension(QStringLiteral("focusedMode"), m_focusedMode, qmlSource("FocusedModeSection.qml"));
    context.registerNotice(m_daemonNotice);
}

PlasmaZonesComposition::~PlasmaZonesComposition()
{
    // The application can close in the pass of the Apply, before the timer
    // fires. The daemon must still read the file, or its next save writes
    // the old values back. A queued message can be lost when the process
    // exits, so the call waits for the reply, as the editor does on exit.
    if (m_reloadScheduled && m_daemon->isRunning()) {
        PhosphorProtocol::ClientHelpers::reloadDaemonSettingsBlocking();
    }
}

bool PlasmaZonesComposition::isBound() const
{
    return m_app && m_about != nullptr && m_app->registry()->controller(m_aboutScopedId) == m_about;
}

void PlasmaZonesComposition::detachFrom(QObject* application)
{
    QObject::disconnect(this, nullptr, application, nullptr);
    const QList<QObject*> children = findChildren<QObject*>();
    for (QObject* child : children) {
        QObject::disconnect(child, nullptr, application, nullptr);
    }
}

void PlasmaZonesComposition::scheduleDaemonReload()
{
    if (!m_daemon->isRunning() || m_reloadScheduled) {
        return;
    }
    m_reloadScheduled = true;
    QTimer::singleShot(0, this, [this] {
        m_reloadScheduled = false;
        if (m_daemon->isRunning()) {
            PhosphorProtocol::ClientHelpers::reloadDaemonSettings(this, QStringLiteral("plasmazones module"));
        }
    });
}

void PlasmaZonesComposition::refreshDaemonNotice()
{
    if (m_daemon->isRunning()) {
        m_daemonNotice->setText(QString());
        m_daemonNotice->setDetail(QString());
        return;
    }
    m_daemonNotice->setText(PhosphorI18n::tr("PlasmaZones is not running."));
    m_daemonNotice->setDetail(PhosphorI18n::tr("Saved settings apply when it starts."));
}

} // namespace PlasmaZones
