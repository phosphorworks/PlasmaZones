// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

// What a settings module asks of the config history of PlasmaZones:
//  - The migration of an imported config file.
//  - The conversion of an imported legacy INI file.
//  - The migration of a settings profile.
// initPlasmaZonesHost() installs them in the ConfigMigrationHost of the engine runtime.

#include "config/configmigration.h"
#include "config/configmigration_v4detail.h"
#include "common/engineruntimenamespace.h"

#include <PhosphorEngineRuntime/ConfigKeys.h>
#include <PhosphorEngineRuntime/ConfigLogging.h>

#include <QByteArray>
#include <QFile>
#include <QJsonObject>
#include <QLatin1String>
#include <QSaveFile>
#include <QStringList>

#include <functional>
#include <iterator>

namespace PlasmaZones {

namespace {

/// The first schema version whose zone colors a child profile keeps.
constexpr int FirstUnambiguousZoneColorsVersion = 6;

/// The object at the nested path @p segments of @p root, or an empty object.
QJsonObject objectAt(const QJsonObject& root, const QStringList& segments)
{
    QJsonObject node = root;
    for (const QString& segment : segments) {
        node = node.value(segment).toObject();
    }
    return node;
}

/// Write @p value at the nested path @p segments of @p root. An empty
/// @p value removes the object, and each parent that it leaves empty.
void setObjectAt(QJsonObject& root, const QStringList& segments, const QJsonObject& value)
{
    if (segments.isEmpty()) {
        return;
    }
    const QString head = segments.constFirst();
    if (segments.size() == 1) {
        if (value.isEmpty()) {
            root.remove(head);
        } else {
            root.insert(head, value);
        }
        return;
    }
    QJsonObject child = root.value(head).toObject();
    setObjectAt(child, segments.mid(1), value);
    if (child.isEmpty()) {
        root.remove(head);
    } else {
        root.insert(head, child);
    }
}

/// Remove the zone colors of a pre-v6 child profile delta: the values of
/// `Snapping.Zones.Colors` and `Snapping.Zones.Labels/FontColor`. A group
/// under Colors is a group of its own and stays. The flat delta of the
/// profile file keeps it under its own name.
void dropAmbiguousZoneColors(QJsonObject& delta)
{
    const QStringList colorsPath{QStringLiteral("Snapping"), QStringLiteral("Zones"), QStringLiteral("Colors")};
    const QStringList labelsPath{QStringLiteral("Snapping"), QStringLiteral("Zones"), QStringLiteral("Labels")};
    const QLatin1String fontColorKey("FontColor");

    QJsonObject colors = objectAt(delta, colorsPath);
    QJsonObject labels = objectAt(delta, labelsPath);
    bool touchesZoneColors = labels.contains(fontColorKey);
    for (auto it = colors.constBegin(); it != colors.constEnd(); ++it) {
        if (!it.value().isObject()) {
            touchesZoneColors = true;
            break;
        }
    }
    if (!touchesZoneColors) {
        return;
    }
    qCWarning(lcConfig).nospace() << "A version " << delta.value(ConfigKeys::versionKey()).toInt()
                                  << " child profile overrides zone colors. Whether they are palette snapshots or "
                                     "picks depends on its parents. The color entries are dropped, and the profile "
                                     "takes the colors of its parent.";
    for (auto it = colors.begin(); it != colors.end();) {
        it = it.value().isObject() ? std::next(it) : colors.erase(it);
    }
    labels.remove(fontColorKey);
    setObjectAt(delta, colorsPath, colors);
    setObjectAt(delta, labelsPath, labels);
}

/// Run @p convert, which can write its own assignments.json. One that cannot be read moves away first. When @p convert
/// fails, the file of the user goes back and still waits.
bool convertBesideAssignments(const std::function<bool()>& convert)
{
    const QString path = legacyAssignmentsFilePath();
    const bool existed = QFile::exists(path);
    QByteArray before;
    if (QFile file(path); file.open(QIODevice::ReadOnly)) {
        before = file.readAll();
    }
    const QString copy = setAsideBadAssignments();
    if (convert()) {
        return true;
    }
    if (!copy.isEmpty()) {
        QFile::remove(path);
        QFile::rename(copy, path);
    } else if (!existed) {
        QFile::remove(path);
    } else if (!before.isEmpty()) {
        QFile now(path);
        if (!now.open(QIODevice::ReadOnly) || now.readAll() != before) {
            QSaveFile file(path);
            if (!file.open(QIODevice::WriteOnly) || file.write(before) != before.size() || !file.commit()) {
                qCWarning(lcConfig) << "The import failed, and" << path << "has its assignments instead of yours";
            }
        }
    }
    return false;
}

} // namespace

bool ConfigMigration::migrateImportedConfig(const QString& configPath)
{
    // The finalize pass is paired with the chain, as at every other call
    // site. The v3 to v4 step only stashes the exclusion, assignment and
    // animation data under _v4* root keys. The finalize pass turns them
    // into rules.json and quicklayouts.json. Without it the next start strips
    // the stashes, and every imported assignment is gone.
    return convertBesideAssignments([&configPath] {
        return runMigrationChain(configPath, ExternalImports::Disabled) && finalizeV4Conversion(configPath);
    });
}

bool ConfigMigration::convertLegacyConfig(const QString& sourcePath, const QString& configPath)
{
    // An imported INI converts to version 1, so the chain runs every step,
    // the import-bearing ones too, on a file that is the sender's.
    return convertBesideAssignments([&] {
        return migrateIniToJson(sourcePath, configPath, ExternalImports::Disabled) && finalizeV4Conversion(configPath);
    });
}

bool ConfigMigration::migrateProfileDelta(QJsonObject& delta, bool hasParent)
{
    const int version = delta.value(ConfigKeys::versionKey()).toInt();
    // A pre-v6 child delta that touches the v5 zone colors cannot be
    // migrated alone. Whether its colors were palette snapshots or picks
    // depends on the UseSystem state of its parents. A root profile diffs
    // against the defaults, so its own delta holds the whole state.
    if (hasParent && version < FirstUnambiguousZoneColorsVersion) {
        dropAmbiguousZoneColors(delta);
    }
    // Disabled: the delta is not the live config. A step that reads the
    // filesystem would otherwise put the state of this machine into every
    // profile that it migrates.
    runMigrationChainInMemory(delta, ExternalImports::Disabled);
    return true;
}

} // namespace PlasmaZones
