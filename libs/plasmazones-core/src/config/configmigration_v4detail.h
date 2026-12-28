// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// Shared internals of the v4 conversion, split across three TUs:
//   - migrateV3ToV4 (configmigration_v4.cpp) WRITES the four `_v4*Stash` root
//     keys + the disable-list stash fields;
//   - finalizeV4Conversion (configmigration_v4finalize.cpp) READS them;
//   - the rule-builder helpers (configmigration_v4rules.cpp) are called by the
//     finalizer.
// The stash-key aliases and stash field-name constants live here so a rename
// can't desync the writer and reader. The rule-builder + assignments-file
// helper declarations expose the cross-TU symbols; their definitions live in
// configmigration_v4rules.cpp (builders) and configmigration.cpp (the
// assignments.json lifecycle helpers).

#pragma once

#include "common/engineruntimenamespace.h"
#include "config/legacyconfigkeys.h"

#include <PhosphorEngineRuntime/ConfigKeys.h>

#include <PhosphorRules/Rule.h>

#include <QJsonArray>
#include <QJsonObject>
#include <QLatin1String>
#include <QList>
#include <QString>
#include <QUuid>

namespace PlasmaZones {

// ── Temporary `_v4*Stash` root keys ────────────────────────────────────────
// The temporary root keys migrateV3ToV4 writes and finalizeV4Conversion
// consumes + strips. Not real schema keys — they never survive a completed
// conversion. Aliased to the frozen accessors in `LegacyConfigKeys`. The
// engine runtime's Settings::purgeStaleKeys keeps them across save() cycles
// when the chain stalls, because their names start with an underscore.
inline QString kV4DisableStashKey()
{
    return LegacyConfigKeys::v4DisableStashKey();
}
// Carries the v4 `Animations.AnimationAppRules` array forward to
// finalizeV4Conversion, which converts each legacy entry into a Rule and
// appends it to rules.json. The source key is removed from the
// Animations group in migrateV3ToV4 so the unified rule store becomes the sole
// home for per-window animation overrides.
inline QString kV4AnimationRulesStashKey()
{
    return LegacyConfigKeys::v4AnimationRulesStashKey();
}
// Sibling aliases for the v4 exclusion stashes added when the v3 Exclusions /
// Animations.WindowFiltering lists were folded into Exclude / ExcludeAnimations
// Rules. Same alias-policy as the two above: every stash key reads
// through a short shim in this TU so the call sites stay symmetric.
inline QString kV4ExclusionStashKey()
{
    return LegacyConfigKeys::v4ExclusionStashKey();
}
inline QString kV4AnimationExclusionStashKey()
{
    return LegacyConfigKeys::v4AnimationExclusionStashKey();
}

// Inner field names inside the `_v4DisableStash` object. Shared between the
// writer (migrateV3ToV4) and the reader (finalizeV4Conversion) so a typo or
// rename can't silently drop a disable list on conversion.
//
// Naming note: these are field names inside the v4 stash object, not v4 wire
// keys themselves — the "v3"-shaped data they describe (snapping vs.
// autotile, monitors vs. desktops vs. activities) is what gives the
// constants their names. The stash itself is a v4 artifact that bridges the
// chain step to the finalizer.
constexpr QLatin1StringView kStashSnappingMonitorsField{"snappingMonitors"};
constexpr QLatin1StringView kStashAutotileMonitorsField{"autotileMonitors"};
constexpr QLatin1StringView kStashSnappingDesktopsField{"snappingDesktops"};
constexpr QLatin1StringView kStashAutotileDesktopsField{"autotileDesktops"};
constexpr QLatin1StringView kStashSnappingActivitiesField{"snappingActivities"};
constexpr QLatin1StringView kStashAutotileActivitiesField{"autotileActivities"};

// ── assignments.json / rules.json lifecycle helpers ────────────────────────
// Defined in configmigration.cpp (they sit on the ensureJsonConfig hot path)
// but also called by migrateV1ToV2 (writes the v2 assignments.json artifact)
// and finalizeV4Conversion (reads + retires it).
QString legacyAssignmentsFilePath();
bool prevalidateLegacyAssignmentsFile(const QString& assignmentsPath);
/// Move an assignments.json that cannot be read to assignments.json.corrupt.bak. For an import, which replaces the
/// settings, and for old settings that bring their own assignments: they must neither fail on the file nor write over
/// it. Returns the path of the copy, or an empty one when nothing moved.
QString setAsideBadAssignments();
bool prevalidateRulesFile(const QString& rulesPath);
void retireLegacyAssignmentsFile(const QString& assignmentsPath);
/// A name like @p preferred that no file has yet.
QString uniqueQuarantinePath(const QString& preferred);

// ── Rule-builder helpers ───────────────────────────────────────────────────
// Defined in configmigration_v4rules.cpp; called by finalizeV4Conversion to
// assemble the migrated RuleSet.
void assignBandPrioritiesToZeroRules(QList<PhosphorRules::Rule>& rules);
/// Give each rule of @p added, all with the priority 0, the highest priority
/// of its band that no other rule has, so that it ties none of @p existing.
void assignFreeBandPriorities(QList<PhosphorRules::Rule>& added, const QList<PhosphorRules::Rule>& existing);
void appendAnimationRulesFromStash(QList<PhosphorRules::Rule>& rules, const QJsonArray& stash);
void appendExclusionRulesFromStash(QList<PhosphorRules::Rule>& rules, const QJsonObject& stash);
void appendSteamDefaultRule(QList<PhosphorRules::Rule>& rules);
/// The premade capture-overlay rules (configmigration_v11.cpp), with fixed ids.
QList<PhosphorRules::Rule> captureOverlayDefaultRules();
/// Append each premade capture-overlay rule whose id @p rules does not hold.
void appendCaptureOverlayDefaultRules(QList<PhosphorRules::Rule>& rules);
/// The premade Steam rule's fixed identity. Shared by the seeder above and the
/// repair in configmigration_v4finalize.cpp so both agree on which stored rule
/// is ours.
QUuid steamDefaultRuleId();
/// Stamp the current premade-Steam name / match / action onto @p rule, leaving
/// id, enabled and priority alone. See the definition for the match rationale.
void applySteamDefaultRuleShape(PhosphorRules::Rule& rule);
/// True when @p rule still carries the retired seeded MATCH and ACTION
/// verbatim — the `WindowClass Contains "steam"` + blanket `Exclude` pair that
/// swept up every Steam-launched game. The repair only rewrites rules this
/// returns true for, so an edit to either half is never clobbered. The name is
/// deliberately NOT part of the check: a user who only renamed the rule still
/// has the broken match, so they are repaired (and re-stamped with the current
/// name) rather than left with the bug.
bool isRetiredSteamRuleShape(const PhosphorRules::Rule& rule);
void appendAnimationExclusionRulesFromStash(QList<PhosphorRules::Rule>& rules, const QJsonObject& stash);
/// The retired `appRules` key of a layout file.
struct LayoutAppRules
{
    QString path;
    QJsonValue found; ///< As the conversion read it.
    QJsonValue left; ///< The wrong entries, which stay for the user. Undefined when there are none.
};
/// Convert the `appRules` of each layout file to @p rules, and return where they were. An app that has a rule to snap
/// to a zone in @p existing gets no second one.
QList<LayoutAppRules> appendLayoutAppRulesAsSnapToZone(QList<PhosphorRules::Rule>& rules,
                                                       const QList<PhosphorRules::Rule>& existing,
                                                       const QString& layoutsDir);
/// Remove the converted `appRules` from the layout files. Call it only after
/// rules.json holds the converted rules. An entry that changed since the
/// conversion read it stays for the next start. Returns false when a file
/// cannot be written again.
bool stripLayoutAppRules(const QList<LayoutAppRules>& converted);

} // namespace PlasmaZones
