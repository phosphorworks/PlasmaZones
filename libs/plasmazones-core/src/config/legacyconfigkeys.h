// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// The frozen key and group names of PlasmaZones' older config shapes, which
// only the config migration (configmigration*.cpp) reads.

#include <PhosphorEngineRuntime/ConfigKeyMacro.h>

#include <QLatin1String>
#include <QString>

namespace PlasmaZones {

// The v1/v2/v3/v4 on-disk shapes plus the v8 overlay-lift marker. Each name
// is frozen at the spelling that a config of that version held on disk, so a
// rename of a live ConfigKeys accessor cannot retarget a migration step.
// Settings::purgeStaleKeys of the engine runtime keeps the `_v4*` stash keys
// and the v8 marker because their names start with an underscore.

struct LegacyConfigKeys
{
    // Some v1 names are identical to their v2 counterparts (marked "= v2")
    // because the group name didn't change — only the keys inside were
    // restructured. They exist as separate accessors so migration code
    // reads unambiguously as "reading from v1 source" vs "writing to v2
    // destination".
    // Not a v1 spelling: the v8 overlay-shader lift's record of which layout
    // ids it has already merged from the layout-settings sidecar, so it
    // merges each at most once (see relocateOverlayShaderAssignments). It
    // lives in Legacy rather than beside the live keys because nothing but
    // that migration reads or writes it, and it is deliberately NOT schema-
    // declared. The leading underscore and the config-ROOT placement match
    // the _v4* stashes below and are what keep purgeStaleKeys from deleting
    // it: its first pass strips undeclared scalars inside declared groups,
    // and Overlays is a declared group.
    P_CONFIG_KEY(v8SidecarLiftedKey, "_v8SidecarLifted")

    P_CONFIG_GROUP(v1ActivationGroup, "Activation")
    P_CONFIG_GROUP(v1DisplayGroup, "Display")
    P_CONFIG_GROUP(v1AppearanceGroup, "Appearance")
    P_CONFIG_GROUP(v1ZonesGroup, "Zones")
    P_CONFIG_GROUP(v1BehaviorGroup, "Behavior")
    P_CONFIG_GROUP(v1ExclusionsGroup, "Exclusions") // = v2 exclusionsGroup
    P_CONFIG_GROUP(v1ZoneSelectorGroup, "ZoneSelector")
    P_CONFIG_GROUP(v1AutotilingGroup, "Autotiling")
    P_CONFIG_GROUP(v1AutotileShortcutsGroup, "AutotileShortcuts")
    P_CONFIG_GROUP(v1AnimationsGroup, "Animations") // = v2 animationsGroup
    // v1 animation per-field keys: migrateV1ToV2 (configmigration_v2.cpp)
    // packs these into the v2 `Profile` JSON blob.
    // The accessors exist solely so migration code is unambiguous about
    // "reading legacy field" vs "reading new blob"; production reads after
    // migration go through `Profile::JsonField*` constants.
    P_CONFIG_KEY(v1AnimationsEnabledKey, "AnimationsEnabled")
    P_CONFIG_KEY(v1AnimationDurationKey, "AnimationDuration")
    P_CONFIG_KEY(v1AnimationEasingCurveKey, "AnimationEasingCurve")
    P_CONFIG_KEY(v1AnimationMinDistanceKey, "AnimationMinDistance")
    P_CONFIG_KEY(v1AnimationSequenceModeKey, "AnimationSequenceMode")
    P_CONFIG_KEY(v1AnimationStaggerIntervalKey, "AnimationStaggerInterval")
    /// v1 INI key for the rendering backend selection — both the v1→v2 migration
    /// step and the v1 INI dispatcher consume this through one accessor so a
    /// future rename of the literal can't drift one site behind the other.
    P_CONFIG_KEY(v1RenderingBackendKey, "RenderingBackend")
    P_CONFIG_GROUP(v1GlobalShortcutsGroup, "GlobalShortcuts")
    P_CONFIG_GROUP(v1EditorGroup, "Editor") // = v2 editorGroup
    P_CONFIG_GROUP(v1OrderingGroup, "Ordering") // = v2 orderingGroup
    P_CONFIG_GROUP(v1RenderingGroup, "Rendering") // the host's Rendering group (HostSettings)
    P_CONFIG_GROUP(v1ShadersGroup, "Shaders") // = v2 shadersGroup
    // v1 WindowTracking group — only read in the v1→v2 step where it's
    // moved out to session.json. The live runtime accessor
    // `ConfigKeys::windowTrackingGroup()` happens to return the same
    // "WindowTracking" string today, but a future rename of the live
    // accessor must not silently retarget this read at a path no v1
    // INI ever held — that would drop user session state.
    P_CONFIG_GROUP(v1WindowTrackingGroup, "WindowTracking")

