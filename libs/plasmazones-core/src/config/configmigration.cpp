// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "config/configmigration.h"
#include "config/configmigrationutil.h"
#include "common/engineruntimenamespace.h"
#include "config/legacyconfigkeys.h"
#include "phosphor_i18n.h"

#include <PhosphorPaths/SuiteDirectories.h>
#include <PhosphorPaths/TreeMove.h>
#include <PhosphorEngineRuntime/ConfigKeys.h>
#include <PhosphorEngineRuntime/Constants.h>

#include <PhosphorEngineRuntime/ConfigBackends.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/PerScreenResolver.h>
#include <PhosphorEngineRuntime/Settings.h>
#include <PhosphorEngineRuntime/SettingsSchema.h>
#include <PhosphorFsLoader/FileLock.h>
#include <PhosphorFsLoader/SettingsFile.h>
#include "config/configmigration_v4detail.h"

#include <PhosphorAnimation/CurveRegistry.h>
#include <PhosphorAnimation/Profile.h>
#include <PhosphorConfig/MigrationRunner.h>
#include <PhosphorConfig/QSettingsBackend.h>
#include <PhosphorConfig/Schema.h>
#include <PhosphorIdentity/WindowId.h>
#include <PhosphorEngineRules/ContextRuleBridge.h>
#include <PhosphorRules/IdentityKey.h>
#include <PhosphorRules/MatchExpression.h>
#include <PhosphorRules/MatchTypes.h>
#include <PhosphorRules/RuleAction.h>
#include <PhosphorRules/Rule.h>
#include <PhosphorRules/RuleSet.h>
#include <PhosphorZones/LayoutRegistry.h>

#include <utility>

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLatin1String>
#include <QLockFile>
#include <QStandardPaths>
#include <QSet>
#include <QStandardPaths>
#include <QThread>
#include <QUuid>
#include <array>
#include <atomic>
#include <optional>
#include <string_view>

