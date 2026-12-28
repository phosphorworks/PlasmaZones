// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "kzonesimporter.h"
#include "common/hostsettings.h"
#include "config/configmigration.h"
#include "phosphor_i18n.h"

#include <PhosphorEngineRules/ActionParams.h>
#include <PhosphorEngineRules/ActionTypes.h>
#include <PhosphorEngineRuntime/ConfigBackends.h>
#include <PhosphorEngineRuntime/ConfigDefaults.h>
#include <PhosphorEngineRuntime/Constants.h>
#include <PhosphorRules/MatchExpression.h>
#include <PhosphorRules/MatchTypes.h>
#include <PhosphorRules/Rule.h>
#include <PhosphorRules/RuleAction.h>
#include <PhosphorRules/RuleStore.h>
#include <PhosphorZones/Layout.h>
#include <PhosphorZones/LayoutRegistry.h>
#include <PhosphorZones/LayoutUtils.h>
#include <PhosphorZones/ZoneJsonKeys.h>

#include <QFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QLatin1String>
#include <QList>
#include <QPair>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QString>
#include <QStringLiteral>
#include <QUuid>
#include <QtGlobal>

#include <memory>

namespace PlasmaZones::KZonesImporter {

constexpr auto kKwinrcGroup = "Script-kzones";
constexpr auto kLayoutsJsonKey = "layoutsJson";

namespace {
QString kwinrcPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/kwinrc");
}
} // namespace

bool hasKZonesConfig()
{
    QSettings kwinrc(kwinrcPath(), QSettings::IniFormat);
    kwinrc.beginGroup(QLatin1String(kKwinrcGroup));
    const bool has = kwinrc.contains(QLatin1String(kLayoutsJsonKey))
        && !kwinrc.value(QLatin1String(kLayoutsJsonKey)).toString().trimmed().isEmpty();
    kwinrc.endGroup();
    return has;
}

ImportResult importFromKwinrc()
{
    QSettings kwinrc(kwinrcPath(), QSettings::IniFormat);
    kwinrc.beginGroup(QLatin1String(kKwinrcGroup));
    const QString jsonStr = kwinrc.value(QLatin1String(kLayoutsJsonKey)).toString();
    kwinrc.endGroup();

    if (jsonStr.isEmpty()) {
        return {0, PhosphorI18n::tr("No KZones configuration found in kwinrc"), QString()};
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonStr.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isArray()) {
        return {0, PhosphorI18n::tr("Failed to parse KZones layoutsJson: %1").arg(parseError.errorString()), QString()};
    }

    ImportResult result = importLayouts(doc.array());
    if (result.imported > 0) {
        // Two sources rather than "layout(s)": Qt's plural tr() falls back to
        // the single source verbatim when untranslated, so a combined form
        // reads "layout(s)" to every English user. Both arms keep %n.
        result.message = result.imported == 1
            ? PhosphorI18n::tr("Imported %n layout from KZones", nullptr, result.imported)
            : PhosphorI18n::tr("Imported %n layouts from KZones", nullptr, result.imported);
    } else if (result.message.isEmpty()) {
        result.message = PhosphorI18n::tr("No layouts found in KZones configuration");
    }
    return result;
}

ImportResult importFromFile(const QString& filePath)
{
    if (filePath.isEmpty()) {
        return {0, PhosphorI18n::tr("No file path specified"), QString()};
    }

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return {0, PhosphorI18n::tr("Could not open file: %1").arg(filePath), QString()};
    }

    QByteArray data = file.readAll();
    file.close();
    // Strip UTF-8 BOM if present (common in Windows-edited files).
    if (data.startsWith("\xEF\xBB\xBF")) {
        data.remove(0, 3);
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        return {0, PhosphorI18n::tr("Failed to parse KZones JSON: %1").arg(parseError.errorString()), QString()};
    }

    QJsonArray array;
    if (doc.isArray()) {
        array = doc.array();
    } else if (doc.isObject()) {
        // Single layout object — wrap in array.
        array.append(doc.object());
    } else {
        return {0, PhosphorI18n::tr("KZones file does not contain a JSON array or object"), QString()};
    }

    ImportResult result = importLayouts(array);
    if (result.imported > 0) {
        result.message = result.imported == 1
            ? PhosphorI18n::tr("Imported %n layout from KZones file", nullptr, result.imported)
            : PhosphorI18n::tr("Imported %n layouts from KZones file", nullptr, result.imported);
    } else if (result.message.isEmpty()) {
        result.message = PhosphorI18n::tr("No valid layouts found in file");
    }
    return result;
}