    // v2 legacy keys — used ONLY by migrateV2ToV3.
    // The v2 group itself (Snapping.Behavior.Display) lives on past v3 — it
    // still holds ShowOnAllMonitors and FilterByAspectRatio. Only the three
    // disabled-* keys move out, so we name the keys with a v2 prefix.
    // The migration uses the frozen `v2SnappingBehaviorDisplayGroup` group
    // accessor to descend the JSON tree — a future rename of the LIVE
    // `snappingBehaviorDisplayGroup()` accessor must NOT silently retarget
    // the v2→v3 step to a path no v2 config ever had on disk (the same
    // freeze-policy hazard the v3→v4 step avoids by using `v3DisplayGroup`).
    P_CONFIG_GROUP(v2SnappingBehaviorDisplayGroup, "Snapping.Behavior.Display")
    P_CONFIG_KEY(v2DisabledMonitorsKey, "DisabledMonitors")
    P_CONFIG_KEY(v2DisabledDesktopsKey, "DisabledDesktops")
    P_CONFIG_KEY(v2DisabledActivitiesKey, "DisabledActivities")

    // v2 destination group names — used as both v1→v2 destinations
    // (in `migrateV1ToV2`) and v2 source coordinates. The frozen
    // accessors mirror the v3→v4 step's `v3DisplayGroup` pattern
    // and ensure a future rename of the matching live
    // `snappingGroup()` / `tilingGroup()` / etc. accessor does not
    // silently retarget the migration to a path no v2 config ever
    // had on disk.
    P_CONFIG_GROUP(v2SnappingGroup, "Snapping")
    P_CONFIG_GROUP(v2TilingGroup, "Tiling")
    P_CONFIG_GROUP(v2PerformanceGroup, "Performance")
    P_CONFIG_GROUP(v2ExclusionsGroup, "Exclusions")
    P_CONFIG_GROUP(v2RenderingGroup, "Rendering")
    P_CONFIG_GROUP(v2ShadersGroup, "Shaders")
    P_CONFIG_GROUP(v2ShortcutsGroup, "Shortcuts")
    P_CONFIG_GROUP(v2EditorGroup, "Editor")
    P_CONFIG_GROUP(v2OrderingGroup, "Ordering")
    // v2 Animations destination — group plus the two leaf keys migrateV1ToV2
    // writes ("Enabled" bool and the stringified "Profile" blob). Frozen at
    // their v2 literals for the same reason as the sibling groups above: a
    // future rename of the live `animationsGroup()` / `enabledKey()` /
    // `animationProfileKey()` accessors must not silently retarget the
    // v1→v2 step to a path no v2 config ever had on disk.
    P_CONFIG_GROUP(v2AnimationsGroup, "Animations")
    P_CONFIG_KEY(v2AnimationsEnabledKey, "Enabled")
    P_CONFIG_KEY(v2AnimationProfileKey, "Profile")
    // Parameterized v2 destinations: v1→v2 renames v1's
    // `QuickLayout%1Shortcut` to v2's `QuickLayout%1` and preserves
    // v1's `SnapToZone%1` verbatim. Frozen accessors pin the v2
    // wire-format names so a future rename of the matching live
    // pattern accessors stays isolated from migration.
    P_CONFIG_KEY(v1QuickLayoutShortcutKeyPattern, "QuickLayout%1Shortcut")
    P_CONFIG_KEY(v2QuickLayoutKeyPattern, "QuickLayout%1")
    P_CONFIG_KEY(v2SnapToZoneKeyPattern, "SnapToZone%1")
    // The hardcoded 9 below is FROZEN at the v1/v2 wire formats, which
    // only ever had nine slots — do NOT retarget these bounds at
    // QuickLayoutSlotCount like the live quick-layout builders in the
    // engine runtime's ConfigKeys.h: if that constant
    // is ever raised, these must keep generating exactly the keys a
    // historical config could hold.
    static QString v1QuickLayoutShortcutKey(int n)
    {
        if (n < 1 || n > 9) {
            qFatal("LegacyConfigKeys::v1QuickLayoutShortcutKey: n out of range: %d", n);
        }
        return v1QuickLayoutShortcutKeyPattern().arg(n);
    }
    static QString v2QuickLayoutKey(int n)
    {
        if (n < 1 || n > 9) {
            qFatal("LegacyConfigKeys::v2QuickLayoutKey: n out of range: %d", n);
        }
        return v2QuickLayoutKeyPattern().arg(n);
    }
    static QString v2SnapToZoneKey(int n)
    {
        if (n < 1 || n > 9) {
            qFatal("LegacyConfigKeys::v2SnapToZoneKey: n out of range: %d", n);
        }
        return v2SnapToZoneKeyPattern().arg(n);
    }