namespace PlasmaZones {

// ─── PhosphorConfig schema synthesis ────────────────────────────────────────
// A minimal schema with only the migration chain populated. The runtime's migration
// runner only needs the version, the version key, and the migration steps —
// group/key declarations belong to the Settings layer (future work).

namespace {
PhosphorConfig::Schema makeMigrationSchema(ConfigMigration::ExternalImports imports)
{
    const bool importFiles = imports == ConfigMigration::ExternalImports::Enabled;
    PhosphorConfig::Schema s;
    s.version = ConfigSchemaVersion;
    s.versionKey = ConfigKeys::versionKey();
    // clang-format off — one entry per line keeps the version-ordered
    // registry greppable and every future bump a one-line diff.
    s.migrations = {
        {1, &ConfigMigration::migrateV1ToV2},
        {2, &ConfigMigration::migrateV2ToV3},
        {3, &ConfigMigration::migrateV3ToV4},
        {4, &ConfigMigration::migrateV4ToV5},
        {5, &ConfigMigration::migrateV5ToV6},
        {6, &ConfigMigration::migrateV6ToV7},
        {7,
         [importFiles](QJsonObject& root) {
             ConfigMigration::migrateV7ToV8(root, importFiles);
         }},
        {8, &ConfigMigration::migrateV8ToV9},
        {9, &ConfigMigration::migrateV9ToV10},
        {10,
         [importFiles](QJsonObject& root) {
             ConfigMigration::migrateV10ToV11(root, importFiles);
         }},
        {11, &ConfigMigration::migrateV11ToV12},
    };
    // clang-format on
    return s;
}

/// @p root without the wrong values that the chain made, because the user did not write them. No version wrote a value
/// where an object belongs, so such an entry is from the user. It stays for the message about it.
QJsonObject withoutMigrationMistakes(const QJsonObject& root)
{
    return Settings::withoutFileMistakes(cachedSettingsSchema(), root);
}

/// Whether the current version knows the name of each entry of @p node, which is at the dot path @p path.
bool hasOnlyCurrentNames(const QJsonObject& node, const QString& path)
{
    const PhosphorConfig::Schema& schema = cachedSettingsSchema();
    const auto keys = schema.groups.value(path);
    for (auto it = node.constBegin(); it != node.constEnd(); ++it) {
        const QString& name = it.key();
        // The settings of one screen and the splits have the name of the screen.
        if (path.isEmpty()
            && (name == PerScreenPathResolver::perScreenKey()
                || name.startsWith(ConfigDefaults::virtualScreenGroupPrefix()))) {
            continue;
        }
        if (std::ranges::contains(keys, name, &PhosphorConfig::KeyDef::key)) {
            continue;
        }
        const QString child = path.isEmpty() ? name : path + QLatin1Char('.') + name;
        const auto isGroup = [&] {
            return std::any_of(schema.groups.keyBegin(), schema.groups.keyEnd(), [&](const QString& group) {
                return group == child || group.startsWith(child + QLatin1Char('.'));
            });
        };
        if (!it.value().isObject() || name.contains(QLatin1Char('.')) || !isGroup()
            || !hasOnlyCurrentNames(it.value().toObject(), child)) {
            return false;
        }
    }
    return true;
}

/// The entries of @p node by path, each with its type. A list has its content too, because a step can rename in it.
QMap<QString, QJsonValue> formOf(const QJsonObject& node, const QString& path = {})
{
    QMap<QString, QJsonValue> form;
    for (auto it = node.constBegin(); it != node.constEnd(); ++it) {
        const QString child = path + QLatin1Char('/') + it.key();
        if (it.value().isObject()) {
            form.insert(formOf(it.value().toObject(), child));
        } else {
            form.insert(child, it.value().isArray() ? it.value() : QJsonValue(static_cast<int>(it.value().type())));
        }
    }
    return form;
}
} // namespace

bool ConfigMigration::isCurrentWithoutVersion(const QJsonObject& root)
{
    if (root.isEmpty() || root.contains(ConfigKeys::versionKey()) || !hasOnlyCurrentNames(root, {})) {
        return false;
    }
    // A later version kept some names and changed the form of the value. The steps know that. The step from version 1
    // cannot be asked, because it drops each name that version 1 did not have.
    QJsonObject before = root;
    // The step to version 5 takes a gap of tiling with the old default out, but the name is still in use.
    QJsonObject perScreen = before.take(PerScreenPathResolver::perScreenKey()).toObject();
    perScreen.remove(QStringLiteral("Autotile"));
    before.insert(PerScreenPathResolver::perScreenKey(), perScreen);
    QJsonObject after = before;
    for (const PhosphorConfig::MigrationStep& step : makeMigrationSchema(ExternalImports::Disabled).migrations) {
        if (step.fromVersion >= 2) {
            after.insert(ConfigKeys::versionKey(), step.fromVersion);
            step.migrate(after);
        }
    }
    after.remove(ConfigKeys::versionKey());
    return formOf(after) == formOf(before);
}

// ── Migration chain runner (delegates to PhosphorConfig::MigrationRunner) ──

void ConfigMigration::runMigrationChainInMemory(QJsonObject& root, ExternalImports imports)
{
    const PhosphorConfig::Schema schema = makeMigrationSchema(imports);
    PhosphorConfig::MigrationRunner(schema).runInMemory(root);
}

bool ConfigMigration::runMigrationChain(const QString& jsonPath, ExternalImports imports)
{
    PhosphorConfig::Schema schema = makeMigrationSchema(imports);
    // The user wrote the old version, and not the values that the chain made of it. The correction belongs to the last
    // step, so one write under the lock has both. In a file of the current version, a wrong value stays for the message
    // about it.
    PhosphorConfig::MigrationStep& last = schema.migrations.last();
    last.migrate = [migrate = std::move(last.migrate)](QJsonObject& root) {
        migrate(root);
        root = withoutMigrationMistakes(root);
    };
    return PhosphorConfig::MigrationRunner(schema).runOnFile(jsonPath);
}

// ── ensureJsonConfig ────────────────────────────────────────────────────────

// Process-level "already migrated" flag. Set by ensureJsonConfig() on its
// first successful return, cleared by resetMigrationGuardForTesting(). See
// the docstring on ConfigMigration::ensureJsonConfig() for why this exists.
// File-scope so both ensureJsonConfig() and resetMigrationGuardForTesting()
// see the same atomic.
namespace {
std::atomic<bool> s_migrated{false};
std::atomic<ConfigMigration::CorruptConfigHandling> s_corruptHandling{
    ConfigMigration::CorruptConfigHandling::Quarantine};
QStringList s_fileMessages;
/// The mistake in a config.json that was moved away while the INI is there. The message about it depends on whether the
/// INI converts.
std::optional<PhosphorFsLoader::SettingsFileMistake> s_configReplacedByIni;

/// The message about a faulty file that stopped the conversion. The next try removes it.
QString s_failedConversion;
/// Whether old settings still wait after the last try, for another reason.
bool s_isConversionWaiting = false;

/// Whether the last try moved a faulty file away. The user can repair it before the next start, so a retry now would
/// convert the other files without it.
bool s_waitsForRepair = false;
/// Whether files of 3.x could not move. A config.json in the new place would hide them from the next start.
bool s_isMoveIncomplete = false;

/// Whether the last try failed on a config.json without a version. A user can also make such a file by hand while the
/// program runs, and that one applies.
bool s_isUnversionedConfigOld = false;

bool leavesFaultyFiles()
{
    return s_corruptHandling.load(std::memory_order_acquire) == ConfigMigration::CorruptConfigHandling::LeaveInPlace;
}
} // namespace

/// A quarantine target that does not overwrite an existing one. A user who hit
/// the corrupt path, restored a file by hand, and hit it again would otherwise
/// lose the first quarantine to the second — the two failures are usually
/// different, and the first copy is the one closest to the last good state.
/// Falls back to the bare path after 99 suffixes. That does NOT overwrite:
/// QFile::rename refuses an existing target, so the caller takes its
/// failed-to-quarantine branch, leaves the file where it is and aborts — which
/// is the right outcome for a directory in that state.
QString uniqueQuarantinePath(const QString& preferred)
{
    if (!QFile::exists(preferred)) {
        return preferred;
    }
    for (int n = 2; n < 100; ++n) {
        const QString candidate = preferred + QLatin1Char('.') + QString::number(n);
        if (!QFile::exists(candidate)) {
            return candidate;
        }
    }
    return preferred;
}

QStringList ConfigMigration::takeFileMessages()
{
    QStringList messages = std::exchange(s_fileMessages, {});
    if (const auto mistake = std::exchange(s_configReplacedByIni, std::nullopt)) {
        messages.append(PhosphorFsLoader::settingsFileMessage(ConfigDefaults::configFilePath(), *mistake,
                                                              s_isConversionWaiting
                                                                  ? PhosphorFsLoader::SettingsFallback::Defaults
                                                                  : PhosphorFsLoader::SettingsFallback::Current));
    }
    if (!s_failedConversion.isEmpty()) {
        messages.append(std::exchange(s_failedConversion, {}));
    }
    return messages;
}

bool ConfigMigration::takeFailedConversion()
{
    return std::exchange(s_isConversionWaiting, false);
}

namespace {

/// The config directory of 3.x.
QString previousConfigDir()
{
    const QString root = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    return root.isEmpty() ? QString() : root + QLatin1Char('/') + PhosphorPaths::appDirectoryName();
}

/// Whether the config.json of 3.x waits for its move. It can be a link to a file that moved already, before the move
/// stopped. A link in the new place counts as moved, also when its target is away.
bool hasPreviousConfig()
{
    if (QFileInfo(ConfigDefaults::configFilePath()).isSymLink()) {
        return false;
    }
    const QFileInfo config(previousConfigDir() + QStringLiteral("/config.json"));
    return config.exists() || config.isSymLink();
}

/// The settings that wait for their conversion or their move while no config.json exists, or nothing.
QString settingsWithoutConfig()
{
    if (hasPreviousConfig()) {
        return previousConfigDir() + QStringLiteral("/config.json");
    }
    const QString old = ConfigMigration::legacyConfigFilePath();
    return QFile::exists(old) ? old : QString();
}

/// 3.x kept the app's config in <config root>/<app>/ and the user's own data
/// trees in <data root>/<app>/<tree>. 4.0 keeps the config in the app's folder
/// under phosphor-works and the data trees in the common ones every Phosphor
/// app shares. The first start that finds no config.json in the new place
/// moves the old ones over, once; the migration chain then brings the moved
/// config.json up to date. The old places are not read again, and a later
/// start without a config.json has nothing left there to find.
void adoptPreviousLocations()
{
    s_isMoveIncomplete = false;
    if (QFileInfo::exists(ConfigDefaults::configFilePath())) {
        return;
    }
    const QString dataRoot = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QString oldData = dataRoot + QLatin1Char('/') + PhosphorPaths::appDirectoryName();
    // 3.x's tree name under <data root>/<app>, and where it lives now.
    const QList<std::pair<QString, QString>> trees = {
        {QStringLiteral("layouts"), ConfigKeys::layoutsSubdir()},
        {QStringLiteral("algorithms"), scriptedAlgorithmSubdir()},
        {QStringLiteral("scrolling-templates"), ConfigKeys::scrollingTemplatesSubdir()},
        {QStringLiteral("animations"), ConfigKeys::animationsSubdir()},
        {QStringLiteral("overlays"), ConfigKeys::overlaysSubdir()},
        {QStringLiteral("pointer"), ConfigKeys::pointerSubdir()},
        {QStringLiteral("shader-presets"), ConfigKeys::shaderPresetsSubdir()},
        {QStringLiteral("surface"), ConfigKeys::surfacePacksSubdir()},
        {QStringLiteral("profiles"), ConfigKeys::profilesSubdir()},
        {QStringLiteral("curves"), ConfigKeys::curvesSubdir()},
        {QStringLiteral("motionsets"), ConfigDefaults::userMotionSetsSubdir().mid(1)},
        {QStringLiteral("decorationsets"), ConfigDefaults::userDecorationSetsSubdir().mid(1)},
        {QStringLiteral("overlaysets"), ConfigDefaults::userOverlaySetsSubdir().mid(1)},
    };
    const QString oldConfig = previousConfigDir();
    QList<std::pair<QString, QString>> moves;
    for (const auto& [oldName, tree] : trees) {
        // The surface packs' tree is the host's to name, so it may be unset.
        if (!dataRoot.isEmpty() && !tree.isEmpty()) {
            moves.append({oldData + QLatin1Char('/') + oldName, dataRoot + QLatin1Char('/') + tree});
        }
    }
    const auto dataMoves = moves;
    if (!oldConfig.isEmpty()) {
        moves.append({oldConfig, PhosphorPaths::appConfigDir()});
    }
    bool isComplete = true;
    for (const auto& [from, to] : dataMoves) {
        isComplete = PhosphorPaths::moveTreeContents(from, to, QString(), moves) && isComplete;
    }
    if (!dataRoot.isEmpty()) {
        QDir().rmdir(oldData);
    }
    // config.json goes last. While it is in the old place, the next start moves the rest.
    const QString config = QStringLiteral("config.json");
    if (isComplete && hasPreviousConfig() && QFile::exists(oldConfig + QStringLiteral("/session.json"))) {
        // From a run with the defaults, while the old settings could not move.
        QFile::remove(ConfigDefaults::sessionFilePath());
    }
    if (!oldConfig.isEmpty() && (isComplete || !hasPreviousConfig())) {
        isComplete =
            PhosphorPaths::moveTreeContents(oldConfig, PhosphorPaths::appConfigDir(), config, moves) && isComplete;
    }
    s_isMoveIncomplete = !isComplete;
    if (!isComplete) {
        qWarning("ConfigMigration: not every file of the previous version could move. The next start tries again.");
    }
}

} // namespace

/// The legacy assignments.json path. rules.json supersedes it in v4 —
/// migrateV1ToV2 still writes it (a v2 artifact) and finalizeV4Conversion
/// reads then deletes it; no live runtime code touches it, so the path lives
/// here rather than on the public ConfigDefaults surface. It sits beside
/// rules.json (the same app config directory).
QString legacyAssignmentsFilePath()
{
    return QFileInfo(ConfigDefaults::rulesFilePath()).absolutePath() + QStringLiteral("/assignments.json");
}

/// Pre-flight check for the legacy assignments.json sidecar: if the file
/// exists but fails to parse (truncation, power-loss, hand-edit error), abort
/// the v3→v4 conversion BEFORE anything irreversible runs.
///
/// Rationale (B5 data-loss fix): silently treating a corrupt assignments.json
/// as "no assignments" would let the conversion write a rules.json
/// holding only the seeded built-in rules, then quarantine the
/// corrupt original to `.migrated` — the user's pinned assignments AND quick-
/// layout slots would be lost without warning. The `.migrated` suffix also
/// falsely implies the file was successfully migrated, masking the failure.
///
/// A file that cannot be opened also stops the conversion, and it stays where
/// it is. So does a malformed one with CorruptConfigHandling::LeaveInPlace.
///
/// On failure otherwise: rename the malformed file to `assignments.json.corrupt.bak`
/// (NOT `.migrated`), log the parse error at critical severity, and return
/// false so the caller aborts. The user can inspect/repair the `.corrupt.bak`
/// file, rename it back to `assignments.json`, and re-run.
///
/// Returns true if the file is absent, empty (treated as a fresh install with
/// no assignments — not a corruption case), or parses as a JSON object.
bool prevalidateLegacyAssignmentsFile(const QString& assignmentsPath)
{
    if (!QFile::exists(assignmentsPath)) {
        return true;
    }
    QFile af(assignmentsPath);
    if (!af.open(QIODevice::ReadOnly)) {
        // A conversion without it would lose the assignments, because it retires the file.
        qWarning("ConfigMigration: cannot read %s: %s. The conversion waits.", qPrintable(assignmentsPath),
                 qPrintable(af.errorString()));
        return false;
    }
    const QByteArray bytes = af.readAll();
    af.close();
    if (bytes.trimmed().isEmpty()) {
        // Empty file is NOT corruption: it carries no data to lose, and the
        // downstream code already handles `!haveAssignments` as "nothing to
        // migrate". Treat it like an absent file.
        return true;
    }
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &err);
    if (err.error == QJsonParseError::NoError && doc.isObject()) {
        return true;
    }

