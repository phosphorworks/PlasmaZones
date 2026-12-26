// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QLatin1StringView>
#include <QStringView>

// The answers of the daemon to a dma-buf thumbnail, and the run of failures
// that switches a session to raw pixels. Plain C++, so a test drives it
// without KWin.

namespace PlasmaZones::DmabufThumbnailDecisions {

/// Consecutive dma-buf capture failures (export failure or daemon import
/// refusal) before the session permanently falls back to the raw-pixel path.
/// >1 so a single transient bad frame doesn't disable the zero-copy path,
/// while a genuine capability gap (every frame fails) trips it quickly.
inline constexpr int DmabufFailureThreshold = 2;

/// Snap Assist shows in a row with a notReady answer before the session
/// falls back to raw pixels. A daemon learns its device when its first
/// overlay window renders, so a run of notReady answers ends soon. A daemon
/// that never learns it would otherwise cost a dma-buf export and a pixel
/// capture per window for the whole session. Counted once per show (queue
/// generation), so one show with many windows cannot end dma-buf before the
/// overlay window of that show renders.
inline constexpr int DmabufNotReadyThreshold = 4;

/// The run of Snap Assist shows with a notReady answer.
struct NotReadyRun
{
    int shows = 0;
    /// The queue generation of the last counted show, -1 for none.
    int lastGeneration = -1;
};

/// What one reply to setWindowThumbnailDmabuf says.
enum class DmabufReply {
    /// The daemon stored the buffer.
    Accepted,
    /// The daemon refused the buffer, or cannot import at all. It counts
    /// toward DmabufFailureThreshold.
    Refused,
    /// The daemon does not know yet whether it can import. The capture
    /// sends raw pixels for this window and does not count the refusal.
    NotReady,
    /// The call failed (a timeout, or a daemon restart). That says nothing
    /// about dma-buf support, so it does not count either.
    Failed,
};

/// Read one reply: @p replyValid when the call returned an answer,
/// @p accepted the first answer, @p hasNotReady whether a second answer came
/// (an older daemon sends one only), and @p notReady that second answer.
inline DmabufReply classifyDmabufReply(bool replyValid, bool accepted, bool hasNotReady, bool notReady)
{
    if (!replyValid) {
        return DmabufReply::Failed;
    }
    if (accepted) {
        return DmabufReply::Accepted;
    }
    return hasNotReady && notReady ? DmabufReply::NotReady : DmabufReply::Refused;
}

/// Apply @p reply to @p consecutiveFailures, the run of failures. Returns
/// true when this reply switches the session to raw pixels. Only a refusal
/// counts, and an accepted buffer ends the run.
inline bool countDmabufReply(int& consecutiveFailures, DmabufReply reply)
{
    switch (reply) {
    case DmabufReply::Accepted:
        consecutiveFailures = 0;
        return false;
    case DmabufReply::Refused:
        ++consecutiveFailures;
        return consecutiveFailures >= DmabufFailureThreshold;
    case DmabufReply::NotReady:
    case DmabufReply::Failed:
        return false;
    }
    return false;
}

/// Apply @p reply to a capture of show @p generation to @p run. Returns true
/// when this reply switches the session to raw pixels. The first notReady
/// answer of a show counts. The others of that show, and a late answer of an
/// older show, do not. An accepted
/// buffer or a refusal ends the run, because the daemon knows its device
/// then. A failed call says nothing and leaves the run.
inline bool countNotReadyReply(NotReadyRun& run, DmabufReply reply, int generation)
{
    switch (reply) {
    case DmabufReply::NotReady:
        if (generation <= run.lastGeneration) {
            return false;
        }
        run.lastGeneration = generation;
        ++run.shows;
        return run.shows >= DmabufNotReadyThreshold;
    case DmabufReply::Accepted:
    case DmabufReply::Refused:
        run = NotReadyRun{};
        return false;
    case DmabufReply::Failed:
        return false;
    }
    return false;
}

/// Whether a failed setWindowThumbnailDmabuf reply should fall back to raw
/// pixels for this candidate without counting toward DmabufFailureThreshold.
/// InvalidArgs reports that the IPC descriptor side-channel could not deliver
/// the file descriptor (socket missing, closed, or full) while the daemon
/// itself is still connected.
[[nodiscard]] inline bool shouldFallbackToPixelsOnFailure(QStringView errorName) noexcept
{
    return errorName == QLatin1StringView("org.freedesktop.DBus.Error.InvalidArgs");
}
} // namespace PlasmaZones::DmabufThumbnailDecisions
