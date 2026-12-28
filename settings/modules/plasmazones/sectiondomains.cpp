// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "sectiondomains.h"

#include "common/engineruntimenamespace.h"
#include "common/hostsettings.h"
#include "common/workspacesprerequisite.h"
#include "config/settingsvaluelabels.h"
#include "daemonwatcher.h"
#include "phosphor_i18n.h"
#include "plasmazonesmodulelogging.h"
#include "gpudevicelist.h"

#include <PhosphorControl/ApplicationController.h>
#include <PhosphorControl/PageToggle.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/SettingsSchema.h>

#include <QVariantMap>

#include <algorithm>

namespace PlasmaZones {

namespace {

/// The key @p key of @p group, with the default and the validator that the
/// settings schema declares. It has the local name @p name.
/// initPlasmaZonesEngineEnvironment() (called by PlasmaZonesModule::prepare()
/// or initPlasmaZonesHost()) adds the HostSettings keys to the schema before
/// any module loads.
HostKeyDomain::Key schemaKey(const QString& name, const QString& group, const QString& key)
{
    const QVector<PhosphorConfig::KeyDef> defs = cachedSettingsSchema().groups.value(group);
    const auto def = std::find_if(defs.cbegin(), defs.cend(), [&key](const PhosphorConfig::KeyDef& d) {
        return d.key == key;
    });
    Q_ASSERT_X(def != defs.cend(), "schemaKey", "initPlasmaZonesEngineEnvironment() did not run");
    if (def == defs.cend()) {
        qCWarning(lcPlasmaZonesModule).noquote()
            << QStringLiteral(
                   "The settings schema has no key %1/%2. The section shows no value and does not change the key.")
                   .arg(group, key);
        return {name, group, key, QVariant(), {}};
    }
    return {name, group, key, def->defaultValue, def->validator};
}

} // namespace

// ── Rendering ───────────────────────────────────────────────────────────────

QString RenderingDomain::gpuDeviceName()
{
    return QStringLiteral("gpuDevice");
}

RenderingDomain::RenderingDomain(PhosphorConfig::IBackend& backend, const QString& configPath, DaemonWatcher& daemon,
                                 PhosphorControl::ApplicationController* app, QObject* parent)
    : HostKeyDomain(backend, configPath,
                    {schemaKey(gpuDeviceName(), HostSettings::renderingGroup(), HostSettings::gpuKey())}, app, parent)
    , m_daemon(&daemon)
    , m_startupGpuDevice(savedValue(gpuDeviceName()).toString())
    // Each domain reads sysfs and pci.ids once. The GPUs change only when one
    // is plugged in, and the picker does not follow that.
    , m_enumeratedGpus(GpuDeviceList::enumerate())
{
    connect(m_daemon, &DaemonWatcher::runningChanged, this, &RenderingDomain::onDaemonRunningChanged);
    rebuildAvailableGpus();
}

QString RenderingDomain::startupGpuDevice() const
{
    return m_startupGpuDevice;
}

QVariantList RenderingDomain::availableGpus() const
{
    return m_availableGpus;
}

bool RenderingDomain::isDaemonRunning() const
{
    return m_daemon && m_daemon->isRunning();
}

void RenderingDomain::onRefreshed()
{
    rebuildAvailableGpus();
}

bool RenderingDomain::acceptsChange(const Key& key) const
{
    Q_UNUSED(key)
    return !isDaemonRunning();
}

void RenderingDomain::onDaemonRunningChanged()
{
    // A daemon that starts reads the file, so the message that a change
    // applies at the next start compares with that value from now on.
    if (isDaemonRunning()) {
        const QString gpu = savedValue(gpuDeviceName()).toString();
        if (gpu != m_startupGpuDevice) {
            m_startupGpuDevice = gpu;
            Q_EMIT startupGpuDeviceChanged();
        }
    }
    Q_EMIT daemonRunningChanged();
}

void RenderingDomain::rebuildAvailableGpus()
{
    QVariantList gpus;
    QVariantMap automatic;
    automatic.insert(QStringLiteral("text"), PhosphorI18n::tr("Automatic"));
    automatic.insert(QStringLiteral("value"), HostSettings::defaultGpuDevice());
    gpus.append(automatic);
    gpus.append(m_enumeratedGpus);
    // The picker shows the value that the domain holds. A value can name no
    // GPU of this machine (a card that was removed, a config of another
    // machine). Such a value gets a row of its own. The row goes once the value names a GPU
    // that is here.
    const QString stored = value(gpuDeviceName()).toString();
    const bool present = std::any_of(gpus.cbegin(), gpus.cend(), [&stored](const QVariant& row) {
        return row.toMap().value(QStringLiteral("value")).toString() == stored;
    });
    if (!present) {
        QVariantMap missing;
        missing.insert(QStringLiteral("text"), PhosphorI18n::tr("Unavailable device (%1)").arg(stored));
        missing.insert(QStringLiteral("value"), stored);
        gpus.append(missing);
    }
    if (gpus != m_availableGpus) {
        m_availableGpus = gpus;
        Q_EMIT availableGpusChanged();
    }
}

// ── KWin consent ────────────────────────────────────────────────────────────

QString KWinConsentDomain::consentName()
{
    return QStringLiteral("manageKWinPerOutput");
}

QString KWinConsentDomain::workspacesPageId()
{
    return QStringLiteral("placement:workspaces");
}

KWinConsentDomain::KWinConsentDomain(PhosphorConfig::IBackend& backend, const QString& configPath,
                                     PhosphorControl::ApplicationController* app, QObject* parent)
    : HostKeyDomain(
          backend, configPath,
          {schemaKey(consentName(), ConfigDefaults::workspacesBehaviorGroup(), HostSettings::manageKWinPerOutputKey())},
          app, parent)
    , m_app(app)
    , m_consent(value(consentName()).toBool())
{
    WorkspacesPrerequisite& prerequisite = WorkspacesPrerequisite::instance();
    connect(&prerequisite, &WorkspacesPrerequisite::changed, this, &KWinConsentDomain::updateShown);
    if (app != nullptr) {
        // The placement module registers the switch when it loads, which can
        // be before or after this module.
        connect(app, &PhosphorControl::ApplicationController::pageTogglesChanged, this,
                &KWinConsentDomain::followToggle);
    }
    followToggle();
}

bool KWinConsentDomain::featureEnabled() const
{
    return m_featureEnabled;
}

bool KWinConsentDomain::kwinPerOutputDesktops() const
{
    return m_kwinPerOutputDesktops;
}

bool KWinConsentDomain::isShown() const
{
    return m_shown;
}

void KWinConsentDomain::consent()
{
    setValue(consentName(), true);
}

void KWinConsentDomain::onRefreshed()
{
    const bool consent = value(consentName()).toBool();
    if (consent != m_consent) {
        m_consent = consent;
        // The placement module reads the consent from the shared document,
        // and asks again when it is told.
        WorkspacesPrerequisite::instance().notifyConsentChanged();
    }
    updateShown();
}

bool KWinConsentDomain::supportsReset() const
{
    return false;
}

void KWinConsentDomain::resetToDefaults()
{
}

void KWinConsentDomain::followToggle()
{
    PhosphorControl::PageToggle* toggle = m_app ? m_app->pageToggle(workspacesPageId()) : nullptr;
    if (toggle != m_toggle) {
        disconnect(m_toggleConnection);
        m_toggle = toggle;
        if (toggle != nullptr) {
            m_toggleConnection =
                connect(toggle, &PhosphorControl::PageToggle::checkedChanged, this, &KWinConsentDomain::updateShown);
        }
    }
    updateShown();
}

void KWinConsentDomain::updateShown()
{
    const bool featureEnabled = m_toggle != nullptr && m_toggle->isChecked();
    const bool kwinPerOutput = WorkspacesPrerequisite::instance().kwinPerOutputDesktops();
    const bool shown = featureEnabled && !kwinPerOutput && !value(consentName()).toBool();
    if (featureEnabled == m_featureEnabled && kwinPerOutput == m_kwinPerOutputDesktops && shown == m_shown) {
        return;
    }
    m_featureEnabled = featureEnabled;
    m_kwinPerOutputDesktops = kwinPerOutput;
    m_shown = shown;
    Q_EMIT shownChanged();
}

// ── KWin desktop shortcuts ──────────────────────────────────────────────────

QString rebindShortcutsName()
{
    return QStringLiteral("rebindKWinShortcuts");
}

HostKeyDomain* createRebindShortcutsDomain(PhosphorConfig::IBackend& backend, const QString& configPath,
                                           PhosphorControl::ApplicationController* app, QObject* parent)
{
    return new HostKeyDomain(backend, configPath,
                             {schemaKey(rebindShortcutsName(), ConfigDefaults::workspacesBehaviorGroup(),
                                        HostSettings::rebindKWinDesktopShortcutsKey())},
                             app, parent);
}

// ── Focused animation ───────────────────────────────────────────────────────

QString FocusedModeDomain::focusedModeName()
{
    return QStringLiteral("focusedMode");
}

FocusedModeDomain::FocusedModeDomain(PhosphorConfig::IBackend& backend, const QString& configPath,
                                     PhosphorControl::ApplicationController* app, QObject* parent)
    : HostKeyDomain(backend, configPath,
                    {schemaKey(focusedModeName(), ConfigDefaults::animationsGroup(), HostSettings::focusedModeKey())},
                    app, parent)
{
}

QVariantList FocusedModeDomain::options() const
{
    QVariantList options;
    for (const QString& token : HostSettings::focusedModeOptions()) {
        QString text =
            SettingsValueLabels::enumLabel(ConfigDefaults::animationsGroup(), HostSettings::focusedModeKey(), token);
        if (text.isEmpty()) {
            text = token;
        }
        options.append(QVariantMap{{QStringLiteral("text"), text}, {QStringLiteral("value"), token}});
    }
    return options;
}

} // namespace PlasmaZones