    if (leavesFaultyFiles()) {
        // The program that moves it away also names it to the user.
        qWarning("ConfigMigration: %s does not parse — leaving it in place", qPrintable(assignmentsPath));
        return false;
    }

    // Corrupt: quarantine to .corrupt.bak (NOT .migrated — that name implies
    // a successful migration). Preserve the original bytes so the user can
    // hand-repair and re-run.
    const QString corruptBak = uniqueQuarantinePath(assignmentsPath + QStringLiteral(".corrupt.bak"));
    if (QFile::rename(assignmentsPath, corruptBak)) {
        s_waitsForRepair = true;
        s_failedConversion = PhosphorFsLoader::settingsFileMessage(
            assignmentsPath, PhosphorFsLoader::parseSettings(bytes).error_or(PhosphorFsLoader::SettingsFileMistake{}),
            PhosphorFsLoader::SettingsFallback::Defaults);
        qCritical(
            "ConfigMigration: %s is malformed (%s) — quarantined to %s. "
            "Aborting v4 conversion to prevent data loss. Inspect/repair the "
            "file and rename it back to assignments.json, then re-run.",
            qPrintable(assignmentsPath), qPrintable(err.errorString()), qPrintable(corruptBak));
    } else {
        qCritical(
            "ConfigMigration: %s is malformed (%s) — also failed to quarantine to %s. "
            "Aborting v4 conversion. Move or repair the file by hand.",
            qPrintable(assignmentsPath), qPrintable(err.errorString()), qPrintable(corruptBak));
    }
    return false;
}

