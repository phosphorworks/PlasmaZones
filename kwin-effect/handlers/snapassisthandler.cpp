// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "snapassisthandler.h"
#include "plasmazoneseffect/plasmazoneseffect.h"
#include "compositor/iplacementtransport.h"
#include "compositor/kwinhost.h"
#include "compositor/snapassistthumbnailcapture.h"

#include <PhosphorProtocol/ServiceConstants.h>
#include <PhosphorProtocol/ZoneMarshalling.h>
#include <PhosphorCompositor/SnapAssistFilter.h>
#include <PhosphorEngine/SnapAssistSizing.h>

#include <functional>

#include <core/output.h>
#include <effect/effecthandler.h>
#include <effect/effectwindow.h>

#include <QUuid>
#include <QVector>

Q_LOGGING_CATEGORY(lcSnapAssist, "kwin.effect.plasmazones.snapassist", QtWarningMsg)

namespace PlasmaZones {

using namespace PhosphorCompositor;

SnapAssistHandler::SnapAssistHandler(PlasmaZonesEffect* effect, QObject* parent)
    : QObject(parent)
    , m_effect(effect)
{
}

void SnapAssistHandler::showContinuationIfNeeded(const QString& screenId, const QString& requireSnappedWindowId)
{
    if (screenId.isEmpty()) {
        qCInfo(lcSnapAssist) << "Snap assist continuation skipped: empty screen name";
        return;
    }
    if (!m_snapAssistEnabled) {
        qCInfo(lcSnapAssist) << "Snap assist continuation skipped: snapAssistEnabled is false";
        return;
    }
    if (!m_effect->isDaemonReady("snap assist continuation")) {
        return;
    }
    qCInfo(lcSnapAssist) << "Snap assist continuation: querying empty zones for screen" << screenId;
    m_effect->placementTransport()->callAsync(
        this, PhosphorProtocol::Service::Interface::WindowTracking, QStringLiteral("getEmptyZones"), {screenId},
        [this, screenId, requireSnappedWindowId](const TransportReply& reply) {
            const auto emptyZones =
                reply.ok ? reply.argAt<PhosphorProtocol::EmptyZoneList>(0) : PhosphorProtocol::EmptyZoneList{};
            if (!reply.ok || emptyZones.isEmpty()) {
                qCInfo(lcSnapAssist) << "Snap assist continuation: no empty zones"
                                     << (reply.ok ? QStringLiteral("(empty list)") : QStringLiteral("(invalid reply)"));
                return;
            }
            // When an anchor window is required, it is also the window to
            // exclude from candidates — it is already placed in a zone.
            asyncShow(requireSnappedWindowId, screenId, emptyZones, requireSnappedWindowId);
        });
}

void SnapAssistHandler::asyncShow(const QString& excludeWindowId, const QString& screenId,
                                  const PhosphorProtocol::EmptyZoneList& emptyZones,
                                  const QString& requireSnappedWindowId)
{
    if (!m_effect->isDaemonReady("snap assist snapped windows")) {
        return;
    }
    m_effect->placementTransport()->callAsync(
        this, PhosphorProtocol::Service::Interface::WindowTracking, QStringLiteral("getSnappedWindows"), {},
        [this, excludeWindowId, screenId, emptyZones, requireSnappedWindowId](const TransportReply& reply) {
            QSet<QString> snappedWindowIds;
            if (reply.ok) {
                const QStringList snappedList = reply.argAt<QStringList>(0);
                for (const QString& id : snappedList) {
                    snappedWindowIds.insert(id);
                }
            }
            // Resnap anchor gate: the resnap-completion path keys the
            // continuation to the active window. If that window is not
            // among the daemon's snapped windows, the resnap placed
            // nothing meaningful in a zone (e.g. an autotile→snap toggle
            // with no prior snap assignments) — every zone is empty and a
            // "continuation" would just be snap assist for the whole
            // layout. Bail. Empty requireSnappedWindowId (drag-snap and
            // overlay-driven continuations) skips the gate entirely.
            if (!requireSnappedWindowId.isEmpty() && !snappedWindowIds.contains(requireSnappedWindowId)) {
                qCInfo(lcSnapAssist) << "Snap assist skipped: anchor window" << requireSnappedWindowId
                                     << "is not snapped — resnap placed nothing in a zone on" << screenId;
                return;
            }
            PhosphorProtocol::SnapAssistCandidateList candidates =
                buildCandidates(excludeWindowId, screenId, snappedWindowIds);
            if (candidates.isEmpty()) {
                qCInfo(lcSnapAssist) << "Snap assist skipped: no unsnapped candidate windows on" << screenId;
                return;
            }
            if (!m_effect->isDaemonReady("snap assist show")) {
                return;
            }

            // Kick off in-process thumbnail captures alongside the
            // showSnapAssist D-Bus call. The two are independent — the
            // overlay opens on icons, and per-window setSnapAssistThumbnail
            // calls land asynchronously as each window is rendered and
            // posted. Either ordering is safe on the daemon side: a
            // late thumbnail updates the live candidate list, an early one
            // is held in the bounded LRU and applied when the overlay
            // shows.
            if (!m_capture) {
                m_capture = new SnapAssistThumbnailCapture(this);
                if (m_effect) {
                    m_capture->setPlacementTransport(m_effect->placementTransport());
                }
                // The capture draws outside any paint pass, so the decoration
                // fold never runs for a candidate. See
                // SnapAssistThumbnailCapture::setCaptureDrawGuard and
                // PlasmaZonesEffect::neutralisePresentForOutOfBandDraw: a
                // candidate that gained its decoration while fully occluded has
                // the present shader and no composite to present.
                m_capture->setCaptureDrawGuard([this](KWin::EffectWindow* w) {
                    return m_effect ? m_effect->neutralisePresentForOutOfBandDraw(w) : std::function<void()>();
                });
            }
            // Size the capture to what the largest empty zone will draw
            // for this many candidates on this output, instead of a
            // fixed box. Zones are logical px; the output scale turns the
            // card's logical icon size into the device px the texture
            // needs to be sharp.
            int zoneMinAxis = 0;
            for (const auto& z : emptyZones) {
                zoneMinAxis = std::max(zoneMinAxis, std::min(z.width, z.height));
            }
            const KWin::LogicalOutput* output = m_effect->outputForScreenId(screenId);
            const double outputScale = output ? output->scale() : 1.0;
            const int boxPx =
                PhosphorEngine::SnapAssist::thumbnailBoxPx(zoneMinAxis, int(candidates.size()), outputScale);
            QVector<SnapAssistThumbnailCapture::Candidate> captureList;
            captureList.reserve(candidates.size());
            for (const auto& c : candidates) {
                if (c.compositorHandle.isEmpty()) {
                    continue;
                }
                const QUuid id(c.compositorHandle);
                if (id.isNull()) {
                    continue;
                }
                captureList.append({id});
            }
            m_capture->captureCandidates(captureList, QSize(boxPx, boxPx));

            m_effect->placementTransport()->callFireAndForget(
                m_effect, PhosphorProtocol::Service::Interface::Overlay, QStringLiteral("showSnapAssist"),
                {screenId, QVariant::fromValue(emptyZones), QVariant::fromValue(candidates)},
                QStringLiteral("showSnapAssist"));
            qCInfo(lcSnapAssist) << "Snap Assist shown with" << candidates.size() << "candidates";
        });
}

void SnapAssistHandler::resetRecentlyPostedThumbnails()
{
    if (m_capture) {
        m_capture->resetRecentlyPosted();
        m_capture->rearmDmabufPath();
    }
}

void SnapAssistHandler::slotSnapAssistThumbnailCacheTrimmed()
{
    if (m_capture) {
        m_capture->resetRecentlyPosted();
    }
}

PhosphorProtocol::SnapAssistCandidateList
SnapAssistHandler::buildCandidates(const QString& excludeWindowId, const QString& screenId,
                                   const QSet<QString>& snappedWindowIds) const
{
    KWinHost* host = m_effect->host();
    PhosphorProtocol::SnapAssistCandidateList candidates = SnapAssistFilter::buildCandidates(
        host, excludeWindowId, screenId, snappedWindowIds, [this, host](const WindowSnapshot& snap) {
            auto* ew = host ? host->effectWindowFor(snap.id) : nullptr;
            return ew && m_effect->shouldHandleWindow(ew);
        });

    // KWin-specific: fill compositorHandle (internal UUID) for overlay window identification.
    //
    // Earlier revisions also dropped autotile-tracked candidates here via
    // @c TilingHandler::isTrackedWindow, but that flag tracks "we have notified
    // autotile about this window at some point" — it is NOT a live "this window
    // currently lives on an autotile screen" check. After a window moves from an
    // autotile monitor to a manual-mode screen, the flag stays set until autotile's
    // own bookkeeping catches up; using it here erased perfectly valid candidates
    // (e.g. a window the user dragged off the autotile monitor onto vs:0) and
    // stranded snap-assist with zero candidates on the manual screen.
    //
    // The screen-membership question is now answered authoritatively in
    // SnapAssistFilter via @c VirtualScreenId::samePhysical(info.screenId, screenId):
    // candidates are restricted to the target's physical monitor, and trigger
    // sites gate on @c !isManagedScreen(screenId), so by transitivity no
    // surviving candidate is on an autotile monitor in normal flow.
    //
    // Sibling-VS inclusion (windows on the other VS of the same physical monitor
    // still count as candidates) is also handled inside SnapAssistFilter, so it
    // does NOT need to be re-applied here.
    for (auto& c : candidates) {
        auto* ew = m_effect->findWindowById(c.windowId);
        if (ew) {
            c.compositorHandle = ew->internalId().toString();
        }
    }
    return candidates;
}

} // namespace PlasmaZones
