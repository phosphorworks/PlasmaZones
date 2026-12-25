// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QJsonArray>
#include <QString>

namespace PlasmaZones::KZonesImporter {

/// Result of a KZones → PlasmaZones import operation. Emitted back to
/// QML via `LayoutLibrary::layoutImportFinished(count, message)`;
/// `pendingSelectLayoutId` is stashed on LayoutStore so the next
/// layout refresh selects the first imported layout.
struct ImportResult
{
    int imported = 0;
    QString message;
    QString pendingSelectLayoutId;
};

/// True if the user's kwinrc has a Script-kzones layoutsJson entry.
bool hasKZonesConfig();

/// Read layouts from `~/.config/kwinrc` → Script-kzones → layoutsJson,
/// convert each to a PlasmaZones layout, and persist layouts and
/// SnapToZone rules directly to disk through LayoutRegistry and RuleStore.
/// Returns the count, user-facing status message, and the id of the first
/// successfully imported layout (for auto-selection in the layouts list).
ImportResult importFromKwinrc();

/// Same as importFromKwinrc but reads from an arbitrary JSON file.
/// Accepts either a JSON array of layouts or a single layout object.
ImportResult importFromFile(const QString& filePath);

/// Pure conversion and disk persistence. Callers are `importFromKwinrc` and
/// `importFromFile`.
ImportResult importLayouts(const QJsonArray& kzonesArray);

} // namespace PlasmaZones::KZonesImporter