QString setAsideBadAssignments()
{
    const QString path = legacyAssignmentsFilePath();
    if (!QFile::exists(path) || PhosphorFsLoader::readSettingsFile(path)) {
        return {};
    }
    const QString copy = uniqueQuarantinePath(path + QStringLiteral(".corrupt.bak"));
    if (QFile::rename(path, copy)) {
        qWarning("ConfigMigration: %s cannot be read — moved to %s, because other settings replace it",
                 qPrintable(path), qPrintable(copy));
        return copy;
    }
    return {};
}

/// Mirror of prevalidateLegacyAssignmentsFile for rules.json.
///
/// finalizeV4Conversion's "already converted" gate probes via
/// `rulesFileLoads()`. If the file exists but
/// is corrupt (truncation, hand-edit error, power-loss), that probe gives
/// false — the gate falls through to the rebuild path, which mints a
/// freshly-seeded rule set and writes it on top of the corrupt-but-
/// recoverable original. Every user-authored rule is destroyed without
/// warning and without a backup.
///
/// On detected corruption: quarantine to `rules.json.corrupt.bak`,
/// log at critical, and return false so the caller aborts before any
/// stub-rule write happens. Mirrors the assignments.json contract.
///
/// An empty file moves away too, so that it does not disappear without a
/// message. It holds no rules to lose, so the rebuild goes on. A process that
/// leaves faulty files in place (CorruptConfigHandling::LeaveInPlace) only gets
/// false: the daemon still uses the rules from before the mistake.
///
/// Returns true if the rebuild can go on: the file is absent, was empty and
/// moved away, or loads now, because another program has just written it. Each
/// other file gives false — a rebuild over it is the data loss we exist to
/// prevent.
///
/// The check is `rulesFileLoads()`, deliberately the SAME predicate the caller
/// gates on rather than a weaker "is it a JSON object". A well-formed object
/// can still fail to load — a `_version` that is the wrong type, `rules` that
/// is no list, or a schema version this build does not know because the user
/// ran a newer build and then went back (the store requires an exact
/// `SchemaVersion` match), or a file over the loader's size cap. Gating
/// on JSON-parses-only let every one of those fall through to the rebuild and
/// overwrite the user's entire rule store with a seeded one.
bool prevalidateRulesFile(const QString& rulesPath)
{
    if (!QFile::exists(rulesPath)) {
        return true;
    }
    // Another program can repair the file between the read and the move.
    const auto lock = PhosphorFsLoader::FileLock::acquire(rulesPath);
    if (!lock.isLocked()) {
        qWarning("ConfigMigration: cannot lock %s. The conversion waits.", qPrintable(rulesPath));
        return false;
    }
    if (!QFile::exists(rulesPath)) {
        return true;
    }
    QFile wf(rulesPath);
    if (!wf.open(QIODevice::ReadOnly)) {
        // The rebuild replaces the file with a rename, which needs no right to
        // read it. It would thus write over rules that nobody looked at.
        qWarning("ConfigMigration: cannot read %s: %s. The conversion waits.", qPrintable(rulesPath),
                 qPrintable(wf.errorString()));
        return false;
    }
    const QByteArray bytes = wf.readAll();
    wf.close();
    const bool isEmpty = bytes.trimmed().isEmpty();
    if (!isEmpty && rulesFileLoads(rulesPath)) {
        // It did not load a moment ago, so another program has just written it.
        // The commit keeps these rules and adds the converted ones.
        return true;
    }
    if (leavesFaultyFiles()) {
        qWarning("ConfigMigration: %s does not load — leaving it in place", qPrintable(rulesPath));
        return false;
    }
    const auto document = PhosphorFsLoader::parseSettings(bytes);
    PhosphorFsLoader::SettingsFileMistake mistake;
    if (!document) {
        mistake = document.error();
    } else {
        // Only the version, the list itself and the size stop the load of a JSON object, and no single rule.
        QJsonObject head = *document;
        if (head.value(QLatin1String("rules")).isArray()) {
            head.insert(QStringLiteral("rules"), QJsonArray());
        }
        const QStringList mistakes = PhosphorRules::RuleSet::mistakes(head);
        mistake.reason = mistakes.isEmpty() ? PhosphorI18n::tr("the file is too large") : mistakes.constFirst();
    }
    // Only for the log line — the load above is what decides.
    QJsonParseError err;
    QJsonDocument::fromJson(bytes, &err);
    const QString reason =
        err.error == QJsonParseError::NoError ? QStringLiteral("does not load as a v4 rule set") : err.errorString();

    const QString corruptBak = uniqueQuarantinePath(rulesPath + QStringLiteral(".corrupt.bak"));
    if (QFile::rename(rulesPath, corruptBak)) {
        s_fileMessages.append(
            PhosphorFsLoader::settingsFileMessage(rulesPath, mistake, PhosphorFsLoader::SettingsFallback::Defaults));
        if (isEmpty) {
            qWarning("ConfigMigration: %s is empty — moved to %s", qPrintable(rulesPath), qPrintable(corruptBak));
            return true;
        }
        s_waitsForRepair = true;
        qCritical(
            "ConfigMigration: %s is malformed (%s) — quarantined to %s. "
            "Aborting v4 conversion to prevent destroying user-authored "
            "rules. Inspect/repair the file and rename it back to "
            "rules.json, then re-run.",
            qPrintable(rulesPath), qPrintable(reason), qPrintable(corruptBak));
    } else {
        qCritical(
            "ConfigMigration: %s is malformed (%s) — also failed to "
            "quarantine to %s. Aborting v4 conversion. Move or repair "
            "the file by hand.",
            qPrintable(rulesPath), qPrintable(reason), qPrintable(corruptBak));
    }
    return false;
}

/// Retire the superseded assignments.json once rules.json holds every
/// datum it carried. Prefer a rename to `assignments.json.migrated` over an
/// outright delete: a rename is the same directory-entry operation as a remove
/// but leaves an inert quarantined copy, and — critically — if it ever fails it
/// fails the SAME way every run, so a delete-failure cannot drive an
/// overwrite loop. A plain delete is the fallback when the quarantine slot is
/// itself unavailable. Either way the result is non-fatal: a stray
/// assignments.json is inert (nothing reads it) and the conversion's
/// idempotency no longer depends on its absence.
void retireLegacyAssignmentsFile(const QString& assignmentsPath)
{
    if (!QFile::exists(assignmentsPath)) {
        return;
    }
    const QString quarantinePath = assignmentsPath + QStringLiteral(".migrated");
    QFile::remove(quarantinePath); // clear any stale quarantine from a prior run
    if (QFile::rename(assignmentsPath, quarantinePath)) {
        qInfo("ConfigMigration: quarantined superseded %s to %s", qPrintable(assignmentsPath),
              qPrintable(quarantinePath));
        return;
    }
    if (QFile::remove(assignmentsPath)) {
        qInfo("ConfigMigration: deleted superseded %s", qPrintable(assignmentsPath));
        return;
    }
    qWarning("ConfigMigration: failed to retire superseded %s — left in place (inert; ignored next run)",
             qPrintable(assignmentsPath));
}

