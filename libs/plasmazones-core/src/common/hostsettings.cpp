// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "hostsettings.h"
#include "common/engineruntimenamespace.h"

#include "config/configmigration.h"
#include "phosphor_i18n.h"

#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/ConfigMigrationHost.h>
#include <PhosphorEngineRuntime/DecorationSurfaces.h>
#include <PhosphorEngineRuntime/Settings.h>
#include <PhosphorEngineRuntime/SettingsSchema.h>
#include <PhosphorEngineRuntime/SettingsSchemaChoices.h>
#include <PhosphorEngineRuntime/SettingsService.h>
#include <PhosphorPaths/SuiteDirectories.h>
#include <PhosphorEngineRuntime/Constants.h>

#include <PhosphorConfig/Schema.h>
#include <PhosphorEngineRules/MatchFields.h>
#include <PhosphorEngineRules/Registration.h>
#include <PhosphorRules/RuleAction.h>
#include <PhosphorSurface/SurfacePackLocation.h>
#include <PhosphorZoneRendering/OverlayPackLocation.h>

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>

namespace PlasmaZones {

namespace {

void appendHostSchema(PhosphorConfig::Schema& schema)
{
    schema.groups[ConfigDefaults::workspacesBehaviorGroup()] += QList<PhosphorConfig::KeyDef>{
        {HostSettings::manageKWinPerOutputKey(), HostSettings::defaultManageKWinPerOutput(), QMetaType::Bool,
         QStringLiteral("Records that the user consented to PlasmaZones writing KWin's PerOutputVirtualDesktops key. "
                        "The key is never written without this, and never reverted when the feature is disabled.")},
        {HostSettings::rebindKWinDesktopShortcutsKey(), HostSettings::defaultRebindKWinDesktopShortcuts(),
         QMetaType::Bool,
         QStringLiteral("Takes over KWin's stock Switch One Desktop and Walk Through Desktops shortcuts while the "
                        "feature is on, since they walk the whole shared desktop pool rather than one monitor's "
                        "list. Restored on disable.")},
    };
    schema.groups[ConfigDefaults::animationsGroup()] += QList<PhosphorConfig::KeyDef>{
        {HostSettings::focusedModeKey(), HostSettings::defaultFocusedMode(), QMetaType::QString,
         QStringLiteral("When the Focused animation plays, and on which part of the window. It can play on every "
                        "focus change, or only when a window comes to the front over a window that covered it. In "
                        "the last case it can play on the whole window or only on the part that was covered. Any other "
                        "value means the default, which plays on every focus change."),
         [](const QVariant& v) {
             return QVariant(HostSettings::normalizeFocusedMode(v.toString()));
         },
         tokenChoices(HostSettings::focusedModeOptions())},
    };
    // Each key coerces on read and write, so a hand-edited config cannot
    // persist a value startup would act on.
    schema.groups[HostSettings::renderingGroup()] = {
        // A free string, not a token enum: the legal values are the machine's
        // GPUs, so there are no declared choices (the picker enumerates DRM
        // render nodes at runtime).
        {HostSettings::gpuKey(), HostSettings::defaultGpuDevice(), QMetaType::QString,
         QStringLiteral("GPU that draws the zone overlays and on-screen displays. Automatic lets the graphics driver "
                        "decide. KWin composites window contents, so those are unaffected."),
         [](const QVariant& v) {
             return QVariant(HostSettings::normalizeGpuDevice(v.toString()));
         }},
    };
}

/// The GPU pin names hardware another machine cannot satisfy. The consent
/// this machine's user gave for PlasmaZones to write KWin's
/// PerOutputVirtualDesktops key must never be granted by an import from
/// elsewhere, nor silently withdrawn by a profile switch.
bool isHostMachineScopedKey(const QString& group, const QString& key)
{
    if (group == HostSettings::renderingGroup()) {
        return key == HostSettings::gpuKey();
    }
    return group == ConfigDefaults::workspacesBehaviorGroup() && key == HostSettings::manageKWinPerOutputKey();
}

QList<HostEnumLabels> hostEnumLabels()
{
    return {
        {ConfigDefaults::animationsGroup(),
         HostSettings::focusedModeKey(),
         {
             {QStringLiteral("always"), PhosphorI18n::tr("On every focus change")},
             {QStringLiteral("covered"), PhosphorI18n::tr("When the window was covered")},
             {QStringLiteral("revealed"), PhosphorI18n::tr("On the part that was covered")},
         }},
    };
}

} // namespace

QString plasmaZonesConfigDir()
{
    QString root = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (root.isEmpty()) {
        root = QDir::homePath() + QStringLiteral("/.config");
    }
    return root + QLatin1Char('/') + PhosphorPaths::appDataSubdirFor(QString(AppDirectoryName));
}

QString plasmaZonesConfigFilePath()
{
    return plasmaZonesConfigDir() + QStringLiteral("/config.json");
}

void initPlasmaZonesEngineEnvironment()
{
    // Before any QML or surface pack lookup: the surface packs are shared with
    // the other apps that draw them, and every lookup (SurfaceShaderItem's
    // include paths, the `builtin:` buffer fallback, the settings' user
    // directory) searches the subdir phosphor-shader-packs installs to.
    PhosphorSurfaceShaders::setSurfacePackDataSubdir(QStringLiteral(PHOSPHOR_SURFACE_PACKS_DATA_SUBDIR));
    // The zone-overlay packs, where phosphor-shader-packs installs them: the roots
    // ZoneShaderItem and the warm bake trust for includes and vertex stages.
    PhosphorZoneRendering::setOverlayPackDataSubdir(ConfigDefaults::overlaysSubdir());
    // The decoration surfaces of the engine, before a Settings parses the
    // decoration tree and drops an override at a path it does not know. The
    // store keeps the plasmashell leaves of the KWin effect, and the leaves of
    // any other shell, through the open `shell` family of that table.
    PhosphorEngineRuntime::registerDecorationSurfaces();
    setHostSettingsExtension({&appendHostSchema, &isHostMachineScopedKey, &hostEnumLabels});
    // PlasmaZones' settings format history: the schema version that the
    // engine runtime stamps, the chain that brings an older config to it, and
    // what a settings module runs on an imported file and a profile.
    PhosphorEngineRuntime::ConfigMigrationHost migration;
    migration.schemaVersion = ConfigSchemaVersion;
    migration.configFilePath = &plasmaZonesConfigFilePath;
    migration.ensureConfig = &ConfigMigration::ensureJsonConfig;
    migration.conversionIsDue = &ConfigMigration::conversionIsDue;
    migration.oldestProfileVersion = ConfigMigration::OldestProfileVersion;
    migration.migrateProfile = &ConfigMigration::migrateProfileDelta;
    migration.quarantineCopies = &ConfigMigration::quarantineCopies;
    migration.migrateImportedConfig = &ConfigMigration::migrateImportedConfig;
    migration.convertLegacyConfig = &ConfigMigration::convertLegacyConfig;
    migration.oldestImportOverRules = ConfigMigration::FirstRuleStoreSchemaVersion;
    setConfigMigrationHost(migration);
    // The rule vocabulary, before the config migration or a RuleStore loads
    // rules.json. Every process registers every domain: each one writes the
    // file or lists every action to the user. PlasmaZones adds no action of
    // its own, so the engine's vocabulary is the whole of it. The same holds
    // for the match fields: the placement fields of the engines.
    PhosphorEngineRules::registerAllActions(PhosphorRules::ActionRegistry::instance());
    PhosphorEngineRules::registerPlacementFields(PhosphorRules::FieldRegistry::instance());
}

void initPlasmaZonesHost()
{
    PhosphorPaths::setAppDirectoryName(AppDirectoryName);
    initPlasmaZonesEngineEnvironment();
}

HostSettings::HostSettings(Settings* settings, QObject* parent)
    : QObject(parent)
    , m_settings(settings)
{
    connect(m_settings, &Settings::hostValueChanged, this, [this](const QString& group, const QString& key) {
        if (group == renderingGroup()) {
            if (key == gpuKey()) {
                Q_EMIT gpuDeviceChanged();
            }
        } else if (group == ConfigDefaults::workspacesBehaviorGroup()) {
            if (key == manageKWinPerOutputKey()) {
                Q_EMIT workspacesManageKWinPerOutputChanged();
            } else if (key == rebindKWinDesktopShortcutsKey()) {
                Q_EMIT workspacesRebindKWinShortcutsChanged();
            }
        } else if (group == ConfigDefaults::animationsGroup() && key == focusedModeKey()) {
            Q_EMIT animationFocusedModeChanged();
        }
    });
}

void HostSettings::registerWith(SettingsService* service)
{
    // A malformed token is refused at the boundary rather than coerced: the
    // schema's coercion would store the default and setSetting would report a
    // write that never happened. The bus carries only {key, type}, no choices.
    // Only "auto" or a well-formed vendor:device pair, in any case or
    // whitespace variation that normalizes to itself.
    service->registerHostSetting(
        QStringLiteral("gpuDevice"), QStringLiteral("string"), renderingGroup(), gpuKey(),
        [this]() {
            return QVariant(gpuDevice());
        },
        [this](const QVariant& value) {
            const QString raw = value.toString();
            const QString normalized = normalizeGpuDevice(raw);
            if (normalized != raw.toLower().trimmed()) {
                return false;
            }
            setGpuDevice(normalized);
            return true;
        });
    // The KWin effect reads this to choose when and where the Focused
    // animation plays. An unknown token is refused, as the GPU value above
    // is.
    service->registerHostSetting(
        QStringLiteral("animationFocusedMode"), QStringLiteral("string"), ConfigDefaults::animationsGroup(),
        focusedModeKey(),
        [this]() {
            return QVariant(animationFocusedMode());
        },
        [this](const QVariant& value) {
            const QString requested = value.toString().toLower().trimmed();
            if (!focusedModeOptions().contains(requested)) {
                return false;
            }
            setAnimationFocusedMode(requested);
            return true;
        });
}

QString HostSettings::manageKWinPerOutputKey()
{
    return QStringLiteral("ManageKWinPerOutput");
}

QString HostSettings::rebindKWinDesktopShortcutsKey()
{
    return QStringLiteral("RebindKWinDesktopShortcuts");
}

bool HostSettings::workspacesManageKWinPerOutput() const
{
    return m_settings->hostValue(ConfigDefaults::workspacesBehaviorGroup(), manageKWinPerOutputKey()).toBool();
}

void HostSettings::setWorkspacesManageKWinPerOutput(bool consented)
{
    m_settings->setHostValue(ConfigDefaults::workspacesBehaviorGroup(), manageKWinPerOutputKey(), consented);
}

bool HostSettings::workspacesRebindKWinShortcuts() const
{
    return m_settings->hostValue(ConfigDefaults::workspacesBehaviorGroup(), rebindKWinDesktopShortcutsKey()).toBool();
}

void HostSettings::setWorkspacesRebindKWinShortcuts(bool takeOver)
{
    m_settings->setHostValue(ConfigDefaults::workspacesBehaviorGroup(), rebindKWinDesktopShortcutsKey(), takeOver);
}

QString HostSettings::animationFocusedMode() const
{
    return m_settings->hostValue(ConfigDefaults::animationsGroup(), focusedModeKey()).toString();
}

void HostSettings::setAnimationFocusedMode(const QString& mode)
{
    m_settings->setHostValue(ConfigDefaults::animationsGroup(), focusedModeKey(), mode);
}

QString HostSettings::gpuDevice() const
{
    return m_settings->hostValue(renderingGroup(), gpuKey()).toString();
}

void HostSettings::setGpuDevice(const QString& gpu)
{
    m_settings->setHostValue(renderingGroup(), gpuKey(), gpu);
}

QString HostSettings::renderingGroup()
{
    return QStringLiteral("Rendering");
}

QString HostSettings::gpuKey()
{
    return QStringLiteral("Gpu");
}

QString HostSettings::focusedModeKey()
{
    return QStringLiteral("FocusedMode");
}

QString HostSettings::defaultFocusedMode()
{
    return QStringLiteral("always");
}

const QStringList& HostSettings::focusedModeOptions()
{
    static const QStringList options = {
        QStringLiteral("always"),
        QStringLiteral("covered"),
        QStringLiteral("revealed"),
    };
    return options;
}

QString HostSettings::normalizeFocusedMode(const QString& raw)
{
    const QString normalized = raw.toLower().trimmed();
    return focusedModeOptions().contains(normalized) ? normalized : defaultFocusedMode();
}

QString HostSettings::defaultGpuDevice()
{
    return QStringLiteral("auto");
}

QString HostSettings::normalizeGpuDevice(const QString& raw)
{
    const QString normalized = raw.toLower().trimmed();
    if (normalized.isEmpty() || normalized == defaultGpuDevice()) {
        return defaultGpuDevice();
    }
    // Exactly four hex digits per field: sysfs prints PCI ids as 0x%04x and
    // GpuDeviceList emits them 0x-stripped, so a shorter form never comes from
    // a legitimate producer. anchoredPattern (\A...\z) keeps the anchoring
    // independent of the trim above (PCRE '$' alone would still match before a
    // trailing newline).
    static const QRegularExpression pciPair(
        QRegularExpression::anchoredPattern(QStringLiteral("[0-9a-f]{4}:[0-9a-f]{4}")));
    return pciPair.match(normalized).hasMatch() ? normalized : defaultGpuDevice();
}

HostSettings::RenderingBootConfig HostSettings::readRenderingConfigFromDisk()
{
    // Only the Rendering group is needed, so no config backend is built
    // (which would parse and track the whole file).
    RenderingBootConfig out{defaultGpuDevice()};
    QFile file(plasmaZonesConfigFilePath());
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return out;
    }
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) {
        return out;
    }
    const QJsonObject rendering = doc.object().value(renderingGroup()).toObject();
    if (rendering.contains(gpuKey())) {
        out.gpuDevice = normalizeGpuDevice(rendering.value(gpuKey()).toString(defaultGpuDevice()));
    }
    return out;
}

} // namespace PlasmaZones
