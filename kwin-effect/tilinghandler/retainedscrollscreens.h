// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Retained scroll-tracked screens across daemon disconnects and reconnects.
//
// When plasmazonesd stops or the bridge disconnects, KWin keeps running and
// every scrolled strip column stays at its frame. A column scrolled past the
// edge of its monitor can have its frame center over a neighboring monitor.
// Teardown clears live tiled membership and the scrolling screen set, so
// position-based screen lookup would report the neighbor until the restarted
// daemon tiles the strip again.
//
// This ledger records each scroll-tracked window's authoritative screen, frame
// geometry, and output-filling state across the disconnect interval. It fails
// closed on every real move, resize, state change, close, screen removal, or
// split change so a window that genuinely moved is never pulled back.
//
// Header-only with no KWin includes so unit tests cover every invariant
// without a running compositor.

#include <PhosphorIdentity/VirtualScreenId.h>

#include <QHash>
#include <QRect>
#include <QSet>
#include <QString>
#include <QStringList>

namespace PlasmaZones {

struct RetainedScrollScreenEntry
{
    QString screenId; ///< Effective screen ID of the strip (physical or virtual).
    QRect frame; ///< Window frame geometry captured after disconnect teardown.
    bool fillsOutput = false; ///< True when maximized (any axis) or fullscreen at capture.
    /// True when teardown restored a hidden title bar and awaits one size-only ack.
    bool pendingDecorationAck = false;
    /// Expected post-teardown target frame when teardown issued an async Wayland
    /// moveResize (unpark) or setFullScreen(false) whose commit has not landed yet.
    QRect pendingTeardownFrame;
    /// True while a pending teardown move/un-fullscreen commit can still deliver
    /// one companion KWin outputChanged notification alongside the frame commit.
    bool pendingTeardownOutputAck = false;

    bool operator==(const RetainedScrollScreenEntry&) const = default;
};

/// Per-window retained scroll-screen table surviving daemon disconnect/reconnect.
class RetainedScrollScreens
{
public:
    /// Return true when teardown restored a hidden title bar without changing
    /// @p postRestoreFrame synchronously, so one async Wayland size-only ack
    /// is still expected.
    [[nodiscard]] static bool needsPendingDecorationAck(bool decorationRestored, const QRect& preRestoreFrame,
                                                        const QRect& postRestoreFrame)
    {
        return decorationRestored && preRestoreFrame.isValid() && !preRestoreFrame.isEmpty()
            && preRestoreFrame == postRestoreFrame;
    }

    /// Record or replace a retained scroll screen for @p windowId.
    /// Rejects empty identifiers or invalid/empty frames.
    bool capture(const QString& windowId, const QString& screenId, const QRect& frame, bool fillsOutput,
                 bool pendingDecorationAck = false, const QRect& pendingTeardownFrame = {})
    {
        if (windowId.isEmpty() || screenId.isEmpty() || !frame.isValid() || frame.isEmpty()) {
            return false;
        }
        const bool hasPendingTeardown =
            pendingTeardownFrame.isValid() && !pendingTeardownFrame.isEmpty() && pendingTeardownFrame != frame;
        m_entries.insert(windowId,
                         RetainedScrollScreenEntry{screenId, frame, fillsOutput, pendingDecorationAck,
                                                   hasPendingTeardown ? pendingTeardownFrame : QRect(),
                                                   hasPendingTeardown});
        return true;
    }

    /// Resolve the retained authoritative screen for @p windowId, or empty when
    /// the entry is absent or no longer matches the window's live state or
    /// connected screen topology.
    ///
    /// When @p validateVirtualScreens is true, a virtual screen ID must exist in
    /// @p virtualScreenIdsByPhysical for its physical monitor, and a physical
    /// screen ID must not have been split into virtual screens.
    [[nodiscard]] QString resolve(const QString& windowId, const QRect& currentFrame, bool currentlyFillsOutput,
                                  const QSet<QString>& connectedPhysicalIds,
                                  const QHash<QString, QSet<QString>>& virtualScreenIdsByPhysical = {},
                                  bool validateVirtualScreens = false) const
    {
        if (windowId.isEmpty() || !currentFrame.isValid() || currentFrame.isEmpty()) {
            return {};
        }
        const auto it = m_entries.constFind(windowId);
        if (it == m_entries.constEnd()) {
            return {};
        }
        const RetainedScrollScreenEntry& entry = it.value();
        if (!isScreenTopologyValid(entry.screenId, connectedPhysicalIds, virtualScreenIdsByPhysical,
                                   validateVirtualScreens)) {
            return {};
        }
        if (currentlyFillsOutput != entry.fillsOutput) {
            return {};
        }
        const bool frameMatches = currentFrame == entry.frame
            || (entry.pendingTeardownFrame.isValid() && currentFrame == entry.pendingTeardownFrame);
        if (!frameMatches) {
            return {};
        }
        return entry.screenId;
    }