namespace {

/// The filesystem finalizers, unconditionally, then the combined verdict.
///
/// NOT `a() && b() && c()`. The v4 finalizer folds assignments.json and the
/// `_v4*Stash` keys into rules.json, the overlay lift moves overlay-shader
/// assignments out of the layout-settings sidecar, and the v11 seed adds the
/// premade capture-overlay rules. Short-circuiting means a v4 finalizer that
/// keeps failing (an unwritable rules.json, a permissions problem) blocks a
/// lift that would have succeeded, on every startup, with the user's shader
/// assignments stranded in the sidecar the whole time. Run all three, and
/// report if any failed.
bool runFilesystemFinalizers(const QString& jsonPath)
{
    const bool v4 = ConfigMigration::finalizeV4Conversion(jsonPath);
    const bool overlay = ConfigMigration::relocateOverlayShaderAssignments(jsonPath);
    // After the v4 finalizer, which builds rules.json with these rules on a
    // fresh install or a v3 conversion, so that the seeding finds them there.
    const bool captureOverlays = ConfigMigration::seedCaptureOverlayRules(jsonPath);
    return v4 && overlay && captureOverlays;
}

} // namespace

QStringList ConfigMigration::quarantineCopies(const QString& filePath)
{
    // The same names uniqueQuarantinePath hands out, in the same order.
    const QString preferred = filePath + QStringLiteral(".corrupt.bak");
    QStringList found;
    if (QFile::exists(preferred)) {
        found.append(preferred);
    }
    for (int n = 2; n < 100; ++n) {
        const QString candidate = preferred + QLatin1Char('.') + QString::number(n);
        if (QFile::exists(candidate)) {
            found.append(candidate);
        }
    }
    return found;
}

void ConfigMigration::setCorruptConfigHandling(CorruptConfigHandling handling)
{
    s_corruptHandling.store(handling, std::memory_order_release);
}

namespace {

/// Write the current version into @p jsonPath when it still is a file of that version without the line.
void stampCurrentVersion(const QString& jsonPath)
{
    const auto lock = PhosphorFsLoader::FileLock::acquire(jsonPath);
    auto root = PhosphorFsLoader::readSettingsFile(jsonPath);
    if (lock.isLocked() && root && ConfigMigration::isCurrentWithoutVersion(*root)) {
        root->insert(ConfigKeys::versionKey(), ConfigSchemaVersion);
        (void)PhosphorConfig::JsonBackend::writeJsonAtomically(jsonPath, *root);
    }
}

/// Whether settings still wait for their conversion after a try that failed. Not for a config.json that cannot be read.
bool isConversionWaiting()
{
    const QString jsonPath = ConfigDefaults::configFilePath();
    const bool exists = QFile::exists(jsonPath);
    const auto root = PhosphorFsLoader::readSettingsFile(jsonPath);
    if ((exists && !root) || PhosphorEngineRuntime::isConfigReadOnly(jsonPath)) {
        return false;
    }
    const QJsonObject config = root.value_or(QJsonObject());
    return (exists && config.value(ConfigKeys::versionKey()).toInt(0) < ConfigSchemaVersion)
        || ConfigMigration::conversionIsDue(config);
}

} // namespace

bool ConfigMigration::ensureJsonConfig()
{
    // Process-level guard: migration is a one-shot operation. Once we've
    // confirmed the config is at the current schema version (or successfully
    // migrated it), skip the full file read + JSON parse on subsequent calls.
    // The editor reaches this function in its ctor path before the QML engine
    // starts, so shaving the disk read here keeps the startup hot path tight.
    // Uses acquire/release so a second caller observing `true` also observes
    // every write the first caller made (the atomic rename in
    // runMigrationChain / migrateIniToJson).
    if (s_migrated.load(std::memory_order_acquire)) {
        return true;
    }

    // Cross-process migration lock: an app starts multiple processes (daemon,
    // settings, editor) in parallel at session start, each of which calls
    // ensureJsonConfig in its own ctor path. Without this lock, two
    // concurrent starts can race the read-migrate-write sequence of
    // migrateIniToJson / runMigrationChain — the later writer silently
    // overwrites the earlier migration's output.
    //
    // QLockFile is an advisory flock-style lock that cleans up automatically
    // when the owning process exits (including crashes, via stale-lock
    // detection). 5-second stale window covers the real-world migration
    // cost; a genuinely hung peer won't starve us forever.
    //
    // QLockFile requires the lock file's parent directory to exist —
    // ensureJsonConfigImpl below also needs the directory for any write it
    // performs, so create it up front. Silently fail the mkpath and let
    // tryLock report the lock-creation failure as the primary error.
    const QString jsonPath = ConfigDefaults::configFilePath();
    QDir().mkpath(QFileInfo(jsonPath).absolutePath());
    QLockFile lock(jsonPath + QStringLiteral(".migrate.lock"));
    lock.setStaleLockTime(5000);
    if (!lock.tryLock(5000)) {
        // Couldn't acquire the lock within the timeout. The peer may have
        // completed successfully (in which case our next call will see
        // the current schema version and return early) — fall through and
        // let ensureJsonConfigImpl re-check the on-disk state. If the peer
        // is still running its migration when we proceed, both processes
        // race the read-migrate-write sequence; the later atomic-rename
        // wins, and session.json / assignments.json are written by both —
        // either survives, but a session-state inconsistency between them
        // is possible until the next save() reconciles.
        qWarning(
            "ConfigMigration: could not acquire migration lock within 5s — proceeding without lock; "
            "if the lock-holding peer is still migrating, the later atomic-rename wins");
    }

    // Re-read the on-disk file under the lock. `ensureJsonConfigImpl`
    // short-circuits when the file is already at the current schema
    // version (its "Already at OR above current version" branch),
    // sparing the parse + migration work we'd otherwise duplicate
    // against a peer who completed its own migration while we were
    // waiting on the lock. The s_migrated flag at the top of this
    // function only catches the same-process case; cross-process
    // peers reach the version-check inside Impl.
    adoptPreviousLocations();
    s_failedConversion.clear();
    s_waitsForRepair = false;
    const bool ok = !s_isMoveIncomplete && ensureJsonConfigImpl();
    const auto unconverted =
        ok ? std::nullopt : std::optional(PhosphorFsLoader::readSettingsFile(jsonPath).value_or(QJsonObject()));
    s_isUnversionedConfigOld =
        unconverted && !unconverted->isEmpty() && !unconverted->contains(ConfigKeys::versionKey());
    if (ok) {
        s_migrated.store(true, std::memory_order_release);
    }
    s_isConversionWaiting = !ok && s_failedConversion.isEmpty() && isConversionWaiting();
    return ok;
}

