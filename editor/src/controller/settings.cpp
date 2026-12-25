// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "../EditorController.h"
#include "common/plasmazoneslogging.h"
#include "common/engineruntimenamespace.h"
#include "../services/EditorIpcClient.h"
#include "../services/ZoneManager.h"
#include "../services/SnappingService.h"
#include <PhosphorEngineRuntime/Constants.h>
#include <PhosphorEngineRuntime/Logging.h>

#include <PhosphorProtocol/ScrollAxisEnum.h>
#include <PhosphorScreens/ScreenIdentity.h>

#include "phosphor_i18n.h"
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include "config/configmigration.h"
#include <PhosphorEngineRuntime/ConfigBackends.h>
#include <PhosphorEngineRuntime/SettingsSchema.h>

#include <PhosphorConfig/Store.h>
#include <PhosphorFsLoader/WatchedFileSet.h>
#include <QRegularExpression>

namespace PlasmaZones {

QString EditorController::validateZoneName(const QString& zoneId, const QString& name)
{
    // Empty names are allowed
    if (name.isEmpty()) {
        return QString();
    }

    // Check maximum length (shared with the daemon's IPC boundary clamp)
    if (name.length() > MaxLayoutNameLength) {
        return PhosphorI18n::tr("Zone name cannot exceed %1 characters").arg(MaxLayoutNameLength);
    }

    // Check for invalid characters (allow alphanumeric, spaces, hyphens, underscores)
    // But be lenient - allow most characters for internationalization
    // Only block characters that could break JSON or filenames
    static const QRegularExpression invalidChars(QStringLiteral("[<>\"'\\\\]"));
    const QRegularExpressionMatch match = invalidChars.match(name);
    if (match.hasMatch()) {
        return PhosphorI18n::tr("Zone name contains invalid characters: < > \" ' \\");
    }

    // Check for duplicate names (excluding the current zone)
    if (m_zoneManager) {
        QVariantList zones = m_zoneManager->zones();
        for (const QVariant& zoneVar : zones) {
            QVariantMap zone = zoneVar.toMap();
            QString otherZoneId = zone.value(::PhosphorZones::ZoneJsonKeys::Id).toString();
            if (otherZoneId != zoneId) {
                QString otherName = zone.value(::PhosphorZones::ZoneJsonKeys::Name).toString();
                if (otherName == name) {
                    return PhosphorI18n::tr("A zone with this name already exists");
                }
            }
        }
    }

    return QString(); // Valid
}

/**
 * @brief Validates a zone number
 * @param zoneId The zone ID (to exclude from duplicate check)
 * @param number The number to validate
 * @return Empty string if valid, error message otherwise
 */
QString EditorController::validateZoneNumber(const QString& zoneId, int number)
{
    // Check range
    if (number < 1) {
        return PhosphorI18n::tr("Zone number must be at least 1");
    }
    if (number > 99) {
        return PhosphorI18n::tr("Zone number cannot exceed 99");
    }

    // Check for duplicate numbers
    if (!m_zoneManager) {
        return QString(); // Can't check duplicates without manager
    }

    QVariantList zones = m_zoneManager->zones();
    for (const QVariant& zoneVar : zones) {
        QVariantMap zone = zoneVar.toMap();
        QString otherZoneId = zone[::PhosphorZones::ZoneJsonKeys::Id].toString();

        // Skip the zone being updated
        if (otherZoneId == zoneId) {
            continue;
        }

        int otherNumber = zone[::PhosphorZones::ZoneJsonKeys::ZoneNumber].toInt();
        if (otherNumber == number) {
            return PhosphorI18n::tr("Zone number %1 is already in use").arg(number);
        }
    }

    return QString(); // Valid
}

void EditorController::setDefaultZoneColors(const QString& highlightColor, const QString& inactiveColor,
                                            const QString& borderColor)
{
    // Store defaults for use in template application
    m_defaultHighlightColor = highlightColor;
    m_defaultInactiveColor = inactiveColor;
    m_defaultBorderColor = borderColor;

    // Set in ZoneManager for new zone creation
    if (m_zoneManager) {
        m_zoneManager->setDefaultColors(highlightColor, inactiveColor, borderColor);
    }
}

void EditorController::loadEditorSettings()
{
    // Ensure INI→JSON migration has run (the daemon does this too, but the
    // editor may start before the daemon on first upgrade). main() set this
    // process to leave an unparseable config.json in place, so a broken file
    // stays where the backend's write refusal protects it.
    PlasmaZones::ConfigMigration::ensureJsonConfig();

    // Arm the config file watcher after migration and before the initial read.
    // External edits made during startup then trigger a live reload instead of
    // slipping through a watch-after-read gap.
    if (m_configWatcher) {
        m_configWatcher->setPaths({ConfigDefaults::configFilePath()});
    }

    auto backend = PlasmaZones::createDefaultConfigBackend();

    // Seed global gap and overlay settings from config.json immediately so the
    // editor renders with real values before IPC connects (or when offline).
    // Once IPC connects, onIpcReady() refreshes them asynchronously via
    // settings.get() to reflect live in-memory overrides.
    loadGlobalGapOverlaySettingsFromBackend(*backend);

    // An unreadable config.json reads as all defaults, which is also what the
    // members start at, so the reads below still give the editor a usable
    // state. The backend refuses to write it until it is repaired, and the
    // warning it logged names the file.

    // Load label font settings from global Snapping.Zones.Labels config (read-only in editor).
    // Through a Store over the same backend, as EditorOwnedConfig::read does,
    // so every key gets the schema's default when absent and the schema's
    // validator when present: a hand-edited config.json would otherwise reach
    // the editor's preview unbounded while the daemon renders it bounded.
    {
        const PhosphorConfig::Store store(backend.get(), PlasmaZones::cachedSettingsSchema());
        const QString labels = ConfigDefaults::snappingZonesLabelsGroup();
        m_labelFontFamily = store.read<QString>(labels, ConfigDefaults::fontFamilyKey());
        m_labelFontSizeScale = store.read<double>(labels, ConfigDefaults::fontSizeScaleKey());
        m_labelFontWeight = store.read<int>(labels, ConfigDefaults::fontWeightKey());
        m_labelFontItalic = store.read<bool>(labels, ConfigDefaults::fontItalicKey());
        m_labelFontUnderline = store.read<bool>(labels, ConfigDefaults::fontUnderlineKey());
        m_labelFontStrikeout = store.read<bool>(labels, ConfigDefaults::fontStrikeoutKey());
    }

    applyEditorOwnedSettings(*backend);

    // Strip axis is read-only because the editor never writes scrolling
    // settings. reloadLiveConfig() connects to m_configWatcher and the
    // daemon's settingsChanged signal. Axis edits from the settings app reach
    // the preview without a restart.
    refreshScrollingStripAxisSnapshot(*backend);
}

void EditorController::applyEditorOwnedSettings(PhosphorConfig::IBackend& backend)
{
    static_assert(DefaultBackgroundOpacity == ConfigDefaults::editorBackgroundOpacity(),
                  "EditorController::m_backgroundOpacity starts at a literal to keep configdefaults.h out of "
                  "EditorController.h; that literal has to stay the configured default.");

    QStringList invalidShortcuts;
    const EditorOwnedConfig config = EditorOwnedConfig::read(backend, &invalidShortcuts);
    // Warn once per broken entry, not on every live reload, and again only if
    // it is repaired and then broken anew.
    for (const QString& key : std::as_const(invalidShortcuts)) {
        if (!m_warnedInvalidShortcuts.contains(key)) {
            qCWarning(lcEditor) << "Invalid editor shortcut" << key << "in" << ConfigDefaults::configFilePath()
                                << "- using the default";
        }
    }
    m_warnedInvalidShortcuts = invalidShortcuts;

    // A key edited here and not yet written keeps the local value: the file
    // still holds the older one, and adopting it would undo the edit before
    // its write lands. Every other key follows the file, so a settings-app
    // change to them is picked up even while one of ours is pending.
    using Key = EditorOwnedConfig::Key;
    const auto adopt = [this](Key key) {
        return !m_editorKeysEdited.testFlag(key);
    };
    // The service setters gate their own signals on a change.
    if (adopt(Key::GridSnapping)) {
        m_snappingService->setGridSnappingEnabled(config.gridSnappingEnabled);
    }
    if (adopt(Key::EdgeSnapping)) {
        m_snappingService->setEdgeSnappingEnabled(config.edgeSnappingEnabled);
    }
    if (adopt(Key::SnapIntervalX)) {
        m_snappingService->setSnapIntervalX(config.snapIntervalX);
    }
    if (adopt(Key::SnapIntervalY)) {
        m_snappingService->setSnapIntervalY(config.snapIntervalY);
    }
    // The rest are plain members announced here, only on a change.
    const auto adoptMember = [&adopt](Key key, auto& member, const auto& value, auto emitChanged) {
        if (adopt(key) && member != value) {
            member = value;
            emitChanged();
        }
    };
    adoptMember(Key::SnapOverrideModifier, m_snapOverrideModifier, config.snapOverrideModifier, [this]() {
        Q_EMIT snapOverrideModifierChanged();
    });
    adoptMember(Key::DuplicateShortcut, m_editorDuplicateShortcut, config.duplicateShortcut, [this]() {
        Q_EMIT editorDuplicateShortcutChanged();
    });
    adoptMember(Key::SplitHorizontalShortcut, m_editorSplitHorizontalShortcut, config.splitHorizontalShortcut,
                [this]() {
                    Q_EMIT editorSplitHorizontalShortcutChanged();
                });
    adoptMember(Key::SplitVerticalShortcut, m_editorSplitVerticalShortcut, config.splitVerticalShortcut, [this]() {
        Q_EMIT editorSplitVerticalShortcutChanged();
    });
    adoptMember(Key::FillShortcut, m_editorFillShortcut, config.fillShortcut, [this]() {
        Q_EMIT editorFillShortcutChanged();
    });
    adoptMember(Key::FillOnDropEnabled, m_fillOnDropEnabled, config.fillOnDropEnabled, [this]() {
        Q_EMIT fillOnDropEnabledChanged();
    });
    adoptMember(Key::FillOnDropModifier, m_fillOnDropModifier, config.fillOnDropModifier, [this]() {
        Q_EMIT fillOnDropModifierChanged();
    });
    // The schema already clamped it, so this compares like for like.
    if (adopt(Key::BackgroundOpacity) && !qFuzzyCompare(1.0 + m_backgroundOpacity, 1.0 + config.backgroundOpacity)) {
        m_backgroundOpacity = config.backgroundOpacity;
        Q_EMIT backgroundOpacityChanged();
    }
}

void EditorController::refreshScrollingStripAxisSnapshot(PhosphorConfig::IBackend& backend)
{
    // Both the global value and every per-screen override are snapshotted,
    // because the target screen changes without a settings reload and
    // templatePreviewVertical() has to answer for whichever screen is current.
    static_assert(ConfigDefaults::scrollingStripAxisAuto() == 0,
                  "EditorController::m_scrollingStripAxis defaults to the literal 0 to keep configdefaults.h out "
                  "of EditorController.h; that literal has to stay Auto.");

    auto scrolling = backend.group(ConfigDefaults::scrollingGroup());
    const int axis = scrolling->readInt(ConfigDefaults::stripAxisKey(), ConfigDefaults::scrollingStripAxis());
    bool axisChanged = false;
    if (m_scrollingStripAxis != axis) {
        m_scrollingStripAxis = axis;
        axisChanged = true;
    }

    // Per-screen groups are "<prefix><screen id or name>"; only the ones
    // that actually carry the key are recorded, so an absent screen falls
    // through to the global value rather than to a stale default.
    const QString prefix = ConfigDefaults::scrollingScreenGroupPrefix();
    QHash<QString, int> perScreen;
    const QStringList groups = backend.groupList();
    for (const QString& groupName : groups) {
        if (!groupName.startsWith(prefix))
            continue;
        const QString screenKey = groupName.mid(prefix.size());
        if (screenKey.isEmpty())
            continue;
        auto screenGroup = backend.group(groupName);
        if (!screenGroup->hasKey(ConfigDefaults::stripAxisKey()))
            continue;
        perScreen.insert(screenKey,
                         screenGroup->readInt(ConfigDefaults::stripAxisKey(), ConfigDefaults::scrollingStripAxis()));
    }
    if (m_perScreenStripAxis != perScreen) {
        m_perScreenStripAxis = perScreen;
        axisChanged = true;
    }

    // Through the refresh, not a bare emit: a config-input change does not
    // have to change the ANSWER (a per-screen override for some other
    // monitor, an Auto value that resolves the same way), and the property
    // must only announce a real flip.
    if (axisChanged)
        refreshTemplatePreviewVertical();
}

void EditorController::reloadLiveConfig()
{
    // The debounced live-config reload arm: re-read from a fresh backend and
    // let each snapshot's own change gates decide whether anything is announced.
    auto backend = PlasmaZones::createDefaultConfigBackend();
    // A file broken mid-session reads as all defaults. Adopting that would
    // reset every editor setting and the strip axis for what is only a bad
    // edit, so keep the current state until the file reads cleanly again.
    if (backend->loadFailed()) {
        return;
    }
    refreshScrollingStripAxisSnapshot(*backend);
    if (!m_ipcClient || !m_ipcClient->isConnected()) {
        loadGlobalGapOverlaySettingsFromBackend(*backend);
    } else {
        refreshGlobalGapOverlaySettings();
    }
    // The Editor.* groups too, so a change made on the settings app's Editor
    // page while the editor is open shows up here. applyEditorOwnedSettings
    // keeps any key edited here and not yet written, and the write that
    // follows carries only those keys, so the editor never writes back a key
    // the settings app changed. The same key changed on both sides goes to
    // whichever write lands last. The Save of the settings app writes only
    // its own changes over the file, so it keeps a key that the editor wrote.
    applyEditorOwnedSettings(*backend);

    // A Refused or abandoned write leaves its keys edited with nothing to
    // retry it. A reload that reads the file cleanly is the moment it can
    // land again, so restart the write from here rather than leave it for
    // whenever the user next changes something.
    if (m_editorKeysEdited && !m_editorSettingsSaveTimer.isActive()) {
        m_editorSettingsWriteFailures = 0;
        m_editorSettingsSaveTimer.start(EditorSettingsSaveDebounceMs);
    }
}

void EditorController::refreshTemplatePreviewVertical()
{
    // The ONE writer of the NOTIFY comparand: the getter is a pure read, so a
    // binding evaluating between an input change and this refresh cannot
    // consume the flip and suppress the emit for every other consumer.
    const bool vertical = resolveTemplatePreviewVertical();
    if (m_templatePreviewVertical != vertical) {
        m_templatePreviewVertical = vertical;
        Q_EMIT templatePreviewVerticalChanged();
    }
}

bool EditorController::templatePreviewVertical() const
{
    return resolveTemplatePreviewVertical();
}

bool EditorController::resolveTemplatePreviewVertical() const
{
    // Per-screen override first, then the global setting, then the Auto rule
    // against the target screen's size — the settings ladder the engine walks
    // (a SetScrollStripAxis rule can still outrank all three on the live
    // strip; the editor has no rule-resolution seam, and the settings app's
    // preview shares that documented limit).
    //
    // The screen key is matched against EVERY config spelling of the target:
    // ScreenIdentity::variantsFor answers the id and its connector-name
    // alternate (input first), which are the two forms per-screen groups are
    // stored under. The old fallback matched screenDisplayName, a decorated
    // human label ("DP-2 — Vendor Model") that is never a stored key on a
    // monitor with EDID metadata.
    int configured = m_scrollingStripAxis;
    const QStringList spellings = PhosphorScreens::ScreenIdentity::variantsFor(m_targetScreen);
    for (const QString& spelling : spellings) {
        const auto it = m_perScreenStripAxis.constFind(spelling);
        if (it != m_perScreenStripAxis.constEnd()) {
            configured = it.value();
            break;
        }
    }

    // Auto (and any out-of-range value a hand-edited config could carry) falls
    // through to the size rule.
    if (configured == ConfigDefaults::scrollingStripAxisVertical()) {
        return true;
    }
    if (configured != ConfigDefaults::scrollingStripAxisHorizontal()) {
        const QSize size = targetScreenSize();
        return PhosphorProtocol::autoScrollAxisFor(size.width(), size.height())
            == PhosphorProtocol::ScrollAxis::Vertical;
    }
    return false;
}

void EditorController::saveEditorSettings(EditorOwnedConfig::Keys changed)
{
    // Queue the write instead of flushing immediately. QML property setters
    // fire on every slider drag step (grid intervals and background opacity).
    // Immediate writes would rewrite and fsync config.json on every drag tick.
    // Restarting the timer collapses each drag into one write after the value
    // settles.
    m_editorKeysEdited |= changed;
    m_editorSettingsWriteFailures = 0;
    m_editorSettingsSaveTimer.start(EditorSettingsSaveDebounceMs);
}

void EditorController::flushEditorSettings()
{
    switch (writeEditorSettingsToDisk()) {
    case EditorSettingsWrite::Nothing:
        return;
    case EditorSettingsWrite::Refused:
        // Not transient: the file stays unreadable until someone repairs it,
        // so retrying on a timer would only repeat the backend's warning. The
        // edits stay queued, and the next change, the next live reload that
        // reads the file cleanly, or closing the editor tries again.
        return;
    case EditorSettingsWrite::Failed:
        // Possibly transient (a full disk, a rename race), so retry a few
        // times with a growing delay. After that the edits stay queued for
        // the next change, the next live reload, or closing the editor,
        // rather than looping on a disk that keeps failing.
        if (++m_editorSettingsWriteFailures <= MaxEditorSettingsWriteRetries) {
            m_editorSettingsSaveTimer.start(EditorSettingsSaveDebounceMs << m_editorSettingsWriteFailures);
        } else {
            qCWarning(lcEditor) << "Giving up retrying the editor settings write; the changes are kept and the next "
                                   "change, settings reload or closing the editor tries again";
        }
        return;
    case EditorSettingsWrite::Written:
        break;
    }
    m_editorSettingsWriteFailures = 0;
}

EditorOwnedConfig EditorController::currentEditorOwnedConfig() const
{
    EditorOwnedConfig c;
    c.gridSnappingEnabled = m_snappingService->gridSnappingEnabled();
    c.edgeSnappingEnabled = m_snappingService->edgeSnappingEnabled();
    c.snapIntervalX = m_snappingService->snapIntervalX();
    c.snapIntervalY = m_snappingService->snapIntervalY();
    c.snapOverrideModifier = m_snapOverrideModifier;
    c.duplicateShortcut = m_editorDuplicateShortcut;
    c.splitHorizontalShortcut = m_editorSplitHorizontalShortcut;
    c.splitVerticalShortcut = m_editorSplitVerticalShortcut;
    c.fillShortcut = m_editorFillShortcut;
    c.fillOnDropEnabled = m_fillOnDropEnabled;
    c.fillOnDropModifier = m_fillOnDropModifier;
    c.backgroundOpacity = m_backgroundOpacity;
    return c;
}

EditorController::EditorSettingsWrite EditorController::writeEditorSettingsToDisk()
{
    if (!m_editorKeysEdited) {
        // Nothing edited here, so nothing to write and nothing for the daemon
        // to reparse.
        return EditorSettingsWrite::Nothing;
    }

    // Write in process through a fresh locked backend. The daemon picks up
    // config.json via its file watcher without an IPC reload call. Writing
    // only the edited keys onto disk keeps settings-app edits to other
    // Editor.* keys intact.
    auto backend = PlasmaZones::createDefaultConfigBackend();
    if (backend->loadFailed()) {
        // The backend would refuse the commit anyway. Saying so here keeps the
        // refusal from reading as a transient failure worth retrying. The
        // backend's own warning named the file; this one says what waits.
        qCWarning(lcEditor) << "Editor settings not written: the config file cannot be read. The change is kept "
                               "until the file reads cleanly or the editor closes";
        return EditorSettingsWrite::Refused;
    }

    currentEditorOwnedConfig().write(*backend, m_editorKeysEdited);

    if (!backend->commit()) {
        // Drop the pending write from the backend before it goes out of scope:
        // its destructor would otherwise retry the flush.
        backend->reparseConfiguration();
        qCWarning(lcEditor) << "Failed to write editor settings to" << ConfigDefaults::configFilePath();
        return EditorSettingsWrite::Failed;
    }
    m_editorKeysEdited = {};
    return EditorSettingsWrite::Written;
}

} // namespace PlasmaZones