ImportResult importLayouts(const QJsonArray& kzonesArray)
{
    ImportResult result;
    if (kzonesArray.isEmpty()) {
        return result;
    }

    // This store has no Settings that would hold its rules. A rules.json made here would look like the result of the
    // conversion.
    const QString configPath = plasmaZonesConfigFilePath();
    const auto config = PhosphorEngineRuntime::createConfigBackend(configPath);
    const auto* const json = dynamic_cast<const PhosphorConfig::JsonBackend*>(config.get());
    if ((json != nullptr && json->waitsForConversion()) || ConfigMigration::conversionIsDue({})) {
        result.message =
            PhosphorI18n::tr("Your old settings could not be converted yet. Log out and log in again to try again.");
        return result;
    }

    // Write imported layouts and app-to-zone rules directly to disk through
    // LayoutRegistry and RuleStore (advisory-locked atomic saves). The running
    // daemon watches both the layouts directory and rules.json, and offline
    // imports work with no daemon running and zero blocking wire calls.
    PhosphorRules::RuleStore ruleStore(PhosphorEngineRuntime::ConfigDefaults::rulesFilePathBeside(configPath));
    PhosphorZones::LayoutRegistry layoutRegistry(&ruleStore, PhosphorEngineRuntime::ConfigDefaults::layoutsSubdir());
    layoutRegistry.setLiveReload(false);
    layoutRegistry.loadLayouts();

    for (const QJsonValue& layoutVal : kzonesArray) {
        if (!layoutVal.isObject()) {
            continue;
        }

        const QJsonObject kzLayout = layoutVal.toObject();

        // Build PlasmaZones layout JSON.
        QString layoutName = PhosphorEngineRuntime::clampName(
            kzLayout[QStringLiteral("name")].toString(QStringLiteral("Imported Layout")).trimmed());
        if (layoutName.isEmpty()) {
            layoutName = QStringLiteral("Imported Layout");
        }

        QJsonObject pLayout;
        pLayout[QLatin1String(::PhosphorZones::ZoneJsonKeys::Id)] = QUuid::createUuid().toString(QUuid::WithBraces);
        pLayout[QLatin1String(::PhosphorZones::ZoneJsonKeys::Name)] = layoutName;
        pLayout[QLatin1String(::PhosphorZones::ZoneJsonKeys::Description)] = QStringLiteral("Imported from KZones");
        pLayout[QLatin1String(::PhosphorZones::ZoneJsonKeys::ShowZoneNumbers)] = true;

        const int padding = kzLayout[QStringLiteral("padding")].toInt(0);
        if (padding > 0) {
            pLayout[QLatin1String(::PhosphorZones::ZoneJsonKeys::ZonePadding)] = padding;
        }

        // Convert zones — skip layouts with no zones.
        const QJsonArray kzZones = kzLayout[QStringLiteral("zones")].toArray();
        if (kzZones.isEmpty()) {
            continue;
        }

        QJsonArray pZones;
        // app class -> 1-based zone number. The per-layout appRules concept was
        // retired; these become SnapToZone rules after the layout is created.
        // Keep deterministic source order while deduplicating first-zone-wins.
        QList<QPair<QString, int>> appToZone;
        QSet<QString> seenApps;

        for (int i = 0; i < kzZones.size(); ++i) {
            const QJsonObject kzZone = kzZones[i].toObject();

            // Convert 0-100 percentage to 0.0-1.0, clamped to valid range.
            const double x = qBound(0.0, kzZone[QStringLiteral("x")].toDouble(0) / 100.0, 1.0);
            const double y = qBound(0.0, kzZone[QStringLiteral("y")].toDouble(0) / 100.0, 1.0);
            const double w = qBound(0.0, kzZone[QStringLiteral("width")].toDouble(50) / 100.0, 1.0);
            const double h = qBound(0.0, kzZone[QStringLiteral("height")].toDouble(100) / 100.0, 1.0);

            // Skip zero-area zones.
            if (w <= 0.0 || h <= 0.0) {
                continue;
            }

            // Use contiguous numbering (skipped zones don't leave gaps).
            const int zoneNum = pZones.size() + 1;

            QJsonObject pZone;
            pZone[QLatin1String(::PhosphorZones::ZoneJsonKeys::Id)] = QUuid::createUuid().toString(QUuid::WithBraces);
            pZone[QLatin1String(::PhosphorZones::ZoneJsonKeys::ZoneNumber)] = zoneNum;
            // The editor's default zone name (ZoneManager), so an imported
            // zone reads like one drawn there, in the user's language.
            pZone[QLatin1String(::PhosphorZones::ZoneJsonKeys::Name)] =
                PhosphorEngineRuntime::clampName(PhosphorI18n::tr("Zone %1").arg(zoneNum));

            QJsonObject relGeo;
            relGeo[QLatin1String(::PhosphorZones::ZoneJsonKeys::X)] = x;
            relGeo[QLatin1String(::PhosphorZones::ZoneJsonKeys::Y)] = y;
            relGeo[QLatin1String(::PhosphorZones::ZoneJsonKeys::Width)] = w;
            relGeo[QLatin1String(::PhosphorZones::ZoneJsonKeys::Height)] = h;
            pZone[QLatin1String(::PhosphorZones::ZoneJsonKeys::RelativeGeometry)] = relGeo;

            pZones.append(pZone);

            // Collect per-zone applications as app->zone pairs.
            const QJsonArray apps = kzZone[QStringLiteral("applications")].toArray();
            for (const QJsonValue& appVal : apps) {
                const QString appClass = appVal.toString().trimmed();
                if (!appClass.isEmpty() && !seenApps.contains(appClass)) {
                    seenApps.insert(appClass);
                    appToZone.append({appClass, zoneNum});
                }
            }
        }

        if (pZones.isEmpty()) {
            continue;
        }

        pLayout[QLatin1String(::PhosphorZones::ZoneJsonKeys::Zones)] = pZones;

        if (!PhosphorZones::LayoutRegistry::isLayoutJsonValid(pLayout, QStringLiteral("KZones import"))) {
            continue;
        }

        PhosphorZones::LayoutUtils::reissueTakenZoneIds(pLayout, layoutRegistry.layouts());
        std::unique_ptr<PhosphorZones::Layout> parsed(PhosphorZones::Layout::fromJson(pLayout));
        if (!parsed) {
            continue;
        }
        if (layoutRegistry.layoutById(parsed->id())) {
            parsed.reset(parsed->clone());
        }

        const PhosphorZones::Layout* const saved = layoutRegistry.addSavedLayout(std::move(parsed));
        if (!saved) {
            continue;
        }

        const QString newId = saved->id().toString();
        if (!newId.isEmpty()) {
            ++result.imported;
            if (result.pendingSelectLayoutId.isEmpty()) {
                result.pendingSelectLayoutId = newId;
            }

            // The KZones per-zone app assignments become SnapToZone window
            // rules (the per-layout appRules concept was retired): one rule
            // per app, `AppId appIdMatches <appClass> -> SnapToZone [zone]`.
            // AppId / AppIdMatches matches the daemon placement path (which
            // resolves on appId; windowClass is not tracked daemon-side, so a
            // WindowClass leaf would never fire) and the retired matchAppRule's
            // segment-aware semantics.
            namespace PWR = PhosphorRules;
            for (const auto& [appClass, zoneNum] : std::as_const(appToZone)) {
                PWR::Rule rule;
                rule.id = QUuid::createUuid();
                rule.enabled = true;
                rule.priority = 0;
                rule.match = PWR::MatchExpression::makeLeaf(PWR::Field::AppId, PWR::Operator::AppIdMatches, appClass);
                PWR::RuleAction action;
                action.type = QString(PhosphorEngineRules::ActionType::SnapToZone);
                QJsonObject params;
                params.insert(QString(PhosphorEngineRules::ActionParam::Zones), QJsonArray{zoneNum});
                action.params = params;
                rule.actions.append(action);
                if (!ruleStore.addRule(rule)) {
                    qWarning(
                        "KZonesImporter: failed to add SnapToZone rule for app '%s' (zone %d); the layout "
                        "imported but this app-to-zone assignment was dropped.",
                        qPrintable(appClass), zoneNum);
                }
            }
        }
    }

    return result;
}

} // namespace PlasmaZones::KZonesImporter