bool ConfigMigration::ensureJsonConfigWithRetries(std::chrono::milliseconds pause)
{
    // Another program can hold the lock of a file for a moment.
    for (int retry = 0; !ensureJsonConfig(); ++retry) {
        if (retry == 2 || !s_isConversionWaiting || s_waitsForRepair) {
            return false;
        }
        QThread::sleep(pause);
    }
    return true;
}

bool ConfigMigration::ensureJsonConfigImpl()
{
    const QString jsonPath = ConfigDefaults::configFilePath();
    if (QFile::exists(jsonPath)) {
        QFile f(jsonPath);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            // The backend cannot read it either, and keeps from writing to it.
            qWarning("ConfigMigration: could not open %s for reading: %s", qPrintable(jsonPath),
                     qPrintable(f.errorString()));
            return false;
        }
        const auto root = PhosphorFsLoader::parseSettings(f.readAll());
        f.close();
        if (root) {
            const int version = root->value(ConfigKeys::versionKey()).toInt(0);
            if (isCurrentWithoutVersion(*root)) {
                // Old assignments that still wait are no reason to convert this file. The finalizers take them.
                stampCurrentVersion(jsonPath);
                // Another program can also have written it.
                const auto now = PhosphorFsLoader::readSettingsFile(jsonPath);
                if (!now || now->value(ConfigKeys::versionKey()).toInt(0) < ConfigSchemaVersion) {
                    // The file applies, and the next save writes the version.
                    qWarning("ConfigMigration: could not write the version into %s", qPrintable(jsonPath));
                    return true;
                }
                qInfo("ConfigMigration: %s had no version. Its names are those of version %d.", qPrintable(jsonPath),
                      ConfigSchemaVersion);
                // The chain does this too, and a real file of an older version can have only names that are still used.
                finalizeV8MotionImport(jsonPath);
                return runFilesystemFinalizers(jsonPath);
            }
            if (version < ConfigSchemaVersion) {
                // Pre-flight the legacy sidecar BEFORE the chain runs
                // — a malformed assignments.json must abort the
                // migration without bumping the on-disk _version
                // stamp, so the user's next run can re-attempt the
                // conversion against the (now-quarantined) corrupt
                // input after they repair it. (B5 data-loss fix.)
                // Rules that are converted already need nothing from it, and
                // the finalizer retires it.
                const QString rulesPath = ConfigDefaults::rulesFilePath();
                const bool hasRules = rulesFileLoads(rulesPath)
                    || (!QFile::exists(rulesPath)
                        && rulesFileLoads(QFileInfo(rulesPath).absolutePath() + QStringLiteral("/windowrules.json")));
                if (!hasRules && !prevalidateLegacyAssignmentsFile(legacyAssignmentsFilePath())) {
                    return false;
                }
                // The live config on this machine, which is the one
                // document whose loose files are its own.
                if (!runMigrationChain(jsonPath, ExternalImports::Enabled)) {
                    return false;
                }
                // The runner also returns true when a step stopped the
                // chain, because the step could not write its own file.
                const auto migrated = PhosphorFsLoader::readSettingsFile(jsonPath);
                if (!migrated || migrated->value(ConfigKeys::versionKey()).toInt(0) < ConfigSchemaVersion) {
                    qWarning("ConfigMigration: the migration of %s stopped at an old version", qPrintable(jsonPath));
                    return false;
                }
                // The v3→v4 chain step stamps _version and stashes
                // disable-list, animation-rules, snap-exclusion, and
                // animation-exclusion data under the four `_v4*Stash`
                // root keys. The multi-step finalizer (reading
                // assignments.json + the four stashes, writing
                // rules.json + quicklayouts.json, stripping the
                // stash keys, retiring assignments.json) happens
                // here, after the chain. Idempotent — safe to always run.
                return runFilesystemFinalizers(jsonPath);
            }
            // Already at OR above current version — finalizeV4Conversion's
            // cleanup-only branch runs idempotently: it strips any leftover
            // assignments.json artifacts or `_v4*Stash` keys that a prior
            // crash may have left behind (and prunes the retired
            // provider-default rule from rules.json), a no-op once clean.
            // The v11 capture-overlay seed retries here while its
            // marker is left.
            return runFilesystemFinalizers(jsonPath);
        }

        // Always back up a file that does not parse to .corrupt.bak. An empty
        // one too, so that it does not disappear without a message. Whether or
        // not an INI exists to re-migrate from, the user may want to recover
        // hand-made edits from the corrupt JSON (a parse error can be one stray
        // character in an otherwise valid file). Asymmetric "rename if no INI,
        // silent rm if INI exists" was a trap.
        if (leavesFaultyFiles()) {
            qWarning("ConfigMigration: %s does not parse — leaving it in place for the user to repair",
                     qPrintable(jsonPath));
            return false;
        }
        const QString corruptBak = uniqueQuarantinePath(jsonPath + QStringLiteral(".corrupt.bak"));
        bool repaired = false;
        {
            // Another program can repair the file between the read and the move.
            const auto lock = PhosphorFsLoader::FileLock::acquire(jsonPath);
            if (!lock.isLocked()) {
                qWarning("ConfigMigration: cannot lock %s. The next start continues.", qPrintable(jsonPath));
                return false;
            }
            repaired = PhosphorFsLoader::readSettingsFile(jsonPath).has_value();
            if (!repaired && !QFile::rename(jsonPath, corruptBak)) {
                qWarning("ConfigMigration: failed to rename corrupt JSON to %s — leaving it in place",
                         qPrintable(corruptBak));
                return false;
            }
        }
        if (repaired) {
            return ensureJsonConfigImpl();
        }
        const QString iniPath = legacyConfigFilePath();
        const bool hasIni = QFile::exists(iniPath);
        if (hasIni) {
            s_configReplacedByIni = root.error();
        } else {
            s_fileMessages.append(PhosphorFsLoader::settingsFileMessage(jsonPath, root.error(),
                                                                        PhosphorFsLoader::SettingsFallback::Defaults));
            qWarning(
                "ConfigMigration: corrupt JSON config moved to %s — no INI to re-migrate from, "
                "using defaults",
                qPrintable(corruptBak));
            // The chain never ran on this path, so the v8 import has to be
            // driven directly — see finalizeV8MotionImport.
            finalizeV8MotionImport(jsonPath);
            return runFilesystemFinalizers(jsonPath);
        }
        qWarning("ConfigMigration: corrupt JSON config moved to %s — re-migrating from INI", qPrintable(corruptBak));
        // Fall through to the INI migration path below.
    }

    const QString iniPath = legacyConfigFilePath();
    if (!QFile::exists(iniPath)) {
        // Fresh install — no old config to migrate. Still run all four finalizers: the v4 one folds a
        // stray assignments.json from a partial earlier conversion into
        // rules.json rather than leaving it orphaned, the v8 motion one recovers
        // per-event timing files the chain never got to look at, the v8
        // overlay one lifts a layout-settings sidecar left behind by a partial
        // run, and the v11 one adds the premade capture-overlay rules.
        finalizeV8MotionImport(jsonPath);
        return runFilesystemFinalizers(jsonPath);
    }

    qInfo("ConfigMigration: migrating %s → %s", qPrintable(iniPath), qPrintable(jsonPath));

    if (!migrateIniToJson(iniPath, jsonPath, ExternalImports::Enabled)) {
        qWarning("ConfigMigration: migration failed — old config preserved at %s", qPrintable(iniPath));
        return false;
    }

    const QString bakPath = iniPath + QStringLiteral(".bak");
    if (QFile::exists(bakPath)) {
        QFile::remove(bakPath);
    }
    if (!QFile::rename(iniPath, bakPath)) {
        qWarning("ConfigMigration: could not rename %s to %s", qPrintable(iniPath), qPrintable(bakPath));
    }

    qInfo("ConfigMigration: migration complete");
    // The in-memory chain above ran through migrateV4ToV5 up to
    // migrateV11ToV12 — pure config→config transforms (v5 folds the per-mode
    // appearance/gap values into the unified "Windows" / "Gaps" groups; v6
    // converts the snapping zone colors to theme-fallback strings; v7
    // renames the placement animation nodes; v8 only stamps the version; v9
    // turns JSON-encoded structured values native; v10 removes the retired
    // rendering backend key; v11 only leaves the capture-overlay marker;
    // v12 turns the style of the displays into a switch), so
    // the filesystem-touching finalizers run here: finalizeV4Conversion
    // (which also adopts a legacy windowrules.json as rules.json and prunes
    // the retired provider-default rule), the v8 overlay-shader sidecar
    // lift and the v11 capture-overlay seed.
    return runFilesystemFinalizers(jsonPath);
}

