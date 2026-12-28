// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "common/engineruntimenamespace.h"

#include "plasmazones_export.h"
#include "version.h"

#include <QLatin1String>
#include <QObject>
#include <QString>
#include <QStringList>

namespace PhosphorEngineRuntime {
class Settings;
class SettingsService;
} // namespace PhosphorEngineRuntime

namespace PlasmaZones {

/**
 * @brief PlasmaZones' id as a host of the placement API.
 *
 * plasmazonesd records itself under this id at start
 * (@c PhosphorConfig::HostDirectory::writeRecord in daemon/main.cpp), and the
 * descriptor the package installs, data/placement-hosts/plasmazones.json,
 * carries the same string as its @c Id. They have to agree:
 * @c PhosphorConfig::HostDirectory::resolve ignores a record that names a host
 * with no descriptor. tests/data/test_placement_host_descriptor.cpp reads
 * the shipped descriptor and compares it with this constant.
 */
inline constexpr QLatin1String PlacementHostId{"plasmazones"};

/// PlasmaZones' own writable config directory (`<XDG_CONFIG_HOME>/phosphor-works/plasmazones`),
/// independent of the host process's PhosphorPaths::appDirectoryName().
PLASMAZONES_EXPORT QString plasmaZonesConfigDir();

/// PlasmaZones' own config.json path (`<plasmaZonesConfigDir>/config.json`),
/// independent of the host process's PhosphorPaths::appDirectoryName().
PLASMAZONES_EXPORT QString plasmaZonesConfigFilePath();

/// Register PlasmaZones' engine runtime extensions without modifying the host
/// process's PhosphorPaths::appDirectoryName(): the surface and overlay pack
/// data subdirectories, decoration surfaces, HostSettingsExtension,
/// ConfigMigrationHost, and rule vocabulary. Used by control modules running
/// inside a neutral host process (such as Facet).
PLASMAZONES_EXPORT void initPlasmaZonesEngineEnvironment();

/// Ready this process as a PlasmaZones host: its app directory name, the surface
/// packs' data subdirectory, the decoration surfaces of the engine, the settings PlasmaZones adds to the engine's
/// (HostSettings, installed as the HostSettingsExtension), the config migration (ConfigMigrationHost) and the rule
/// vocabulary. Call at the top of main(), before anything reads a path or builds a Settings: a store built without the
/// extension deletes PlasmaZones' own keys as undeclared on its next save.
PLASMAZONES_EXPORT void initPlasmaZonesHost();

/**
 * @brief The settings PlasmaZones adds to the engine's: its choices about KWin
 *
 * They live in the engine's config file beside the keys the engine reads,
 * declared through the host settings extension:
 *  - In the engine's Workspaces.Behavior group, the consent for PlasmaZones to
 *    turn KWin's per-output virtual desktops on (the PerOutputVirtualDesktops
 *    kwinrc key). It is a one-shot latch that the daemon clears once it has
 *    used it, and it is machine-scoped. The group also holds the takeover of
 *    KWin's stock desktop-switch shortcuts while dynamic workspaces run.
 *  - In PlasmaZones' own Rendering group, the GPU plasmazonesd draws its
 *    overlays on (machine-scoped). It is read before QGuiApplication exists
 *    (readRenderingConfigFromDisk), so a change takes effect on the daemon's
 *    next start. The daemon always draws through Vulkan.
 *  - In the engine's Animations group, when the KWin effect plays the
 *    Focused animation and on which part of the window. It plays on every
 *    focus change, only when a window comes to the front over one that
 *    covered it, or only on the part that was covered. The effect reads it
 *    through the daemon's settings registry and follows a change live.
 *
 * Each is a Q_PROPERTY for the settings app's QML, and announces a change
 * however it came about: a setter, a reload, a discard or a reset.
 */
class PLASMAZONES_EXPORT HostSettings : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool workspacesManageKWinPerOutput READ workspacesManageKWinPerOutput WRITE
                   setWorkspacesManageKWinPerOutput NOTIFY workspacesManageKWinPerOutputChanged)
    Q_PROPERTY(bool workspacesRebindKWinShortcuts READ workspacesRebindKWinShortcuts WRITE
                   setWorkspacesRebindKWinShortcuts NOTIFY workspacesRebindKWinShortcutsChanged)
    Q_PROPERTY(QString gpuDevice READ gpuDevice WRITE setGpuDevice NOTIFY gpuDeviceChanged)
    Q_PROPERTY(QString animationFocusedMode READ animationFocusedMode WRITE setAnimationFocusedMode NOTIFY
                   animationFocusedModeChanged)