    /// Handle a frame geometry or maximize/fullscreen change for @p windowId.
    /// Returns true if a retained entry was removed.
    bool onFrameGeometryChanged(const QString& windowId, const QRect& newFrame, bool currentlyFillsOutput,
                                bool isUserGesture, bool inGeometryApply)
    {
        const auto it = m_entries.find(windowId);
        if (it == m_entries.end()) {
            return false;
        }
        if (isUserGesture) {
            m_entries.erase(it);
            return true;
        }
        if (!newFrame.isValid() || newFrame.isEmpty()) {
            m_entries.erase(it);
            return true;
        }
        RetainedScrollScreenEntry& entry = it.value();
        // A teardown unpark (moveResize) or windowed-fullscreen release
        // (setFullScreen(false)) can commit asynchronously on Wayland. Accept
        // that single expected target frame (or the target frame coalesced with
        // a pending title-bar restore size change) and lock to it.
        if (entry.pendingTeardownFrame.isValid() && !inGeometryApply && currentlyFillsOutput == entry.fillsOutput) {
            if (newFrame == entry.pendingTeardownFrame) {
                entry.frame = newFrame;
                entry.pendingTeardownFrame = {};
                return false;
            }
            if (entry.pendingDecorationAck && !entry.fillsOutput
                && isDecorationSizeOnlyAck(entry.pendingTeardownFrame, newFrame)) {
                entry.frame = newFrame;
                entry.pendingTeardownFrame = {};
                entry.pendingDecorationAck = false;
                return false;
            }
        }
        // A hidden title bar restored during daemon-loss teardown can commit its
        // frame asynchronously on Wayland as one size-only change at the same
        // top-left corner. Accept that single ack and lock to the new frame.
        if (entry.pendingDecorationAck && !inGeometryApply && !entry.fillsOutput && !currentlyFillsOutput
            && isDecorationSizeOnlyAck(entry.frame, newFrame)) {
            entry.frame = newFrame;
            entry.pendingDecorationAck = false;
            return false;
        }
        if (currentlyFillsOutput != entry.fillsOutput || newFrame != entry.frame) {
            m_entries.erase(it);
            return true;
        }
        return false;
    }

    /// Handle maximize/fullscreen state change for @p windowId.
    /// Returns true if a retained entry was removed.
    bool onFillsOutputChanged(const QString& windowId, bool currentlyFillsOutput)
    {
        const auto it = m_entries.find(windowId);
        if (it == m_entries.end()) {
            return false;
        }
        if (it->fillsOutput != currentlyFillsOutput) {
            m_entries.erase(it);
            return true;
        }
        return false;
    }

    /// Drop the retained entry when an interactive move or resize starts.
    bool onUserMoveResizeStarted(const QString& windowId)
    {
        return m_entries.remove(windowId) > 0;
    }

    /// Drop the retained entry when KWin moves the window to another output,
    /// unless this is the single companion output update from a pending teardown
    /// unpark/un-fullscreen commit at the expected frame.
    bool onOutputChanged(const QString& windowId, const QRect& currentFrame = {})
    {
        const auto it = m_entries.find(windowId);
        if (it == m_entries.end()) {
            return false;
        }
        RetainedScrollScreenEntry& entry = it.value();
        if (entry.pendingTeardownOutputAck) {
            const bool frameMatches = !currentFrame.isValid() || currentFrame == entry.frame
                || (entry.pendingTeardownFrame.isValid() && currentFrame == entry.pendingTeardownFrame);
            if (frameMatches) {
                entry.pendingTeardownOutputAck = false;
                return false;
            }
        }
        m_entries.erase(it);
        return true;
    }

    /// Disarm the one-shot teardown output-change latch once the expected
    /// teardown frame commit has already landed and any synchronous companion
    /// outputChanged signal has been delivered (e.g., same-output unpark).
    void clearPendingTeardownOutputAck(const QString& windowId)
    {
        const auto it = m_entries.find(windowId);
        if (it != m_entries.end() && !it->pendingTeardownFrame.isValid()) {
            it->pendingTeardownOutputAck = false;
        }
    }

    [[nodiscard]] bool hasPendingTeardownFrame(const QString& windowId) const
    {
        const auto it = m_entries.constFind(windowId);
        return it != m_entries.constEnd() && it->pendingTeardownFrame.isValid();
    }

    /// Drop the retained entry when the window closes or is deleted.
    bool onWindowClosed(const QString& windowId)
    {
        return m_entries.remove(windowId) > 0;
    }

    /// Drop the retained entry once the daemon explicitly places, untiles,
    /// floats, or releases the window.
    bool onWindowPlacedOrReleased(const QString& windowId)
    {
        return m_entries.remove(windowId) > 0;
    }