void ConfigMigration::resetMigrationGuardForTesting()
{
    s_migrated.store(false, std::memory_order_release);
    s_isUnversionedConfigOld = false;
    s_isMoveIncomplete = false;
}

QString ConfigMigration::legacyConfigFilePath()
{
    // The single-file INI the v1 config lived in, beside 3.x's own config
    // directory at the config root. Only the migration chain reads it, once.
    QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (dir.isEmpty()) {
        dir = QDir::homePath() + QStringLiteral("/.config");
    }
    return dir + QLatin1Char('/') + PhosphorPaths::appDirectoryName() + QStringLiteral("rc");
}

bool ConfigMigration::conversionIsDue(const QJsonObject& config)
{
    // Nothing can convert a file that is read-only, and no save can hide it. Its known keys apply.
    if (PhosphorEngineRuntime::isConfigReadOnly(ConfigDefaults::configFilePath())) {
        return false;
    }
    if (s_isUnversionedConfigOld && !config.isEmpty() && !config.contains(ConfigKeys::versionKey())
        && !isCurrentWithoutVersion(config)) {
        return true;
    }
    if (config.isEmpty() && !QFile::exists(ConfigDefaults::configFilePath())
        && (s_isMoveIncomplete || !settingsWithoutConfig().isEmpty())) {
        return true;
    }
    // finalizeV4Conversion makes rules.json of these, and removes them after it. A rules.json that does not load is not
    // asked for here: the store does not write over it.
    if (QFile::exists(ConfigDefaults::rulesFilePath())) {
        return false;
    }
    const QString assignments = legacyAssignmentsFilePath();
    return QFile::exists(assignments)
        || QFile::exists(QFileInfo(assignments).absolutePath() + QStringLiteral("/windowrules.json"))
        || std::ranges::any_of(std::array{kV4DisableStashKey(), kV4AnimationRulesStashKey(), kV4ExclusionStashKey(),
                                          kV4AnimationExclusionStashKey()},
                               [&config](const QString& key) {
                                   return config.contains(key);
                               });
}

// ── INI → JSON ──────────────────────────────────────────────────────────────

bool ConfigMigration::migrateIniToJson(const QString& iniPath, const QString& jsonPath, ExternalImports imports)
{
    // The read below gives the same for an empty file and for one that it cannot open.
    if (QFile ini(iniPath); !ini.open(QIODevice::ReadOnly)) {
        qWarning("ConfigMigration: cannot read %s: %s. The conversion waits.", qPrintable(iniPath),
                 qPrintable(ini.errorString()));
        return false;
    }
    const QMap<QString, QVariant> flatMap = PhosphorConfig::QSettingsBackend::readConfigFromDisk(iniPath);
    if (flatMap.isEmpty()) {
        qInfo("ConfigMigration: old config is empty — writing minimal JSON to complete migration");
    }

    QJsonObject root = iniMapToJson(flatMap);
    // INI migration produces v1 format; the chain upgrades to current version.
    // Stamping v1 means EVERY step runs, including the import-bearing ones, so
    // a foreign INI must say so — see the ExternalImports doc.
    root[ConfigKeys::versionKey()] = 1;
    runMigrationChainInMemory(root, imports);

    // Verify the chain ran to completion before persisting. The v1→v2
    // step has side-effect writes (session.json, assignments.json) and
    // SKIPS its version bump when those fail — see migrateV1ToV2's
    // `allSideEffectsSucceeded` guard. Without this check, a failed
    // side-effect write would write a v1-stamped, partially-mutated
    // JSON to disk; `ensureJsonConfigImpl` would then rename the
    // original INI to `.bak` and finalizeV4Conversion would proceed
    // against the half-migrated root — silently losing both the
    // original INI and most of the v1 groups. Stricter than
    // `MigrationRunner::runOnFile` above: `runOnFile` persists any
    // advance (it only short-circuits when `newVersion == oldVersion`),
    // but the INI→JSON path refuses any partial advance below
    // `ConfigSchemaVersion` because the INI source is about to be
    // renamed to `.bak` and a half-migrated root would be unrecoverable.
    const int finalVersion = root.value(ConfigKeys::versionKey()).toInt(0);
    if (finalVersion < ConfigSchemaVersion) {
        qWarning(
            "ConfigMigration::migrateIniToJson: chain did not advance to v%d (stopped at v%d) — "
            "refusing disk write to avoid persisting a partially-migrated root",
            ConfigSchemaVersion, finalVersion);
        return false;
    }

    // As runMigrationChain() does it.
    const auto lock = PhosphorFsLoader::FileLock::acquire(jsonPath);
    return lock.isLocked()
        && PhosphorConfig::JsonBackend::writeJsonAtomically(jsonPath, withoutMigrationMistakes(root));
}

