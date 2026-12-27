// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "config/configmigration.h"
#include "common/engineruntimenamespace.h"
#include "config/legacyconfigkeys.h"

#include <PhosphorEngineRuntime/ConfigKeys.h>
#include "config/configmigration_v4detail.h"
#include "config/configmigrationutil.h"

#include <PhosphorConfig/JsonBackend.h>
#include <PhosphorIdentity/WindowId.h>
#include <PhosphorRules/IdentityKey.h>
#include <PhosphorRules/MatchExpression.h>
#include <PhosphorRules/MatchTypes.h>
#include <PhosphorRules/RuleAction.h>
#include <PhosphorRules/Rule.h>
#include <PhosphorRules/RuleSet.h>
#include <PhosphorEngineRules/ActionParams.h>
#include <PhosphorEngineRules/ActionTypes.h>

#include <algorithm>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLatin1String>
#include <QSaveFile>
#include <QSet>
#include <QUuid>

#include <optional>
#include <string_view>

namespace PlasmaZones {

namespace {

// ─── Animation App Rule → Rule conversion ─────────────────────────────
// Ports the (now-deleted) PhosphorRules::AnimationAppRuleBridge logic
// against the raw stash JSON. The legacy AnimationAppRule type is gone in v4+,
// so the conversion lives here — the migration is its sole remaining caller.

/// Fixed v5-UUID namespace for animation App-Rule identities. Inherited
/// verbatim from the legacy bridge so the migration's output is byte-stable
/// across re-runs (idempotent rule-id derivation).
const QUuid& animationAppRuleNamespaceUuid()
{
    static const QUuid ns(QStringLiteral("{b3f2c1a0-7d4e-5f6a-8b9c-0d1e2f3a4b5c}"));
    return ns;
}

// Legacy AnimationAppRule wire keys. The v3 on-disk format is frozen — the
// runtime accessors are deleted, so these literals are the migration's last
// reader of the shape. File-scope so the validate/build split below can share
// them without re-declaring.
constexpr QLatin1StringView kKeyClassPattern{"classPattern"};
constexpr QLatin1StringView kKeyEventPath{"eventPath"};
constexpr QLatin1StringView kKeyKind{"kind"};
constexpr QLatin1StringView kKeyEffectId{"effectId"};
constexpr QLatin1StringView kKeyShaderParams{"shaderParams"};
constexpr QLatin1StringView kKeyCurve{"curve"};
constexpr QLatin1StringView kKeyDurationMs{"durationMs"};
constexpr QLatin1StringView kKindShader{"shader"};
constexpr QLatin1StringView kKindTiming{"timing"};

/// True if @p source carries the minimum fields a non-discarded legacy
/// AnimationAppRule must have (non-empty classPattern + eventPath, and a
/// recognized `kind`). Mirrors the legacy rule-level loader's
/// drop-on-malformed contract: this is the predicate the caller uses to
/// filter the stash BEFORE assigning priorities, so dropped entries don't
/// leave gaps in the priority sequence the way they would if we filtered
/// in-loop with a pre-computed count.
bool isValidAnimationAppRuleSource(const QJsonObject& source)
{
    const QString classPattern = source.value(kKeyClassPattern).toString();
    const QString eventPath = source.value(kKeyEventPath).toString();
    if (classPattern.isEmpty() || eventPath.isEmpty()) {
        return false;
    }
    const QString kindStr = source.value(kKeyKind).toString();
    return kindStr.compare(kKindShader, Qt::CaseInsensitive) == 0
        || kindStr.compare(kKindTiming, Qt::CaseInsensitive) == 0;
}

/// Build a single Rule from a legacy AnimationAppRule JSON object
/// already known to pass @ref isValidAnimationAppRuleSource. The caller is
/// responsible for validating before calling; this function is total on
/// valid input.
///
/// @param i      zero-based index into the FILTERED (valid-only) source list.
/// @param count  total VALID source entries. Together they give a descending
///               offset that preserves the legacy array's order, applied on
///               top of the Animation band base so the rules sit in a band
///               rather than below every one of them. Never 0, so
///               assignBandPrioritiesToZeroRules leaves them alone.
PhosphorRules::Rule buildAnimationAppRule(const QJsonObject& source, int i, int count)
{
    namespace ActionParam = PhosphorEngineRules::ActionParam;

    const QString classPattern = source.value(kKeyClassPattern).toString();
    const QString eventPath = source.value(kKeyEventPath).toString();
    const QString kindStr = source.value(kKeyKind).toString();
    const bool isShader = kindStr.compare(kKindShader, Qt::CaseInsensitive) == 0;

    PhosphorRules::RuleAction action;
    // A legacy timing entry's curve becomes its own OverrideAnimationCurve
    // action on the same rule: the timing action carries the duration only.
    std::optional<PhosphorRules::RuleAction> curveAction;
    QJsonObject params;
    params.insert(ActionParam::Event, eventPath);
    if (isShader) {
        action.type = QString(PhosphorEngineRules::ActionType::OverrideAnimationShader);
        // effectId is always written — the empty string is the engaged-blocking
        // sentinel ("disable shader for matching windows"), distinct from an
        // unfilled slot ("no rule matched").
        params.insert(ActionParam::EffectId, source.value(kKeyEffectId).toString());
        // shaderParams round-trip note: the legacy bridge funneled the inner
        // params through QVariantMap (JSON → AnimationAppRule → QVariantMap →
        // QJsonObject), which silently lossy-coerces edge-case numeric types.
        // The migration ports the object verbatim instead — strictly more
        // type-faithful, and the only observable difference is for inputs the
        // QVariantMap round-trip would have corrupted anyway. A non-object
        // shaderParams payload (stray array / scalar) drops the inner block
        // and logs a warning, matching the legacy loader's diagnostic.
        const QJsonValue rawParams = source.value(kKeyShaderParams);
        if (rawParams.isObject()) {
            const QJsonObject paramsObj = rawParams.toObject();
            if (!paramsObj.isEmpty()) {
                params.insert(ActionParam::Params, paramsObj);
            }
        } else if (!rawParams.isUndefined() && !rawParams.isNull()) {
            qWarning(
                "ConfigMigration: shaderParams for AnimationAppRule[%d] (classPattern=\"%s\") is not a JSON "
                "object — payload dropped",
                i, qPrintable(classPattern));
        }
    } else {
        action.type = QString(PhosphorEngineRules::ActionType::OverrideAnimationTiming);
        // An empty curve is the "inherit" sentinel and produces no curve
        // action. The timing action is emitted either way, as before: it is
        // the rule's only action when there is no curve, and an
        // engaged-but-empty timing slot still shadows a lower-priority rule's
        // duration for the same event, which is what the legacy entry did.
        const QString curve = source.value(kKeyCurve).toString();
        if (!curve.isEmpty()) {
            PhosphorRules::RuleAction c;
            c.type = QString(PhosphorEngineRules::ActionType::OverrideAnimationCurve);
            c.params.insert(ActionParam::Event, eventPath);
            c.params.insert(ActionParam::Curve, curve);
            curveAction = std::move(c);
        }
        // `durationMs <= 0` is the "inherit per-event default" sentinel —
        // omit the key entirely, mirroring AnimationAppRule::toJson. An
        // explicit `0` or negative value on disk falls into the same bucket
        // as an absent key.
        const int durationMs = source.value(kKeyDurationMs).toInt(0);
        if (durationMs > 0) {
            params.insert(ActionParam::DurationMs, durationMs);
        }
    }
    action.params = params;

    PhosphorRules::Rule rule;
    // Deterministic id from the source identity tuple so repeated migrations
    // yield byte-identical rules — keeps the conversion idempotent under
    // crash-and-retry. The third segment uses the canonical lowercase kind
    // ("shader" / "timing"); hand-edited uppercase input on disk still
    // produces the same id since the kind-string compare above is
    // case-insensitive.
    rule.id = QUuid::createUuidV5(animationAppRuleNamespaceUuid(),
                                  PhosphorRules::Detail::encodeSegment(classPattern)
                                      + PhosphorRules::Detail::encodeSegment(eventPath)
                                      + PhosphorRules::Detail::encodeSegment(isShader ? kKindShader : kKindTiming));
    rule.enabled = true;
    // Seed INSIDE the Animation band (101..199) rather than at 1..N. The
    // descending offset preserves the source order the legacy array carried,
    // but the bare 1..N these used to get sat below every band, so a user
    // upgrading with animation rules found them reading "Priority 3" under
    // rules that start at 100. Bands mirror RuleTemplates (duplicated as
    // literals because that header lives in the settings tree).
    //
    // The clamp keeps a pathological source list from spilling into the
    // Application band at 200. Past 99 entries the LEADING rules tie at 199,
    // the top of the band — the offset is descending, so it is the head of the
    // list that saturates, not the tail. (assignBandPrioritiesToZeroRules
    // saturates the other way, at its band base; these are not the same
    // mechanism.) Tied rules fall back to list order, which only matters if
    // two animation rules target the same window and the same slot, and needs
    // more than 99 legacy entries to reach at all.
    constexpr int kAnimationBandBase = 100;
    constexpr int kBandWidth = 100;
    rule.priority = kAnimationBandBase + qBound(0, count - i, kBandWidth - 1);
    rule.match = PhosphorRules::MatchExpression::makeLeaf(PhosphorRules::Field::WindowClass,
                                                          PhosphorRules::Operator::Contains, classPattern);
    rule.actions.append(action);
    if (curveAction) {
        rule.actions.append(*curveAction);
    }
    return rule;
}

/// Fixed v5-UUID namespace for migrated exclusion-rule identities. Pinned
/// here as the canonical SSoT since the helper layer's
/// `ExclusionRules::detail::namespaceUuid` retired alongside the legacy
/// list-builder. The constant is byte-identical to the one the legacy
/// runtime bridge used (deleted alongside the v4 fold — see git history
/// for `ExclusionListBridge`) so a daemon that bridge-built a rule from
/// the same `(field, op, pattern)` tuple at runtime (pre-v4) produces
/// the same id post-migration. Two consequences of the deterministic
/// derivation:
///   - within a single rebuild, two source patterns that derive the same
///     id collapse via `RuleSet::setRules`' id-dedup (so the snapping
///     fold of identical patterns across both v3 lists yields one rule);
///     cross-RUN idempotency is provided separately by the
///     `rulesAlreadyConverted` existence probe in the finalizer, which
///     refuses to rebuild once rules.json exists, so the rebuild path
///     never runs twice, and
///   - the LEGACY runtime bridge's id (pre-v4 daemons that built the
///     same rule from the same lists at runtime) matches the migration's
///     id, so a v4 store that somehow saw both producers stays consistent.
/// This is NOT a dedup against hand-authored rules: a user authoring an
/// `AppId AppIdMatches firefox → Exclude` rule through the Rules
/// page receives a fresh `QUuid::createUuid()` random id at allocation
/// time (rulecontroller.cpp of phosphor-engine-libs / Rule default-constructed `id`),
/// not the deterministic UUIDv5 the migration derives. The migration's
/// rule and the user's rule will coexist as two distinct entries with
/// semantically-equivalent matches — the store dedups on id, not on
/// match-leaf identity. Acceptable: both rules resolve to Excluded for
/// the same window, so the user-visible behavior is correct, just
/// slightly redundant; the picker shows two entries the user can
/// reconcile manually.
inline const QUuid& exclusionMigrationNamespace()
{
    static const QUuid ns(QStringLiteral("{d5f4e3c2-9b60-7182-0abe-2f3a4b5c6d7e}"));
    return ns;
}

// The migrated exclusion-rule ids below are UUIDv5-derived from the integer
// values of the Field/Operator enumerators (encoded as decimal strings). Those
// integers are therefore a wire format: renumbering any of them silently
// changes every previously-migrated exclusion-rule id and breaks the
// collision-with-self idempotency guarantee — the same failure mode the
// ExcludeAnimations wire-string static_assert below guards against. MatchTypes.h
// already documents "keeping enum values stable across versions"; pin the exact
// values the derivation depends on so a renumber breaks the build instead.
static_assert(static_cast<int>(PhosphorRules::Field::AppId) == 0
                  && static_cast<int>(PhosphorRules::Field::WindowClass) == 1
                  && static_cast<int>(PhosphorRules::Field::DesktopFile) == 2,
              "Field enum values feed migrated exclusion-rule UUIDs — renumbering them silently "
              "changes every migrated rule id. Bump the schema version and write a v4→v5 migration "
              "if a renumber is truly needed.");
static_assert(static_cast<int>(PhosphorRules::Operator::Contains) == 1
                  && static_cast<int>(PhosphorRules::Operator::AppIdMatches) == 5,
              "Operator enum values feed migrated exclusion-rule UUIDs — renumbering them silently "
              "changes every migrated rule id. Bump the schema version and write a v4→v5 migration "
              "if a renumber is truly needed.");

/// Fixed v5-UUID namespace for migrated SnapToZone-rule identities — distinct
/// from the exclusion namespace so the two folds can never collide on id.
inline const QUuid& snapToZoneMigrationNamespace()
{
    static const QUuid ns(QStringLiteral("{6f1c8e44-2a7b-5d93-8e10-4b2c9a7f1d35}"));
    return ns;
}

// Frozen on-disk keys for the legacy per-layout `appRules` array — the dead v3
// zone app-assignment format this fold is the last reader of. Local literals
// (NOT the live `ZoneJsonKeys::` accessors) so a future rename of those live
// keys can never retarget this migration away from what v3 wrote to disk.
constexpr QLatin1StringView kLayoutAppRulesKey{"appRules"};
constexpr QLatin1StringView kLayoutAppRulePattern{"pattern"};
constexpr QLatin1StringView kLayoutAppRuleZoneNumber{"zoneNumber"};
constexpr QLatin1StringView kLayoutAppRuleTargetScreen{"targetScreen"};

} // namespace

/// Drain the v4 animation-rule stash into @p rules. Malformed entries are
/// silently discarded — the legacy runtime loader did the same. The two-pass
/// shape (filter, then build) is the legacy bridge's: the descending offset is
/// computed against the POST-filter size, so dropped entries don't leave gaps
/// in the descending-by-list-order priority sequence (`AnimationAppRuleList::fromJson` filtered first; `toRuleSet`
/// then used the filtered `entries.size()` as count).
/// Give every migrated rule the append helpers left at priority 0 (the Exclude,
/// animation-exclusion, and SnapToZone rules) a sensible band priority, matching what the Settings
/// renormalizer (RuleTemplates / sectionFor) would stamp. The Settings
/// controller only renormalizes on edit, not on load, so without this the
/// migrated rules would all read "Priority 0" and tie on a fresh load. A
/// composite match (one that nests a group) lands in the Advanced band; the
/// simple window-property rules — a bare leaf or a flat conjunction of leaves,
/// which covers the AppId/WindowClass excludes, SnapToZone, and the premade
/// Steam rule — land in Application. One descending offset per band keeps them distinct, mirroring
/// renormalizePriorities. Managed and already-prioritized rules are untouched.
/// Past 100 zero-priority rules in one band the offset floors at the band base
/// (the `qMax(0, ...)` below), so the 100th-onward rules tie there — the same
/// saturation renormalizePriorities has, and harmless because priority does not
/// affect the boolean exclusion / snap slices these rules feed.
void assignBandPrioritiesToZeroRules(QList<PhosphorRules::Rule>& rules)
{
    using PhosphorRules::MatchExpression;
    using PhosphorRules::Rule;
    // Bands mirror RuleTemplates (libs/phosphor-placement-settings/src/rules/ruletemplates.h
    // of phosphor-engine-libs), copied as literals because that header is in the
    // placement settings module, which the core library cannot link.
    constexpr int kApplicationBandBase = 200;
    constexpr int kAdvancedBandBase = 500;
    constexpr int kBandWidth = 100;

    const auto isSimpleConjunction = [](const MatchExpression& m) {
        if (m.isLeaf()) {
            return true;
        }
        if (m.kind() != MatchExpression::Kind::All) {
            return false;
        }
        // An empty All{} is the match-everything catch-all, not a plain
        // per-window rule — file it with the composites so it does not read as
        // an Application-band window rule.
        if (m.children().isEmpty()) {
            return false;
        }
        for (const MatchExpression& child : m.children()) {
            if (!child.isLeaf()) {
                return false;
            }
        }
        return true;
    };

    QHash<int, int> nextOffset; // band base → next available offset
    for (Rule& rule : rules) {
        if (rule.managed || rule.priority != 0) {
            continue;
        }
        const int base = isSimpleConjunction(rule.match) ? kApplicationBandBase : kAdvancedBandBase;
        auto it = nextOffset.find(base);
        if (it == nextOffset.end()) {
            it = nextOffset.insert(base, kBandWidth - 1);
        }
        const int offset = qMax(0, it.value());
        it.value() = offset - 1;
        rule.priority = base + offset;
    }
}

void assignFreeBandPriorities(QList<PhosphorRules::Rule>& added, const QList<PhosphorRules::Rule>& existing)
{
    // The helper gives the top of the band, which names the band.
    assignBandPrioritiesToZeroRules(added);
    constexpr int kBandWidth = 100;
    QSet<int> used;
    for (const PhosphorRules::Rule& rule : existing) {
        used.insert(rule.priority);
    }
    for (PhosphorRules::Rule& rule : added) {
        const int base = rule.priority - rule.priority % kBandWidth;
        int priority = base + kBandWidth - 1;
        while (priority > base && used.contains(priority)) {
            --priority;
        }
        rule.priority = priority;
        used.insert(priority);
    }
}

void appendAnimationRulesFromStash(QList<PhosphorRules::Rule>& rules, const QJsonArray& stash)
{
    QList<QJsonObject> valid;
    valid.reserve(stash.size());
    for (const QJsonValue& entry : stash) {
        if (!entry.isObject()) {
            continue;
        }
        const QJsonObject obj = entry.toObject();
        if (isValidAnimationAppRuleSource(obj)) {
            valid.append(obj);
        }
    }
    const int count = valid.size();
    rules.reserve(rules.size() + count);
    for (int i = 0; i < count; ++i) {
        rules.append(buildAnimationAppRule(valid.at(i), i, count));
    }
}

/// Drain the v4 exclusion stash into @p rules. The stash carries two
/// comma-joined string fields (`Applications` and `WindowClasses`) — the v3
/// schema split them by intent (one matched against desktopFileName, one
/// against windowClass) but the daemon's runtime bridge always folded BOTH
/// against the resolved `appId` using the segment-aware `AppIdMatches`
/// operator. Preserve that bridge-flavored semantics here so the migration
/// is behavior-preserving: each surviving pattern, from either list, becomes
/// one `AppId AppIdMatches <pattern>` matcher with a terminal `Exclude`
/// action. Empty / whitespace-only patterns are dropped, mirroring the
/// runtime bridge's `pattern.trimmed().isEmpty()` skip.
void appendExclusionRulesFromStash(QList<PhosphorRules::Rule>& rules, const QJsonObject& stash)
{
    using namespace PhosphorRules;
    using namespace PhosphorEngineRules;
    const auto appendOne = [&rules](const QString& rawCsv) {
        for (const QString& part : rawCsv.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            const QString pattern = part.trimmed();
            if (pattern.isEmpty()) {
                continue;
            }
            Rule rule;
            // Deterministic id keyed off `(field, op, pattern)` — byte-
            // identical namespace + segment encoding to the (now-retired)
            // legacy runtime bridge so any pre-v4 daemon that bridge-built
            // a rule from the same `(field, op, pattern)` tuple produced
            // the same id, and an upgrading user carries the same UUIDs
            // across the migration.
            rule.id = QUuid::createUuidV5(
                exclusionMigrationNamespace(),
                Detail::encodeSegment(QString::number(static_cast<int>(Field::AppId)))
                    + Detail::encodeSegment(QString::number(static_cast<int>(Operator::AppIdMatches)))
                    + Detail::encodeSegment(pattern));
            rule.enabled = true;
            // Left at 0 here; assignBandPrioritiesToZeroRules stamps the real
            // band priority once the full list is assembled. The user can
            // drag-reorder it in the Rules page if precedence matters.
            rule.priority = 0;
            rule.match = MatchExpression::makeLeaf(Field::AppId, Operator::AppIdMatches, pattern);
            RuleAction action;
            action.type = QString(ActionType::Exclude);
            rule.actions.append(action);
            rules.append(rule);
        }
    };
    // Both lists feed AppId rules — see the comment block above.
    appendOne(stash.value(LegacyConfigKeys::v3ExcludedApplicationsKey()).toString());
    appendOne(stash.value(LegacyConfigKeys::v3ExcludedWindowClassesKey()).toString());
}

QUuid steamDefaultRuleId()
{
    return QUuid::createUuidV5(exclusionMigrationNamespace(),
                               PhosphorRules::Detail::encodeSegment(QStringLiteral("steam-default-exclude")));
}

/// Stamp the CURRENT premade-Steam shape onto @p rule, leaving its id,
/// enabled flag and priority alone.
///
/// Steam draws its own notification toasts as `notificationtoasts_<N>_desktop`
/// top-level windows. They are Normal-type, so the effect's structural
/// transient/popup net (`transientFor()` /
/// `isStructurallyUnmanageableWindowType()`, discussion #461) lets them
/// through and they get placed like real windows — the "Steam breaks tiling"
/// bug other compositors ship rules for. This rule is the built-in fix, and
/// it guards the toasts and nothing else.
///
/// `WindowClass EndsWith "steam"` is deliberate, and the earlier
/// `Contains "steam"` was a bug. The field carries KWin's `windowClass()`,
/// which is the raw `"resourceName resourceClass"` pair, and a Steam-launched
/// GAME reports its own app id in both halves — `"steam_app_2342813033
/// steam_app_2342813033"` for a live World of Warcraft. That string CONTAINS
/// "steam", so the old rule unmanaged every game launched from Steam.
/// Anchoring on the suffix pins the class token instead: it holds for the
/// current Steam client's pair (`"steamwebhelper steam"`, the Chromium-based
/// steamwebhelper) and for the older `"steam Steam"` spelling, and no
/// `steam_app_*` id can end in it. Steam is an X11 client, so under a Wayland
/// session it runs on XWayland and reports WM_CLASS — which is why this field
/// carries a two-token pair at all. The comparison is case-insensitive, as is
/// `Contains` (see MatchTypes operator semantics), so `"steam Steam"` resolves.
///
/// The second half is an `Any` over the SAME token on two different fields,
/// and that is not belt-and-braces. Steam names a toast
/// `notificationtoasts_<N>_desktop`, but which field carries that name is not
/// established: classically it is the WM_CLASS resourceName half (giving
/// `windowClass() == "notificationtoasts_1_desktop steam"`), while the rule
/// this replaced was written as though it were the window caption. No probe of
/// a live toast settled it, so the rule accepts either and is correct whichever
/// side the token lands on. The class arm matters for a second reason: the
/// caption arrives late and the effect's exclusion verdict is cached per
/// window WITHOUT a captionChanged invalidation (see
/// the window connections of the app's KWin effect, where that omission is
/// deliberate), so a title-only rule can resolve "not excluded" before the
/// caption exists and stay pinned that way for the window's life. The class is
/// stamped at first resolve, so the class arm has no such window.
///
/// The Any group carries a third arm, `IsResizable Equals false`, and it is
/// there for a window the toast arms cannot name. Steam draws its game-launch
/// dialog as another `steamwebhelper steam` top-level, property-for-property
/// identical to the main client window apart from its caption — no role, no
/// distinguishing class, Normal window type, same pid (the whole CEF family
/// shares one process). The one thing that does separate it is
/// `WM_NORMAL_HINTS` with min == max, which KWin surfaces as
/// `EffectWindow::isResizable() == false` and window_query.cpp stamps into the
/// query. Keying on the caption instead would mean matching a localized,
/// per-game string, which is not a contract worth depending on.
///
/// The arm is deliberately broader than that one dialog: it takes ANY
/// fixed-size Steam window out of placement, which also covers the small
/// confirmation popups and mini friends-list windows. That is the right
/// default for a window the user cannot resize anyway — there is nothing for a
/// zone or a tile to do with it. It stays inside the Any, so it never widens
/// the rule past Steam itself, and it stays scoped to `ExcludePlacement`, so a
/// fixed-size Steam window keeps its decorations and animations.
///
/// Every arm is a POSITIVE predicate, and WindowClass sits in the daemon's
/// `unanswerableWindowFields()`, so this rule only ever bites on the EFFECT
/// path, where window_query.cpp stamps all three fields. That was equally true
/// of the retired shape, whose class leaf was positive too, so it is not a
/// change — but it is where to look when checking the rule against a live
/// session. IsResizable is NOT in `unanswerableWindowFields()` and does not
/// need to be: it is Window-sourced and left disengaged daemon-side, and an
/// unresolved field fails a positive leaf, so the arm is simply inert there
/// rather than wrong.
///
/// The action is `ExcludePlacement`, not the blanket `Exclude`: a toast has no
/// business being placed, but stripping its decorations too, and canceling its
/// animation overrides, was never the point. `Exclude` was the only exclusion action that existed when
/// this rule was written; the scoped one landed later.
///
/// Everything else Steam opens — the library window, Friends List, chat, Big
/// Picture, Settings — is an ordinary RESIZABLE window that places like any
/// other, and the fixed-size arm above is what keeps that true. The rule used
/// to exclude all of them via a `Title Equals "Steam"` negative guard (the
/// Hyprland `title:^(?!Steam$).*` idiom), which decided on the user's behalf
/// that no Steam window except the library was worth tiling.
void applySteamDefaultRuleShape(PhosphorRules::Rule& rule)
{
    using namespace PhosphorRules;
    using namespace PhosphorEngineRules;
    rule.name = QStringLiteral("Steam notifications and dialogs");
    rule.match = MatchExpression::makeAll(
        {MatchExpression::makeLeaf(Field::WindowClass, Operator::EndsWith, QStringLiteral("steam")),
         MatchExpression::makeAny(
             {MatchExpression::makeLeaf(Field::Title, Operator::Contains, QStringLiteral("notificationtoasts")),
              MatchExpression::makeLeaf(Field::WindowClass, Operator::Contains, QStringLiteral("notificationtoasts")),
              MatchExpression::makeLeaf(Field::IsResizable, Operator::Equals, false)})});
    rule.actions.clear();
    RuleAction action;
    action.type = QString(ActionType::ExcludePlacement);
    rule.actions.append(action);
}

bool isRetiredSteamRuleShape(const PhosphorRules::Rule& rule)
{
    using namespace PhosphorRules;
    using namespace PhosphorEngineRules;
    // Every shape this code has ever seeded EXCEPT the current one. Compared
    // structurally rather than by a stored version stamp, so a user who edited
    // either half keeps their edit — the repair only reclaims rules that are
    // still verbatim ours.
    //
    // A generation is (match, action) as a PAIR, never either alone. Keeping
    // them paired is what lets `testSteamRuleRepairLeavesAnActionOnlyEditAlone`
    // stay meaningful: a user who kept a stock match but swapped the action has
    // edited the rule, and matching on the match alone would silently reclaim
    // it.
    if (rule.actions.size() != 1) {
        return false;
    }
    const QString& action = rule.actions.first().type;

    // Gen 1, the rule as introduced. All{ WindowClass Contains "steam",
    // None{ Title Equals "Steam" } } with a single blanket Exclude action.
    // Retired because `Contains "steam"` swept up every Steam-launched game.
    if (action == ActionType::Exclude) {
        Rule gen1;
        gen1.match = MatchExpression::makeAll(
            {MatchExpression::makeLeaf(Field::WindowClass, Operator::Contains, QStringLiteral("steam")),
             MatchExpression::makeNone(
                 {MatchExpression::makeLeaf(Field::Title, Operator::Equals, QStringLiteral("Steam"))})});
        return rule.match.toJson() == gen1.match.toJson();
    }

    // Gen 2, the toasts-only narrowing. Correct as far as it went, but it had
    // no arm for Steam's fixed-size game-launch dialog, which carries neither
    // the toast token nor any other distinguishing property (see
    // applySteamDefaultRuleShape). Reclaimed so a config converted between the
    // narrowing and the fixed-size arm picks the arm up — the seeder only runs
    // on the rebuild path and would never otherwise reach an already-converted
    // config.
    if (action == ActionType::ExcludePlacement) {
        Rule gen2;
        gen2.match = MatchExpression::makeAll(
            {MatchExpression::makeLeaf(Field::WindowClass, Operator::EndsWith, QStringLiteral("steam")),
             MatchExpression::makeAny(
                 {MatchExpression::makeLeaf(Field::Title, Operator::Contains, QStringLiteral("notificationtoasts")),
                  MatchExpression::makeLeaf(Field::WindowClass, Operator::Contains,
                                            QStringLiteral("notificationtoasts"))})});
        return rule.match.toJson() == gen2.match.toJson();
    }

    return false;
}

/// Seed the premade Steam Rule into a freshly-built v4 rule set. See
/// `applySteamDefaultRuleShape` for what it matches and why.
void appendSteamDefaultRule(QList<PhosphorRules::Rule>& rules)
{
    PhosphorRules::Rule rule;
    rule.id = steamDefaultRuleId();
    rule.enabled = true;
    // Left at 0 here; assignBandPrioritiesToZeroRules stamps the real band
    // priority once the full list is assembled. The match nests an Any group,
    // so it is not a flat conjunction and lands in the Advanced band. An
    // exclusion rule's precedence is irrelevant to the boolean slice the effect
    // evaluates, but a band value displays better than 0.
    rule.priority = 0;
    applySteamDefaultRuleShape(rule);
    rules.append(rule);
}

/// Drain the v4 ANIMATION exclusion stash into @p rules. Mirrors
/// `appendExclusionRulesFromStash` but produces `ExcludeAnimations`-action
/// rules with `DesktopFile Contains <pattern>` / `WindowClass Contains
/// <pattern>` leaves — the same match semantics the legacy effect-side
/// helper produced for the animation pipeline, so the effect's
/// shouldAnimateWindow gate stays behavior-preserving for an upgrading
/// user. The Application/WindowClass split mirrors the legacy lists'
/// match-field distinction (unlike the snapping-side migration above,
/// which folded both into AppId rules because the daemon's runtime
/// bridge already collapsed the distinction).
void appendAnimationExclusionRulesFromStash(QList<PhosphorRules::Rule>& rules, const QJsonObject& stash)
{
    using namespace PhosphorRules;
    using namespace PhosphorEngineRules;
    // Pin the wire-string for ExcludeAnimations against a future rename.
    // The animation-exclusion rule id is derived as
    // `UUIDv5(namespace, "<field>" + "<op>" + "<pattern>" + "<actionType>")`
    // — so renaming the wire-string from "excludeAnimations" to anything
    // else would silently change every existing migrated rule's id and
    // break the migration's collision-with-self idempotency guarantee.
    // The same rule's `RuleAction::type` field below also stores the wire-
    // string verbatim, so any rename has to update both producers AND the
    // testAnimationExclusions_idempotentRuleIds golden hash in lockstep.
    // QLatin1StringView's operator== is not constexpr in this Qt minimum;
    // the std::string_view bridge IS constexpr-comparable and gives a
    // build-break at compile time on rename.
    static_assert(std::string_view(ActionType::ExcludeAnimations.data(),
                                   static_cast<std::size_t>(ActionType::ExcludeAnimations.size()))
                      == std::string_view("excludeAnimations"),
                  "Renaming the ExcludeAnimations wire-string is a migration-breaking "
                  "change — every previously-migrated animation-exclude rule id is derived "
                  "from this exact byte sequence. Bump the schema version and write a "
                  "v4→v5 migration if you really need to rename.");
    const auto appendOne = [&rules](const QString& rawCsv, Field field) {
        for (const QString& part : rawCsv.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            const QString pattern = part.trimmed();
            if (pattern.isEmpty()) {
                continue;
            }
            Rule rule;
            // Deterministic id keyed off `(field, op, pattern, action)` — same
            // namespace + segment encoding as the snapping-side exclusion
            // migration so identical inputs collapse to identical ids on
            // re-runs. The snapping side always uses AppId/AppIdMatches while
            // this side uses DesktopFile|WindowClass/Contains, so the two folds
            // can never collide on the field/op/pattern triple anyway; the
            // appended action segment is defensive and additionally keeps this
            // fold's own entries distinct should the encodings ever converge.
            rule.id = QUuid::createUuidV5(
                exclusionMigrationNamespace(),
                Detail::encodeSegment(QString::number(static_cast<int>(field)))
                    + Detail::encodeSegment(QString::number(static_cast<int>(Operator::Contains)))
                    + Detail::encodeSegment(pattern) + Detail::encodeSegment(QString(ActionType::ExcludeAnimations)));
            rule.enabled = true;
            rule.priority = 0;
            rule.match = MatchExpression::makeLeaf(field, Operator::Contains, pattern);
            RuleAction action;
            action.type = QString(ActionType::ExcludeAnimations);
            rule.actions.append(action);
            rules.append(rule);
        }
    };
    appendOne(stash.value(LegacyConfigKeys::v3ExcludedApplicationsKey()).toString(), Field::DesktopFile);
    appendOne(stash.value(LegacyConfigKeys::v3ExcludedWindowClassesKey()).toString(), Field::WindowClass);
}

namespace {
/// Whether @p test covers the app @p appId. `Equals` compares the whole id. For `AppIdMatches`, one id can be the last
/// part of the other. The match by prefix does not count here, because `firefox-esr` does not cover `firefox`.
bool coversApp(const PhosphorRules::MatchExpression::Predicate& test, const QString& appId)
{
    using namespace PhosphorRules;
    const QString value = test.value.toString();
    if (test.field != Field::AppId || value.isEmpty()) {
        return false;
    }
    if (value.compare(appId, Qt::CaseInsensitive) == 0) {
        return test.op == Operator::AppIdMatches || test.op == Operator::Equals;
    }
    return test.op == Operator::AppIdMatches
        && (value.endsWith(QLatin1Char('.') + appId, Qt::CaseInsensitive)
            || appId.endsWith(QLatin1Char('.') + value, Qt::CaseInsensitive));
}

/// Whether @p rule snaps the windows of the app @p appId to a zone, and tests only the app. The rule editor can leave
/// one condition in a group.
bool snapsApp(const PhosphorRules::Rule& rule, const QString& appId)
{
    using namespace PhosphorRules;
    const QList<MatchExpression>& children = rule.match.children();
    const bool isGroupOfOne = rule.match.kind() != MatchExpression::Kind::None && children.size() == 1;
    const MatchExpression& match = isGroupOfOne ? children.constFirst() : rule.match;
    if (!match.isLeaf() || match.isOpaque()) {
        return false;
    }
    return coversApp(match.predicate(), appId) && std::ranges::any_of(rule.actions, [](const RuleAction& action) {
               return action.type == PhosphorEngineRules::ActionType::SnapToZone;
           });
}

/// Whether @p bytes, a copy of a layout file, holds each app rule of @p waiting.
bool holdsAppRules(const QByteArray& bytes, const QJsonValue& waiting)
{
    const QJsonValue copied = QJsonDocument::fromJson(bytes).object().value(kLayoutAppRulesKey);
    const QJsonArray entries = waiting.toArray();
    return copied == waiting || (!entries.isEmpty() && std::ranges::all_of(entries, [&copied](const QJsonValue& entry) {
               return copied.toArray().contains(entry);
           }));
}

/// Leave a copy of the file @p path, with the content @p bytes, beside it. A copy with the same content is enough.
bool keepCopy(const QString& path, const QByteArray& bytes)
{
    for (const QString& copyPath : ConfigMigration::quarantineCopies(path)) {
        QFile copy(copyPath);
        if (copy.open(QIODevice::ReadOnly) && copy.readAll() == bytes) {
            return true;
        }
    }
    const QString copyPath = uniqueQuarantinePath(path + QStringLiteral(".corrupt.bak"));
    QSaveFile copy(copyPath);
    if (QFile::exists(copyPath) || !copy.open(QIODevice::WriteOnly) || copy.write(bytes) != bytes.size()
        || !copy.commit()) {
        qWarning("ConfigMigration: cannot keep a copy of %s: %s", qPrintable(path), qPrintable(copy.errorString()));
        return false;
    }
    qWarning("ConfigMigration: %s has a mistake. A copy of the file is %s.", qPrintable(path), qPrintable(copyPath));
    return true;
}

/// Leave a copy of the layout file @p path, with the content @p bytes, because the next save of the layout removes the
/// app rules that wait there. @p waiting holds them, or is undefined when the file does not load. A copy that holds
/// them already is enough.
void keepCopyOfAppRules(const QString& path, const QByteArray& bytes, const QJsonValue& waiting)
{
    const auto holdsThem = [&waiting](const QString& copyPath) {
        QFile copy(copyPath);
        return copy.open(QIODevice::ReadOnly) && holdsAppRules(copy.readAll(), waiting);
    };
    if (waiting.isUndefined() || std::ranges::none_of(ConfigMigration::quarantineCopies(path), holdsThem)) {
        keepCopy(path, bytes);
    }
}
} // namespace

bool keepCopyOfWrongRules(const QString& rulesPath, const PhosphorRules::RuleSet& loaded)
{
    QFile file(rulesPath);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning("ConfigMigration: cannot read %s: %s", qPrintable(rulesPath), qPrintable(file.errorString()));
        return false;
    }
    const QByteArray bytes = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        qWarning("ConfigMigration: cannot read %s: %s", qPrintable(rulesPath), qPrintable(file.errorString()));
        return false;
    }
    const QJsonValue rules = QJsonDocument::fromJson(bytes).object().value(QLatin1StringView("rules"));
    qsizetype inFile = rules.toArray().size();
    for (const QJsonValue& rule : rules.toArray()) {
        inFile += rule.toObject().value(QLatin1StringView("actions")).toArray().size();
    }
    qsizetype inSet = loaded.rules().size();
    for (const PhosphorRules::Rule& rule : loaded.rules()) {
        inSet += rule.actions.size();
    }
    const bool isList = rules.isArray() || rules.isUndefined();
    return (isList && inFile == inSet) || keepCopy(rulesPath, bytes);
}