    /// Drop the retained entry when the window is released on @p screenId and
    /// its retained screen matches @p screenId.
    bool onWindowReleasedOnScreen(const QString& windowId, const QString& screenId)
    {
        if (screenId.isEmpty()) {
            return false;
        }
        const auto it = m_entries.find(windowId);
        if (it == m_entries.end() || it->screenId != screenId) {
            return false;
        }
        m_entries.erase(it);
        return true;
    }

    /// Drop every retained entry whose physical screen is no longer in
    /// @p connectedPhysicalIds. Returns the dropped window IDs.
    QStringList pruneForDisconnectedScreens(const QSet<QString>& connectedPhysicalIds)
    {
        QStringList removed;
        for (auto it = m_entries.begin(); it != m_entries.end();) {
            const QString phys = PhosphorIdentity::VirtualScreenId::extractPhysicalId(it->screenId);
            if (!connectedPhysicalIds.contains(phys)) {
                removed.append(it.key());
                it = m_entries.erase(it);
            } else {
                ++it;
            }
        }
        return removed;
    }

    /// Drop every retained entry whose screen is no longer valid under the
    /// live physical and virtual screen topology. Returns the dropped window IDs.
    QStringList pruneForVirtualScreens(const QSet<QString>& connectedPhysicalIds,
                                       const QHash<QString, QSet<QString>>& virtualScreenIdsByPhysical)
    {
        QStringList removed;
        for (auto it = m_entries.begin(); it != m_entries.end();) {
            if (!isScreenTopologyValid(it->screenId, connectedPhysicalIds, virtualScreenIdsByPhysical,
                                       /*validateVirtualScreens=*/true)) {
                removed.append(it.key());
                it = m_entries.erase(it);
            } else {
                ++it;
            }
        }
        return removed;
    }

    /// Validate all retained entries against a predicate returning the live
    /// frame and output-filling state, dropping any that are missing or stale.
    /// Used on repeated teardowns so surviving entries from an earlier disconnect
    /// stay valid across back-to-back daemon restarts while moved/closed ones drop.
    template<typename LiveProbe>
    QStringList pruneAgainstLiveState(const QSet<QString>& connectedPhysicalIds, LiveProbe&& probe)
    {
        QStringList removed;
        for (auto it = m_entries.begin(); it != m_entries.end();) {
            const auto live = probe(it.key());
            const bool validLive = live && live->first.isValid() && !live->first.isEmpty();
            const bool landedTeardown = validLive && it->pendingTeardownFrame.isValid()
                && live->first == it->pendingTeardownFrame && live->second == it->fillsOutput;
            const bool frameMatches = validLive && (live->first == it->frame || landedTeardown);
            if (!validLive || live->second != it->fillsOutput || !frameMatches
                || !isScreenTopologyValid(it->screenId, connectedPhysicalIds, {}, /*validateVirtualScreens=*/false)) {
                removed.append(it.key());
                it = m_entries.erase(it);
            } else {
                if (landedTeardown) {
                    it->frame = live->first;
                    it->pendingTeardownFrame = {};
                }
                if (!it->pendingTeardownFrame.isValid()) {
                    it->pendingTeardownOutputAck = false;
                }
                ++it;
            }
        }
        return removed;
    }

    [[nodiscard]] bool isEmpty() const
    {
        return m_entries.isEmpty();
    }

    [[nodiscard]] bool contains(const QString& windowId) const
    {
        return m_entries.contains(windowId);
    }

    [[nodiscard]] qsizetype size() const
    {
        return m_entries.size();
    }

    [[nodiscard]] const QHash<QString, RetainedScrollScreenEntry>& entries() const
    {
        return m_entries;
    }

    void clear()
    {
        m_entries.clear();
    }

private:
    static bool isDecorationSizeOnlyAck(const QRect& before, const QRect& after)
    {
        return (before.topLeft() - after.topLeft()).manhattanLength() <= 1 && before.size() != after.size();
    }

    static bool isScreenTopologyValid(const QString& screenId, const QSet<QString>& connectedPhysicalIds,
                                      const QHash<QString, QSet<QString>>& virtualScreenIdsByPhysical,
                                      bool validateVirtualScreens)
    {
        const QString phys = PhosphorIdentity::VirtualScreenId::extractPhysicalId(screenId);
        if (phys.isEmpty() || !connectedPhysicalIds.contains(phys)) {
            return false;
        }
        if (!validateVirtualScreens) {
            return true;
        }
        const auto vsIt = virtualScreenIdsByPhysical.constFind(phys);
        const bool physHasVirtual = vsIt != virtualScreenIdsByPhysical.constEnd() && !vsIt->isEmpty();
        if (PhosphorIdentity::VirtualScreenId::isVirtual(screenId)) {
            return physHasVirtual && vsIt->contains(screenId);
        }
        return !physHasVirtual;
    }

    QHash<QString, RetainedScrollScreenEntry> m_entries;
};

} // namespace PlasmaZones