public:
    /// @param settings The engine settings that store these keys. Not owned;
    ///        outlives this object.
    explicit HostSettings(Settings* settings, QObject* parent = nullptr);

    /// Serve these settings through @p service's registry, for getSetting,
    /// setSetting and the schema calls, under the names bus clients such as
    /// the KWin effect ask for. The service is rebuilt on every
    /// EngineRuntime::init(), so plasmazonesd calls this with each one. This
    /// object must outlive every call made through @p service's registry.
    void registerWith(SettingsService* service);

    bool workspacesManageKWinPerOutput() const;
    void setWorkspacesManageKWinPerOutput(bool consented);
    bool workspacesRebindKWinShortcuts() const;
    void setWorkspacesRebindKWinShortcuts(bool takeOver);
    /// "auto" or a "vendor:device" hex PCI pair; the schema coerces anything
    /// else to "auto".
    QString gpuDevice() const;
    void setGpuDevice(const QString& gpu);
    /// When the KWin effect plays the Focused animation, and on which part of
    /// the window. One of focusedModeOptions(). The schema coerces anything
    /// else to the default.
    QString animationFocusedMode() const;
    void setAnimationFocusedMode(const QString& mode);

    /// The keys, in ConfigDefaults::workspacesBehaviorGroup().
    static QString manageKWinPerOutputKey();
    static QString rebindKWinDesktopShortcutsKey();
    /// Off: the kwinrc key is never written without the user accepting the
    /// inline confirmation on the Workspaces settings page.
    static constexpr bool defaultManageKWinPerOutput()
    {
        return false;
    }
    /// On: KWin's stock chords walk the global desktop pool and would trip
    /// owner-wins snap-back on nearly every press, and the default focus
    /// shortcuts reuse Meta+Ctrl+Up/Down.
    static constexpr bool defaultRebindKWinDesktopShortcuts()
    {
        return true;
    }
    /// PlasmaZones' Rendering group and its key.
    static QString renderingGroup();
    static QString gpuKey();
    /// The key, in ConfigDefaults::animationsGroup().
    static QString focusedModeKey();

    /// "always": the Focused animation plays on every focus change, as it did
    /// before the setting existed.
    static QString defaultFocusedMode();
    /// The legal Focused modes, in the order pickers offer them:
    ///  - "always": every focus change, the whole window.
    ///  - "covered": only a raise over a window that covered part of this
    ///    one, the whole window.
    ///  - "revealed": only such a raise, and only on the part that was covered,
    ///    fading out past the edges of the windows that covered it.
    /// The words for them are SettingsValueLabels'.
    static const QStringList& focusedModeOptions();
    static QString normalizeFocusedMode(const QString& raw);
    /// "auto": the driver picks the GPU.
    static QString defaultGpuDevice();
    /// "auto" or a well-formed lowercase "vendor:device" hex pair; anything
    /// else, hand-edited garbage included, is "auto", so startup never acts on
    /// a string DRI_PRIME or the Vulkan matcher cannot parse.
    static QString normalizeGpuDevice(const QString& raw);

    /// The Rendering group read straight from config.json, without a config
    /// backend or a QCoreApplication: plasmazonesd pins its GPU before
    /// QGuiApplication exists. An absent, unreadable or unparseable file, or
    /// a missing key (the stored form of the default), gives the default; the
    /// legacy INI is migration input only and is never read. The GPU pin is
    /// in no migration and can be read before it.
    struct RenderingBootConfig
    {
        QString gpuDevice;
    };
    static RenderingBootConfig readRenderingConfigFromDisk();

Q_SIGNALS:
    void workspacesManageKWinPerOutputChanged();
    void workspacesRebindKWinShortcutsChanged();
    void gpuDeviceChanged();
    void animationFocusedModeChanged();

private:
    Settings* m_settings;
};

} // namespace PlasmaZones