    // v3 legacy keys/groups — used ONLY by migration code.
    //
    // Per-mode disable keys (`v3*DisabledMonitorsKey` etc.) lived in the v3
    // Display group; migrateV2ToV3 wrote them there and migrateV3ToV4 reads
    // and removes them as the values move into rules.json. They no
    // longer exist on disk at runtime (v4+) — Settings::disableEntriesFor /
    // writeDisableEntries route through the rule store instead.
    //
    // Group/prefix accessors (`v3assignmentGroupPrefix`, `v3quickLayoutsGroup`,
    // `v3modeTrackingGroup`) describe the assignments.json layout migrateV1ToV2
    // produced and finalizeV4Conversion drains. Runtime no longer touches
    // these on-disk shapes — LayoutRegistry reads the unified rule store via
    // m_ruleStore->load().
    P_CONFIG_KEY(v3snappingDisabledMonitorsKey, "SnappingDisabledMonitors")
    P_CONFIG_KEY(v3autotileDisabledMonitorsKey, "AutotileDisabledMonitors")
    P_CONFIG_KEY(v3snappingDisabledDesktopsKey, "SnappingDisabledDesktops")
    P_CONFIG_KEY(v3autotileDisabledDesktopsKey, "AutotileDisabledDesktops")
    P_CONFIG_KEY(v3snappingDisabledActivitiesKey, "SnappingDisabledActivities")
    P_CONFIG_KEY(v3autotileDisabledActivitiesKey, "AutotileDisabledActivities")
    P_CONFIG_GROUP(v3assignmentGroupPrefix, "Assignment:")
    P_CONFIG_GROUP(v3quickLayoutsGroup, "QuickLayouts")
    P_CONFIG_GROUP(v3modeTrackingGroup, "ModeTracking")

    // v3 zone-overlay groups — renamed to Snapping.Zones.* by
    // migrateV3ToV4; frozen OLD paths the migration reads from.
    P_CONFIG_GROUP(v3SnappingAppearanceColorsGroup, "Snapping.Appearance.Colors")
    P_CONFIG_GROUP(v3SnappingAppearanceOpacityGroup, "Snapping.Appearance.Opacity")
    P_CONFIG_GROUP(v3SnappingAppearanceBorderGroup, "Snapping.Appearance.Border")
    P_CONFIG_GROUP(v3SnappingAppearanceLabelsGroup, "Snapping.Appearance.Labels")

    // v4 zone-overlay destination paths — frozen NEW paths migrateV3ToV4
    // writes to. Frozen (not the live ConfigDefaults::snappingZones*Group()
    // accessors) so a future rename of those live accessors can't silently
    // retarget this historical migration step to a path no migrated config
    // ever had on disk — same freeze policy as the v2→v3 step's write site.
    P_CONFIG_GROUP(v4SnappingZonesColorsGroup, "Snapping.Zones.Colors")
    P_CONFIG_GROUP(v4SnappingZonesOpacityGroup, "Snapping.Zones.Opacity")
    P_CONFIG_GROUP(v4SnappingZonesBorderGroup, "Snapping.Zones.Border")
    P_CONFIG_GROUP(v4SnappingZonesLabelsGroup, "Snapping.Zones.Labels")

    // v4 legacy keys/groups — used ONLY by migration code.
    //
    // The `Animations.AnimationAppRules` array carried per-window animation
    // overrides up through v4. migrateV3ToV4 stashes that array for
    // finalizeV4Conversion to convert into Rules, then removes the key
    // permanently. The group name `Animations` is unchanged at runtime (it
    // still hosts ShaderProfileTree), but the key accessor is migration-only:
    // it lives here so the migration is the sole remaining reader of the v4
    // wire format — the live ConfigDefaults accessors for the key and its
    // default value have been removed.
    //
    // `v4AnimationsGroup` deliberately duplicates the live `animationsGroup()`
    // accessor's literal ("Animations") rather than aliasing it. The migration
    // reads from the FROZEN v4 on-disk name; a future rename of
    // `animationsGroup()` (v5+ runtime) MUST NOT silently retarget the v4
    // migration to a path that never existed on disk in v4-and-earlier
    // configs. Do not consolidate these two accessors.
    //
    // The same freeze policy applies to every accessor in this `Legacy`
    // struct: each one names an on-disk shape (v1 through v4, plus the v8
    // marker) the runtime no longer touches. The `v3*` group/key accessors below duplicate live
    // ConfigDefaults literals on purpose — the v3→v4 migration must read
    // from the path that existed in v3 configs on disk, even if a future
    // schema bump renames the live accessor. Consolidating Legacy accessors
    // with their live counterparts would silently retarget the migration on
    // the next rename. Do not do it.
    P_CONFIG_GROUP(v4AnimationsGroup, "Animations")
    P_CONFIG_KEY(v4AnimationAppRulesKey, "AnimationAppRules")

