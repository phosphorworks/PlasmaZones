// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "config/configmigration.h"
#include "common/engineruntimenamespace.h"
#include "config/legacyconfigkeys.h"

#include <PhosphorEngineRuntime/ConfigKeys.h>

#include <QJsonObject>
#include <QJsonValue>
#include <QString>

namespace PlasmaZones {

// ── v11 → v12: the style of the displays becomes a switch ──────────────────
//
// The displays have one style, so Snapping.Effects.OsdStyle (0 None, 1 Text,
// 2 Preview) has only one choice left: displays or no displays. A user who
// had None keeps a screen with no displays.
//
// The groups and keys are frozen in legacyconfigkeys.h, so that a later schema
// change cannot retarget this step.

namespace {
/// Whether the released reader took @p style as "None". It accepted a number in
/// a string, and it cut the fraction of a number. It read each other value that
/// is no style as the default, "Preview".
bool isNone(const QJsonValue& style)
{
    if (style.isString()) {
        bool ok = false;
        return style.toString().toInt(&ok) == 0 && ok;
    }
    const double number = style.toDouble(-1);
    return number > -1 && number < 1;
}
} // namespace

void ConfigMigration::migrateV11ToV12(QJsonObject& root)
{
    // Defense-in-depth idempotency guard, mirroring the earlier steps.
    if (root.value(ConfigKeys::versionKey()).toInt(0) >= 12) {
        return;
    }

    const QString snappingGroup = LegacyConfigKeys::v11SnappingGroup();
    const QString effectsGroup = LegacyConfigKeys::v11EffectsSegment();
    const QString styleKey = LegacyConfigKeys::v11OsdStyleKey();
    const QString switchKey = LegacyConfigKeys::v12ShowOsdKey();
    QJsonObject snapping = root.value(snappingGroup).toObject();
    QJsonObject effects = snapping.value(effectsGroup).toObject();
    if (effects.contains(styleKey)) {
        const bool none = isNone(effects.take(styleKey));
        if (!effects.contains(switchKey)) {
            effects.insert(switchKey, !none);
        }
        snapping.insert(effectsGroup, effects);
        root.insert(snappingGroup, snapping);
    }

    // Stamp the literal, not ConfigSchemaVersion.
    root[ConfigKeys::versionKey()] = 12;
}

} // namespace PlasmaZones