/// Convert each layout file's legacy per-layout `appRules` into first-class
/// Rules. v3 stored app→zone assignments on the Layout (`Layout::appRules`:
/// a `{pattern, zoneNumber, targetScreen}` triple, single zone); v4 unifies them
/// into the window-rule store. Each becomes `AppId AppIdMatches <pattern> →
/// SnapToZone [zoneNumber]`, plus a `RouteToScreen <targetScreen>` action when the
/// legacy rule pinned a monitor. AppId / AppIdMatches mirrors the retired
/// `Layout::matchAppRule` (which matched the pattern against the window's appId via
/// segment-aware `appIdMatches`) and the daemon placement path, which resolves the
/// query on appId — WindowClass is not tracked daemon-side, so a WindowClass leaf
/// would never match.
///
/// The pattern is normalized through `WindowId::normalizeAppId` before becoming the
/// AppId leaf. v3 stored the raw matcher, which for X11 windows was often the
/// two-token "resourceName resourceClass" form ("chromium chromium"). The v4 daemon
/// keys rule queries on the SINGLE normalized appId ("chromium"), and
/// `appIdMatches` treats the embedded space as a literal — so a two-token pattern
/// matched nothing. Normalizing here (last whitespace token, lowercased — the exact
/// derivation the runtime applies) makes the migrated rule match the appId the
/// daemon actually reports.
///
/// The legacy `targetScreen` is carried over as a `RouteToScreen` action, which
/// pins the placement to that monitor on open — restoring the per-monitor
/// assignment v3 had. The value is copied verbatim: real v3 data already stores the
/// canonical EDID screen-id form ("Manuf:Model:Serial", what the runtime and the
/// settings screen-picker use), so this stays a pure JSON transform with no
/// coupling to live screen state. A legacy connector-name value ("DP-1") simply
/// won't resolve at runtime and the route is skipped (the snap falls back to the
/// opening screen) — no worse than the old behavior, which dropped the pin
/// entirely. The deterministic rule id folds in the target screen alongside the
/// pattern and zone so a crash-and-retry conversion stays byte-identical.
///
/// Patterns are deduped across layouts — a SnapToZone ordinal rule fires
/// regardless of which layout is active, so one pattern can map to only one
/// placement; on a same-pattern / different-zone conflict the first wins and the
/// rest are logged. Layout files are visited in name order for deterministic
/// "first wins".
///
/// An entry with no pattern or no usable zone gives no rule and stays in its
/// file. That file, and one that does not load, also gets a copy.
QList<LayoutAppRules> appendLayoutAppRulesAsSnapToZone(QList<PhosphorRules::Rule>& rules,
                                                       const QList<PhosphorRules::Rule>& existing,
                                                       const QString& layoutsDir)
{
    using namespace PhosphorRules;
    using namespace PhosphorEngineRules;
    const QDir dir(layoutsDir);
    QList<LayoutAppRules> converted;
    const QStringList files = dir.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
    QSet<QString> seenPatterns;
    for (const QString& fileName : files) {
        QFile f(dir.filePath(fileName));
        const QByteArray bytes = f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        f.close();
        const QJsonDocument doc = QJsonDocument::fromJson(bytes);
        if (!doc.isObject()) {
            // The cleanup of a later start converts them.
            qWarning("ConfigMigration: %s does not load, so its app rules wait", qPrintable(f.fileName()));
            if (bytes.contains(kLayoutAppRulesKey.data())) {
                keepCopyOfAppRules(f.fileName(), bytes, QJsonValue::Undefined);
            }
            continue;
        }
        const QJsonValue found = doc.object().value(kLayoutAppRulesKey);
        if (found.isUndefined()) {
            continue;
        }
        if (!found.isArray()) {
            qWarning("ConfigMigration: the app rules in %s are no list, so they stay there", qPrintable(f.fileName()));
            keepCopyOfAppRules(f.fileName(), bytes, found);
            continue;
        }
        QJsonArray wrong;
        const QJsonArray appRules = found.toArray();
        for (const QJsonValue& entry : appRules) {
            const QJsonObject ar = entry.toObject();
            const QString rawPattern = ar.value(kLayoutAppRulePattern).toString().trimmed();
            const int zoneNumber = ar.value(kLayoutAppRuleZoneNumber).toInt(0);
            if (rawPattern.isEmpty() || zoneNumber < 1) {
                qWarning("ConfigMigration: an app rule in %s has no pattern or no zone, so it stays there",
                         qPrintable(f.fileName()));
                wrong.append(entry);
                continue;
            }
            // Normalize the legacy matcher to the single appId token the v4 daemon
            // keys rule queries on. v3 stored the raw class string, often the X11
            // "resourceName resourceClass" two-token form ("chromium chromium");
            // `appIdMatches` treats the embedded space literally, so that pattern
            // matched nothing once the daemon switched to the normalized appId. Use
            // the SAME derivation the runtime applies (last space-delimited token,
            // lowercased) so the migrated leaf matches.
            const QString pattern = PhosphorIdentity::WindowId::normalizeAppId(QString(), rawPattern);
            if (pattern.isEmpty()) {
                wrong.append(entry);
                continue;
            }
            const QString targetScreen = ar.value(kLayoutAppRuleTargetScreen).toString().trimmed();
            // The SnapToZone action validator caps ordinals at MaxZoneOrdinal, so a
            // legacy zoneNumber beyond it would be silently dropped by the loader's
            // validator. Leave it in its file with a visible warning instead of
            // emitting a rule that vanishes on the next load.
            if (zoneNumber > MaxZoneOrdinal) {
                qWarning(
                    "ConfigMigration: app->zone pattern '%s' targets zone %d beyond the max ordinal (%d) — "
                    "it stays in the layout file.",
                    qPrintable(rawPattern), zoneNumber, MaxZoneOrdinal);
                wrong.append(entry);
                continue;
            }
            // Dedup on the NORMALIZED appId: two raw patterns that normalize to the
            // same app ("chromium chromium" and "chromium") are one placement. A
            // SnapToZone rule fires regardless of the active layout, so a normalized
            // pattern can map to only one placement — first wins.
            const QString patternKey = pattern;
            if (seenPatterns.contains(patternKey)) {
                qWarning(
                    "ConfigMigration: duplicate app->zone pattern '%s' (normalized '%s') across layouts — keeping "
                    "the first, dropping zone %d (a SnapToZone ordinal rule fires regardless of the active layout, "
                    "so a pattern can map to only one placement).",
                    qPrintable(rawPattern), qPrintable(pattern), zoneNumber);
                continue;
            }
            const bool hasRule = std::ranges::any_of(existing, [&pattern](const Rule& rule) {
                return snapsApp(rule, pattern);
            });
            if (hasRule) {
                qWarning("ConfigMigration: the app '%s' has a rule for a zone already, so the one in %s is dropped",
                         qPrintable(pattern), qPrintable(f.fileName()));
                continue;
            }

            Rule rule;
            // Deterministic id from (normalized pattern, zone, target screen) so a
            // crash-and-retry conversion yields byte-identical rules.
            rule.id =
                QUuid::createUuidV5(snapToZoneMigrationNamespace(),
                                    Detail::encodeSegment(pattern) + Detail::encodeSegment(QString::number(zoneNumber))
                                        + Detail::encodeSegment(targetScreen));
            rule.enabled = true;
            // Left at 0 here; assignBandPrioritiesToZeroRules stamps the real
            // band priority once the full list is assembled. The user can
            // drag-reorder it in the Rules page if precedence matters.
            rule.priority = 0;
            rule.match = MatchExpression::makeLeaf(Field::AppId, Operator::AppIdMatches, pattern);
            RuleAction action;
            action.type = QString(ActionType::SnapToZone);
            QJsonObject params;
            params.insert(QString(ActionParam::Zones), QJsonArray{zoneNumber});
            action.params = params;
            rule.actions.append(action);
            // Carry the legacy per-monitor pin as a RouteToScreen action so the app
            // still opens into its zone on the target monitor. Verbatim copy — real
            // v3 data stores the canonical EDID screen id the runtime matches; a
            // legacy connector-name value just won't resolve and the route is
            // skipped (the snap falls back to the opening screen).
            if (!targetScreen.isEmpty()) {
                RuleAction route;
                route.type = QString(ActionType::RouteToScreen);
                QJsonObject routeParams;
                routeParams.insert(QString(ActionParam::TargetScreenId), targetScreen);
                route.params = routeParams;
                rule.actions.append(route);
            }
            if (!rule.isValid()) {
                // For example because the name of the screen is too long.
                qWarning("ConfigMigration: the app rule for '%s' in %s makes no valid rule, so it stays there",
                         qPrintable(rawPattern), qPrintable(f.fileName()));
                wrong.append(entry);
                continue;
            }
            seenPatterns.insert(patternKey);
            rules.append(rule);
        }
        if (!wrong.isEmpty()) {
            keepCopyOfAppRules(f.fileName(), bytes, wrong);
        }
        converted.append(
            {f.fileName(), found, wrong.isEmpty() ? QJsonValue(QJsonValue::Undefined) : QJsonValue(wrong)});
    }
    return converted;
}

bool stripLayoutAppRules(const QList<LayoutAppRules>& converted)
{
    bool ok = true;
    for (const LayoutAppRules& appRules : converted) {
        if (appRules.left == appRules.found) {
            continue;
        }
        QFile f(appRules.path);
        const QJsonDocument doc = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()) : QJsonDocument();
        f.close();
        QJsonObject layout = doc.object();
        if (layout.value(kLayoutAppRulesKey) != appRules.found) {
            // The user or another program changed the file. The next start converts what is there then.
            continue;
        }
        // An undefined value removes the key.
        layout.insert(QString(kLayoutAppRulesKey), appRules.left);
        if (!PhosphorConfig::JsonBackend::writeJsonAtomically(appRules.path, layout)) {
            qWarning("ConfigMigration: failed to remove the converted appRules from %s", qPrintable(appRules.path));
            ok = false;
        }
    }
    return ok;
}

} // namespace PlasmaZones