QJsonObject ConfigMigration::iniMapToJson(const QMap<QString, QVariant>& flatMap)
{
    QJsonObject root;

    const QString renderingGroup = LegacyConfigKeys::v1RenderingGroup();
    const QString generalGroup = ConfigDefaults::generalGroup();
    const QString renderingKey = LegacyConfigKeys::v1RenderingBackendKey();
    const QString PerScreenKeyStr = PerScreenPathResolver::perScreenKey();

    for (auto it = flatMap.constBegin(); it != flatMap.constEnd(); ++it) {
        const QString& flatKey = it.key();
        const QVariant& value = it.value();

        const int slashIdx = flatKey.indexOf(QLatin1Char('/'));
        if (slashIdx < 0) {
            // Root-level INI key (ungrouped). Route RenderingBackend to its own group.
            if (flatKey == renderingKey) {
                QJsonObject rendering = root.value(renderingGroup).toObject();
                rendering[flatKey] = convertValue(flatKey, value);
                root[renderingGroup] = rendering;
            } else {
                QJsonObject general = root.value(generalGroup).toObject();
                general[flatKey] = convertValue(flatKey, value);
                root[generalGroup] = general;
            }
            continue;
        }

        const QString groupPart = flatKey.left(slashIdx);
        const QString keyPart = flatKey.mid(slashIdx + 1);

        // QSettings maps ungrouped keys AND [General]-grouped keys identically,
        // so RenderingBackend may appear as either a root key (handled above) or
        // as "General/RenderingBackend". Route it to the Rendering group either way.
        if (groupPart == generalGroup && keyPart == renderingKey) {
            QJsonObject rendering = root.value(renderingGroup).toObject();
            rendering[keyPart] = convertValue(keyPart, value);
            root[renderingGroup] = rendering;
            continue;
        }

        // Check for known per-screen group patterns: ZoneSelector:*, AutotileScreen:*, SnappingScreen:*
        // Other colon-containing groups (e.g., Assignment:ScreenId:Desktop:1) are regular groups.
        if (PerScreenPathResolver::isPerScreenPrefix(groupPart)) {
            const int colonIdx = groupPart.indexOf(QLatin1Char(':'));
            const QString prefix = groupPart.left(colonIdx);
            const QString screenId = groupPart.mid(colonIdx + 1);
            const QString category = PerScreenPathResolver::prefixToCategory(prefix);

            QJsonObject perScreen = root.value(PerScreenKeyStr).toObject();
            QJsonObject cat = perScreen.value(category).toObject();
            QJsonObject screen = cat.value(screenId).toObject();
            screen[keyPart] = convertValue(keyPart, value);
            cat[screenId] = screen;
            perScreen[category] = cat;
            root[PerScreenKeyStr] = perScreen;
        } else {
            // Regular group: Group/Key
            QJsonObject groupObj = root.value(groupPart).toObject();
            groupObj[keyPart] = convertValue(keyPart, value);
            root[groupPart] = groupObj;
        }
    }

    return root;
}

QJsonValue ConfigMigration::convertValue(const QString& keyName, const QVariant& value)
{
    const QString s = value.toString();

    // Already a typed bool from INI reader
    if (value.typeId() == QMetaType::Bool) {
        return QJsonValue(value.toBool());
    }

    // Type detection priority (order matters):
    //   1. Boolean strings ("true"/"false")
    //   2. JSON arrays/objects (trigger lists, per-algorithm settings)
    //   3. Comma-separated integers 0-255 on a color-shaped key → hex
    //      (content heuristic alone is ambiguous — a layout-order list like
    //      "1,2,3" also matches, so gate on the key name to avoid false
    //      positives)
    //   4. Plain integers
    //   5. Doubles (only if contains '.' to avoid "0" → 0.0)
    //   6. Fallback: keep as string

    // Boolean strings
    if (s.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0) {
        return QJsonValue(true);
    }
    if (s.compare(QLatin1String("false"), Qt::CaseInsensitive) == 0) {
        return QJsonValue(false);
    }

    // Try JSON (triggers, per-algorithm settings)
    if (!s.isEmpty() && (s.front() == QLatin1Char('[') || s.front() == QLatin1Char('{'))) {
        QJsonParseError err;
        QJsonDocument doc = QJsonDocument::fromJson(s.toUtf8(), &err);
        if (err.error == QJsonParseError::NoError) {
            if (doc.isArray()) {
                return QJsonValue(doc.array());
            }
            if (doc.isObject()) {
                return QJsonValue(doc.object());
            }
        }
    }

    // Color in r,g,b or r,g,b,a format → convert to hex.
    //
    // The old code applied this conversion to ANY comma-separated list of
    // 3–4 ints in 0..255, which corrupts settings whose wire format happens
    // to match — e.g. a layout-order like "1,2,3". Require the key to look
    // like a color key (ends with "Color") before converting.
    //
    // Every v1 color key in the config follows this convention:
    //   HighlightColor / InactiveColor / BorderColor / LabelFontColor /
    //   AutotileBorderColor / AutotileInactiveBorderColor.
    if (keyName.endsWith(QLatin1String("Color")) && s.contains(QLatin1Char(','))) {
        const QStringList parts = s.split(QLatin1Char(','));
        if (parts.size() >= 3 && parts.size() <= 4) {
            bool allNumeric = true;
            QList<int> components;
            for (const QString& part : parts) {
                bool ok = false;
                int v = part.trimmed().toInt(&ok);
                if (!ok || v < 0 || v > 255) {
                    allNumeric = false;
                    break;
                }
                components.append(v);
            }
            if (allNumeric && components.size() >= 3) {
                int a = (components.size() >= 4) ? components[3] : 255;
                QColor c(components[0], components[1], components[2], a);
                return QJsonValue(c.name(QColor::HexArgb));
            }
        }
    }

    // Any other comma-containing value is kept verbatim — comma-separated
    // lists (layout order, exclusion apps, locked screens) round-trip as
    // strings and get parsed by their respective setters.
    if (s.contains(QLatin1Char(','))) {
        return QJsonValue(s);
    }

    // Try integer
    {
        bool ok = false;
        int intVal = s.toInt(&ok);
        if (ok) {
            return QJsonValue(intVal);
        }
    }

    // Try double (but only if it has a decimal point to avoid converting "0" → 0.0)
    if (s.contains(QLatin1Char('.'))) {
        bool ok = false;
        double dblVal = s.toDouble(&ok);
        if (ok) {
            return QJsonValue(dblVal);
        }
    }

    // Default: keep as string
    return QJsonValue(s);
}

} // namespace PlasmaZones