    // v4 migration scratch-root keys — set on the root by `migrateV3ToV4`
    // and consumed by `finalizeV4Conversion`. The engine runtime's
    // `Settings::purgeStaleKeys` keeps them across save() cycles when the
    // chain stalls (see the stalled-chain gate in `finalizeV4Conversion`),
    // because their names start with an underscore. Keep that underscore.
    P_CONFIG_KEY(v4DisableStashKey, "_v4DisableStash")
    P_CONFIG_KEY(v4AnimationRulesStashKey, "_v4AnimationRulesStash")
    // Third v4 scratch-root key — set on the root by `migrateV3ToV4` from
    // the legacy `Exclusions.{Applications,WindowClasses}` lists and
    // consumed by `finalizeV4Conversion`, which converts each surviving
    // pattern into an Application-subject `AppId AppIdMatches <pattern>
    // Exclude` Rule. Same purge-protection semantics as the two
    // sibling stash keys above.
    P_CONFIG_KEY(v4ExclusionStashKey, "_v4ExclusionStash")
    // Fourth v4 scratch-root key — set on the root by `migrateV3ToV4`
    // from the legacy `Animations.WindowFiltering.{Applications,WindowClasses}`
    // lists and consumed by `finalizeV4Conversion`, which converts each
    // surviving pattern into a `DesktopFile`/`WindowClass Contains
    // <pattern> → ExcludeAnimations` Rule (preserving the
    // legacy effect-bridge match-field split). Same purge-protection
    // semantics as the three sibling stash keys above.
    P_CONFIG_KEY(v4AnimationExclusionStashKey, "_v4AnimationExclusionStash")

    // v3 frozen group accessor — used ONLY by migrateV3ToV4. Mirrors the
    // live `displayGroup` accessor but is frozen at its v3 literal so a
    // future runtime rename cannot silently retarget the migration to a
    // path no v3 config ever had on disk.
    P_CONFIG_GROUP(v3DisplayGroup, "Display")

    // v3 Exclusions group + comma-joined pattern keys — frozen at their
    // v3 literal for the same reason the disable-list group/keys above
    // are: migrateV3ToV4 reads them from a v3 config on disk, and a
    // future runtime rename of the live `exclusionsGroup` accessor must
    // NOT silently retarget the migration to a path no v3 config ever
    // had on disk. (The per-list `Applications` / `WindowClasses` leaf
    // accessors were retired with the v4 fold — no live accessor exists
    // to drift from now, but the v3 literals stay pinned here.)
    P_CONFIG_GROUP(v3ExclusionsGroup, "Exclusions")
    P_CONFIG_KEY(v3ExcludedApplicationsKey, "Applications")
    P_CONFIG_KEY(v3ExcludedWindowClassesKey, "WindowClasses")
    // The animation exclusion lists live at
    // `Animations.WindowFiltering.{Applications,WindowClasses}` — same
    // leaf keys as the snapping Exclusions group above, just under a
    // different dot-path. The "Animations" segment routes through
    // `v4AnimationsGroup` above; "WindowFiltering" is the bare leaf
    // segment frozen here. The live `animationsWindowFilteringGroup()`
    // accessor returns the FULL dot-path "Animations.WindowFiltering"
    // (not the bare segment), so it can't be reused by the migration
    // which walks the path one segment at a time. Freezing the segment
    // here keeps the migration's read-path symmetric with the other
    // LegacyConfigKeys accessors and gives a future rename a single chokepoint.
    P_CONFIG_KEY(v4WindowFilteringSegment, "WindowFiltering")

    // v3 assignments.json field names — frozen literals from the dead
    // v3 assignments.json schema. finalizeV4Conversion is the sole
    // remaining reader; these are NOT live config keys.
    P_CONFIG_KEY(v3AssignmentMode, "Mode")
    P_CONFIG_KEY(v3AssignmentLayout, "SnappingLayout")
    P_CONFIG_KEY(v3AssignmentAlgorithm, "TilingAlgorithm")

    // v11 style of the displays (0 None, 1 Text, 2 Preview), at
    // `Snapping.Effects`, and the switch that takes its place in v12.
    P_CONFIG_GROUP(v11SnappingGroup, "Snapping")
    P_CONFIG_KEY(v11EffectsSegment, "Effects")
    P_CONFIG_KEY(v11OsdStyleKey, "OsdStyle")
    P_CONFIG_KEY(v12ShowOsdKey, "ShowOsd")
};

} // namespace PlasmaZones

#include <PhosphorEngineRuntime/ConfigKeyMacroUndef.h>
