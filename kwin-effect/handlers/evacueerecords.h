// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QHash>
#include <QRect>
#include <QString>

namespace PlasmaZones::EvacueeRecords {

/// What the settle compares: where KWin has a window and the KWin state
/// that tells a window it moved from one the user touched.
struct WindowSnapshot
{
    QString outputUuid;
    QString screenId; ///< PlasmaZones physical id
    QRect frame;
    int moveResizeCount = 0;
    int maximizeMode = 0;
    int quickTileMode = 0;
    bool fullscreen = false;
    bool operator==(const WindowSnapshot&) const = default;
};

struct EvacueeRecord
{
    WindowSnapshot state; ///< S0: as it was when its output went away
    bool classified = false;
    /// It was there when the last settle report went out, and its output did
    /// not go or come since then. The reply classifies only such records.
    bool isReported = false;
    /// A settle report carried it as its row's S0, which is how the
    /// daemon's ledger entry for that output learns the uuid. Set as the
    /// report goes out (F1150).
    bool sentAsS0 = false;
};

/// The records of one window, keyed by output uuid.
using Records = QHash<QString, EvacueeRecord>;

/// The output of @p state goes away with the window on it. Each departure sets
/// the state again, because the user can have changed the window since the last
/// one. Not before the settle that follows a return: KWin re-adds an output and
/// drops it again in one sleep, and the state is then that of KWin's restore
/// (F709).
inline void recordDeparture(Records& records, const WindowSnapshot& state)
{
    EvacueeRecord& record = records[state.outputUuid];
    if (!record.state.outputUuid.isEmpty() && !record.classified) {
        return;
    }
    record.state = state;
    record.classified = false;
    record.isReported = false;
}

/// The output @p uuid came back: the next settle classifies its record again.
inline void noteOutputAdded(Records& records, const QString& uuid)
{
    if (const auto it = records.find(uuid); it != records.end()) {
        it->classified = false;
        it->isReported = false;
    }
}

/// A settle report goes out.
inline void noteReported(Records& records)
{
    for (EvacueeRecord& record : records) {
        record.isReported = true;
    }
}

/// The reply to the settle report is here, so each record of it had its verdict.
inline void classify(Records& records)
{
    for (EvacueeRecord& record : records) {
        record.classified = record.classified || record.isReported;
    }
}

/// The record that a settle row carries as its S0. A row has room for one. The
/// one of the output that the window just left goes first, because the daemon
/// does not know that state yet. @p leftUuid is empty when the window left no
/// output that is away. Next is the output @p onUuid that the window is on, else
/// a record that is not classified yet, else any.
inline const EvacueeRecord* recordForRow(const Records& records, const QString& leftUuid, const QString& onUuid)
{
    for (const QString& uuid : {leftUuid, onUuid}) {
        if (const auto it = records.constFind(uuid); it != records.cend()) {
            return &it.value();
        }
    }
    const EvacueeRecord* found = nullptr;
    for (const EvacueeRecord& record : records) {
        if (!found || (found->classified && !record.classified)) {
            found = &record;
        }
    }
    return found;
}

} // namespace PlasmaZones::EvacueeRecords
