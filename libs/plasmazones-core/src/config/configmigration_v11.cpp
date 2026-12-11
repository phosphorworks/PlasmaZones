// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "config/configmigration.h"
#include "common/engineruntimenamespace.h"

#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/ConfigKeys.h>
#include "config/configmigration_v4detail.h"
#include <PhosphorConfig/JsonBackend.h>
#include <PhosphorEngineRules/ActionTypes.h>
#include <PhosphorEngineRules/MatchFields.h>
#include <PhosphorRules/IdentityKey.h>
#include <PhosphorRules/MatchExpression.h>
#include <PhosphorRules/MatchTypes.h>
#include <PhosphorRules/Rule.h>
#include <PhosphorRules/RuleAction.h>
#include <PhosphorRules/RuleSet.h>

#include <QFile>
#include <QSet>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QUuid>

#include <algorithm>

namespace PlasmaZones {

// ── v10 → v11: the premade capture-overlay rules ────────────────────────────
//
// The region selectors of screenshot and screen-cast tools cover the screen
// for a moment, fullscreen, and belong to what is under them. With an own
// workspace for fullscreen windows turned on, each one opened a workspace of
// its own and moved the screen there (PlasmaZones#136). The premade rules
// below keep them out of the own workspaces with the ExcludeOwnWorkspace
// action. They are ordinary rules in rules.json, so the user can see, turn
// off, edit or delete each one in the rules settings.
//
// A fresh install and a v3 → v4 conversion seed them with the rest of the
// premade rules (finalizeV4Conversion). A config that is already converted
// gets them once, through this step: it leaves a stash key in the live config
// root, and seedCaptureOverlayRules, in the finalize pass, adds each rule
// that is not in rules.json and removes the key. A rule that the user deletes
// later does not come back, because the key is gone.
//
// Each rule matches on fields that the daemon answers (AppId, the window tag,
// IsFullscreen), because the daemon decides the own workspaces. WindowClass
// is not one of them (rules_admission.h).

namespace {

QString captureOverlayStashKey()
{
    return QStringLiteral("_v11CaptureOverlayRulesStash");
}

QUuid captureOverlayRuleId(const QString& name)
{
    // A namespace of its own, frozen: the ids must stay the same in every
    // build so that the seeding can tell a present rule from a missing one.
    static const QUuid ns(QStringLiteral("{3c6d2a1e-8f47-4b5a-9e21-7d0c4b6a1f38}"));
    return QUuid::createUuidV5(ns, PhosphorRules::Detail::encodeSegment(name));
}

PhosphorRules::Rule captureOverlayRule(const QString& key, const QString& name,
                                       const PhosphorRules::MatchExpression& match)
{
    PhosphorRules::Rule rule;
    rule.id = captureOverlayRuleId(key);
    rule.name = name;
    rule.enabled = true;
    // assignBandPrioritiesToZeroRules gives it its band priority.
    rule.priority = 0;
    rule.match = match;
    PhosphorRules::RuleAction action;
    action.type = QString(PhosphorEngineRules::ActionType::ExcludeOwnWorkspace);
    rule.actions.append(action);
    return rule;
}

} // namespace

QList<PhosphorRules::Rule> captureOverlayDefaultRules()
{
    using PhosphorRules::Field;
    using PhosphorRules::MatchExpression;
    using PhosphorRules::Operator;
    const auto appIs = [](const QString& appId) {
        return MatchExpression::makeLeaf(Field::AppId, Operator::Equals, appId);
    };
    const MatchExpression fullscreen = MatchExpression::makeLeaf(Field::IsFullscreen, Operator::Equals, true);
    return {
        // Spectacle gives its region selector (one fullscreen window on each
        // screen) the tag "region-editor", and no other window of it.
        captureOverlayRule(
            QStringLiteral("spectacle-region-editor"), QStringLiteral("Spectacle region selector"),
            MatchExpression::makeAll({appIs(QStringLiteral("org.kde.spectacle")),
                                      MatchExpression::makeLeaf(PhosphorEngineRules::MatchField::WindowTag,
                                                                Operator::Equals, QStringLiteral("region-editor"))})),
        // Flameshot sets no tag. Its capture window is its only fullscreen
        // one. The app id is "flameshot", or the name of its desktop file
        // when the compositor resolves that from the window class.
        captureOverlayRule(
            QStringLiteral("flameshot-capture"), QStringLiteral("Flameshot capture"),
            MatchExpression::makeAll({MatchExpression::makeAny({appIs(QStringLiteral("flameshot")),
                                                                appIs(QStringLiteral("org.flameshot.flameshot"))}),
                                      fullscreen})),
        // The region selector of the KDE screen-cast portal, which sets no
        // tag either. The portal's other windows are dialogs.
        captureOverlayRule(
            QStringLiteral("portal-region-selector"), QStringLiteral("Screen cast region selector"),
            MatchExpression::makeAll({appIs(QStringLiteral("org.freedesktop.impl.portal.desktop.kde")), fullscreen})),
    };
}

void appendCaptureOverlayDefaultRules(QList<PhosphorRules::Rule>& rules)
{
    const QList<PhosphorRules::Rule> defaults = captureOverlayDefaultRules();
    for (const PhosphorRules::Rule& rule : defaults) {
        const bool present = std::any_of(rules.cbegin(), rules.cend(), [&rule](const PhosphorRules::Rule& r) {
            return r.id == rule.id;
        });
        if (!present) {
            rules.append(rule);
        }
    }
}

void ConfigMigration::migrateV10ToV11(QJsonObject& root, bool liveConfig)
{
    // Defense-in-depth idempotency guard, mirroring the earlier steps.
    if (root.value(ConfigKeys::versionKey()).toInt(0) >= 11) {
        return;
    }
    // Only a marker: the rules live in rules.json, which this step cannot
    // reach. seedCaptureOverlayRules reads it in the finalize pass. A profile
    // delta gets no marker (see the declaration).
    if (liveConfig) {
        root.insert(captureOverlayStashKey(), true);
    }
    // Stamp the literal, not ConfigSchemaVersion.
    root[ConfigKeys::versionKey()] = 11;
}

bool ConfigMigration::seedCaptureOverlayRules(const QString& jsonPath)
{
    QFile file(jsonPath);
    if (!file.open(QIODevice::ReadOnly)) {
        return true; // no config: nothing was migrated
    }
    const QByteArray raw = file.readAll();
    file.close();
    // Steady state: the key is gone, so skip the parse.
    if (!raw.contains(captureOverlayStashKey().toLatin1())) {
        return true;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject() || !doc.object().contains(captureOverlayStashKey())) {
        return true;
    }

    const QString rulesPath = ConfigDefaults::rulesFilePath();
    // RuleSet refuses a timing action that still carries a curve, so a save
    // through it before the split would drop such actions. Keep the key until
    // the split has written.
    if (!splitTimingActionCurves(jsonPath)) {
        qWarning("ConfigMigration::seedCaptureOverlayRules: the timing curves of %s are not split, the rules wait",
                 qPrintable(rulesPath));
        return false;
    }
    // No store: the v4 finalizer quarantined one that did not load, or it
    // builds a new one (with these rules) on its next run. Keep the key, so
    // that a store the user puts back gets the rules too.
    if (!QFile::exists(rulesPath)) {
        return true;
    }
    auto setOpt = PhosphorRules::RuleSet::loadFromFile(rulesPath);
    if (!setOpt.has_value()) {
        // A store this build cannot load. Keep the key, so that the rules
        // are added once the store loads again.
        qWarning("ConfigMigration::seedCaptureOverlayRules: %s does not load, the rules wait", qPrintable(rulesPath));
        return true;
    }
    QList<PhosphorRules::Rule> missing;
    for (const PhosphorRules::Rule& rule : captureOverlayDefaultRules()) {
        if (!setOpt->ruleById(rule.id).has_value()) {
            missing.append(rule);
        }
    }
    if (!missing.isEmpty()) {
        // Give each rule the highest priority of its band that no rule of
        // the store holds, so that it ties none. The helper gives the top
        // of the band, which names the band.
        assignBandPrioritiesToZeroRules(missing);
        constexpr int kBandWidth = 100;
        QSet<int> used;
        for (const PhosphorRules::Rule& existing : setOpt->rules()) {
            used.insert(existing.priority);
        }
        for (PhosphorRules::Rule& rule : missing) {
            const int base = rule.priority - rule.priority % kBandWidth;
            int priority = base + kBandWidth - 1;
            while (priority > base && used.contains(priority)) {
                --priority;
            }
            rule.priority = priority;
            used.insert(priority);
        }
        for (const PhosphorRules::Rule& rule : std::as_const(missing)) {
            if (!setOpt->addRule(rule)) {
                qWarning("ConfigMigration::seedCaptureOverlayRules: the store refused the rule %s",
                         qPrintable(rule.name));
                return false;
            }
        }
        if (!setOpt->saveToFile(rulesPath)) {
            qWarning("ConfigMigration::seedCaptureOverlayRules: failed to write %s", qPrintable(rulesPath));
            return false;
        }
        qInfo("ConfigMigration::seedCaptureOverlayRules: added %lld rules to %s",
              static_cast<long long>(missing.size()), qPrintable(rulesPath));
    }
    QJsonObject root = doc.object();
    root.remove(captureOverlayStashKey());
    if (!PhosphorConfig::JsonBackend::writeJsonAtomically(jsonPath, root)) {
        qWarning("ConfigMigration::seedCaptureOverlayRules: failed to remove the stash key from %s",
                 qPrintable(jsonPath));
        return false;
    }
    return true;
}

} // namespace PlasmaZones
