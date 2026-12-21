// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#include "kwinhost.h"

#include "compositor/effectlogging.h"
#include "plasmazoneseffect/plasmazoneseffect.h"

#include <PhosphorCompositor/GeometryHelpers.h>
#include <PhosphorIdentity/WindowId.h>

#include <core/output.h>
#include <effect/effecthandler.h>
#include <effect/effectwindow.h>
#include <virtualdesktops.h>
#include <window.h>
#include <workspace.h>

#include <QLoggingCategory>

#include <algorithm>
#include <utility>

namespace PlasmaZones {

using PhosphorCompositor::ClientProtocol;
using PhosphorCompositor::GeometryApplyFlags;
using PhosphorCompositor::hasFlag;
using PhosphorCompositor::IHostObserver;
using PhosphorCompositor::OutputId;
using PhosphorCompositor::OutputSnapshot;
using PhosphorCompositor::TimerToken;
using PhosphorCompositor::WindowId;
using PhosphorCompositor::WindowRoleFlags;
using PhosphorCompositor::WindowSnapshot;
using PhosphorCompositor::WindowStateFlags;

namespace {

constexpr std::uint32_t nextGeneration(std::uint32_t gen) noexcept
{
    const std::uint32_t next = gen + 1;
    return next == 0 ? 1u : next;
}

} // namespace

KWinHost::KWinHost(PlasmaZonesEffect& effect)
    : m_effect(effect)
{
    m_clock.start();
}

KWinHost::~KWinHost()
{
    for (auto& entry : m_timers) {
        if (entry.timer) {
            entry.timer->stop();
        }
    }
    m_timers.clear();
}

// ═══════════════════════════════════════════════════════════════════════════════
// Generational Handle Tables
// ═══════════════════════════════════════════════════════════════════════════════

void KWinHost::retireWindowSlot(WindowId id) const noexcept
{
    const std::uint32_t idx = id.slotIndex();
    if (idx >= m_windowSlots.size()) {
        return;
    }
    WindowSlot& slot = m_windowSlots[idx];
    if (slot.occupied && slot.generation == id.generation()) {
        slot.window.clear();
        slot.occupied = false;
        slot.generation = nextGeneration(slot.generation);
        m_freeWindowSlots.push_back(idx);
    }
}

void KWinHost::retireOutputSlot(OutputId id) const
{
    m_timers.erase(std::remove_if(m_timers.begin(), m_timers.end(),
                                  [id](PendingTimer& entry) {
                                      if (entry.outputId == id) {
                                          if (entry.timer) {
                                              entry.timer->stop();
                                          }
                                          return true;
                                      }
                                      return false;
                                  }),
                   m_timers.end());

    const std::uint32_t idx = id.slotIndex();
    if (idx >= m_outputSlots.size()) {
        return;
    }
    OutputSlot& slot = m_outputSlots[idx];
    if (slot.occupied && slot.generation == id.generation()) {
        slot.output.clear();
        slot.occupied = false;
        slot.generation = nextGeneration(slot.generation);
        m_freeOutputSlots.push_back(idx);
    }
}

WindowId KWinHost::windowIdFor(KWin::EffectWindow* w) const
{
    if (!w || w->isDeleted()) {
        return {};
    }
    if (const auto it = m_windowIds.find(w); it != m_windowIds.end()) {
        const WindowId id = it.value();
        const std::uint32_t idx = id.slotIndex();
        if (idx < m_windowSlots.size() && m_windowSlots[idx].occupied
            && m_windowSlots[idx].generation == id.generation() && m_windowSlots[idx].window == w) {
            return id;
        }
        // Retire the stale slot before allocating a fresh one for the reused address.
        m_windowIds.erase(it);
        retireWindowSlot(id);
    }

    std::uint32_t slotIndex = 0;
    if (!m_freeWindowSlots.empty()) {
        slotIndex = m_freeWindowSlots.back();
        m_freeWindowSlots.pop_back();
    } else {
        slotIndex = static_cast<std::uint32_t>(m_windowSlots.size());
        m_windowSlots.push_back(WindowSlot{});
    }

    WindowSlot& slot = m_windowSlots[slotIndex];
    slot.window = w;
    slot.occupied = true;
    if (slot.generation == 0) {
        slot.generation = 1;
    }

    const WindowId id = WindowId::pack(slotIndex, slot.generation);
    m_windowIds.insert(w, id);
    return id;
}

WindowId KWinHost::existingWindowIdFor(const KWin::EffectWindow* w) const noexcept
{
    if (!w) {
        return {};
    }
    const auto it = m_windowIds.constFind(w);
    if (it == m_windowIds.constEnd()) {
        return {};
    }
    const WindowId id = it.value();
    const std::uint32_t idx = id.slotIndex();
    if (idx >= m_windowSlots.size()) {
        return {};
    }
    const WindowSlot& slot = m_windowSlots[idx];
    // Compare against the live QPointer (not a raw saved address) so an
    // auto-nulled dead slot never matches a new QObject allocated at the same address.
    if (!slot.occupied || slot.generation != id.generation() || slot.window.data() != w) {
        return {};
    }
    return id;
}

KWin::EffectWindow* KWinHost::effectWindowFor(WindowId id) const noexcept
{
    if (!id.isValid()) {
        return nullptr;
    }
    const std::uint32_t idx = id.slotIndex();
    if (idx >= m_windowSlots.size()) {
        return nullptr;
    }
    const WindowSlot& slot = m_windowSlots[idx];
    if (!slot.occupied || slot.generation != id.generation()) {
        return nullptr;
    }
    KWin::EffectWindow* ew = slot.window.data();
    if (!ew || ew->isDeleted()) {
        return nullptr;
    }
    return ew;
}

void KWinHost::forgetWindow(const KWin::EffectWindow* w)
{
    if (!w) {
        return;
    }
    const auto it = m_windowIds.find(w);
    if (it == m_windowIds.end()) {
        return;
    }
    const WindowId id = it.value();
    m_windowIds.erase(it);
    retireWindowSlot(id);
}

OutputId KWinHost::outputIdFor(KWin::LogicalOutput* output) const
{
    if (!output || output->isPlaceholder() || !KWin::effects || !KWin::effects->screens().contains(output)) {
        return {};
    }
    if (const auto it = m_outputIds.find(output); it != m_outputIds.end()) {
        const OutputId id = it.value();
        const std::uint32_t idx = id.slotIndex();
        if (idx < m_outputSlots.size() && m_outputSlots[idx].occupied
            && m_outputSlots[idx].generation == id.generation() && m_outputSlots[idx].output == output) {
            return id;
        }
        m_outputIds.erase(it);
        retireOutputSlot(id);
    }

    std::uint32_t slotIndex = 0;
    if (!m_freeOutputSlots.empty()) {
        slotIndex = m_freeOutputSlots.back();
        m_freeOutputSlots.pop_back();
    } else {
        slotIndex = static_cast<std::uint32_t>(m_outputSlots.size());
        m_outputSlots.push_back(OutputSlot{});
    }

    OutputSlot& slot = m_outputSlots[slotIndex];
    slot.output = output;
    slot.occupied = true;
    if (slot.generation == 0) {
        slot.generation = 1;
    }

    const OutputId id = OutputId::pack(slotIndex, slot.generation);
    m_outputIds.insert(output, id);
    return id;
}

OutputId KWinHost::existingOutputIdFor(const KWin::LogicalOutput* output) const noexcept
{
    if (!output) {
        return {};
    }
    const auto it = m_outputIds.constFind(output);
    if (it == m_outputIds.constEnd()) {
        return {};
    }
    const OutputId id = it.value();
    const std::uint32_t idx = id.slotIndex();
    if (idx >= m_outputSlots.size()) {
        return {};
    }
    const OutputSlot& slot = m_outputSlots[idx];
    if (!slot.occupied || slot.generation != id.generation() || slot.output.data() != output) {
        return {};
    }
    return id;
}

KWin::LogicalOutput* KWinHost::outputFor(OutputId id) const noexcept
{
    if (!id.isValid()) {
        return nullptr;
    }
    const std::uint32_t idx = id.slotIndex();
    if (idx >= m_outputSlots.size()) {
        return nullptr;
    }
    const OutputSlot& slot = m_outputSlots[idx];
    if (!slot.occupied || slot.generation != id.generation()) {
        return nullptr;
    }
    return slot.output.data();
}

KWin::LogicalOutput* KWinHost::liveOutputFor(OutputId id) const noexcept
{
    KWin::LogicalOutput* out = outputFor(id);
    if (!out || out->isPlaceholder() || !KWin::effects || !KWin::effects->screens().contains(out)) {
        return nullptr;
    }
    return out;
}

void KWinHost::forgetOutput(const KWin::LogicalOutput* output)
{
    if (!output) {
        return;
    }
    const auto it = m_outputIds.find(output);
    if (it == m_outputIds.end()) {
        return;
    }
    const OutputId id = it.value();
    m_outputIds.erase(it);
    retireOutputSlot(id);
}

// ═══════════════════════════════════════════════════════════════════════════════
// Observers
// ═══════════════════════════════════════════════════════════════════════════════

void KWinHost::addObserver(IHostObserver* observer)
{
    if (!observer || m_observers.contains(observer)) {
        return;
    }
    m_observers.append(observer);
}

void KWinHost::removeObserver(IHostObserver* observer)
{
    if (!observer) {
        return;
    }
    m_observers.removeAll(observer);
}

template<typename Fn>
void KWinHost::notifyObservers(Fn&& fn)
{
    const QVector<IHostObserver*> snapshot = m_observers;
    for (IHostObserver* obs : snapshot) {
        if (m_observers.contains(obs)) {
            fn(*obs);
        }
    }
}

// ═══════════════════════════════════════════════════════════════════════════════
// Liveness & Snapshots
// ═══════════════════════════════════════════════════════════════════════════════

bool KWinHost::isWindowAlive(WindowId id) const
{
    return effectWindowFor(id) != nullptr;
}

bool KWinHost::isOutputAlive(OutputId id) const
{
    return liveOutputFor(id) != nullptr;
}

std::optional<WindowSnapshot> KWinHost::windowSnapshot(WindowId id) const
{
    KWin::EffectWindow* ew = effectWindowFor(id);
    if (!ew) {
        return std::nullopt;
    }

    KWin::Window* kw = ew->window();
    KWin::LogicalOutput* out = (kw && kw->moveResizeOutput()) ? kw->moveResizeOutput() : ew->screen();

    WindowSnapshot snap;
    snap.id = id;
    snap.outputId = outputIdFor(out);
    snap.frameGeometry = QRectF(ew->frameGeometry());
    snap.pendingGeometry = kw ? QRectF(kw->moveResizeGeometry()) : snap.frameGeometry;
    if (kw && !kw->isInternal()) {
        snap.minSize = kw->minSize();
        snap.maxSize = kw->maxSize();
    }
    snap.pid = ew->pid();

    WindowStateFlags state = WindowStateFlags::None;
    if (ew->isMinimized()) {
        state |= WindowStateFlags::Minimized;
    }
    if (ew->isFullScreen()) {
        state |= WindowStateFlags::Fullscreen;
    }
    if (ew->isUserMove()) {
        state |= WindowStateFlags::InteractiveMove;
    }
    if (ew->isUserResize()) {
        state |= WindowStateFlags::InteractiveResize;
    }
    if (ew->hasDecoration()) {
        state |= WindowStateFlags::HasServerDecoration;
    }
    if (ew->isOnAllDesktops()) {
        state |= WindowStateFlags::OnAllDesktops;
    }
    if (ew->isOnAllActivities()) {
        state |= WindowStateFlags::OnAllActivities;
    }
    if (ew->isSkipSwitcher()) {
        state |= WindowStateFlags::SkipSwitcher;
    }
    if (KWin::effects && KWin::effects->activeWindow() == ew) {
        state |= WindowStateFlags::Active;
    }
    if (m_effect.windowOwnKeepAbove(ew)) {
        state |= WindowStateFlags::KeepAbove;
    }
    if (kw) {
        const KWin::MaximizeMode maxMode = kw->maximizeMode();
        if (maxMode & KWin::MaximizeHorizontal) {
            state |= WindowStateFlags::MaximizedHorizontal;
        }
        if (maxMode & KWin::MaximizeVertical) {
            state |= WindowStateFlags::MaximizedVertical;
        }
        const KWin::MaximizeMode reqMax = kw->requestedMaximizeMode();
        if (reqMax & KWin::MaximizeHorizontal) {
            state |= WindowStateFlags::RequestedMaximizedHorizontal;
        }
        if (reqMax & KWin::MaximizeVertical) {
            state |= WindowStateFlags::RequestedMaximizedVertical;
        }
        if (kw->isRequestedFullScreen()) {
            state |= WindowStateFlags::RequestedFullscreen;
        }
        if (kw->keepBelow()) {
            state |= WindowStateFlags::KeepBelow;
        }
        if (kw->noBorder()) {
            state |= WindowStateFlags::NoBorder;
        }
        if (kw->userCanSetNoBorder()) {
            state |= WindowStateFlags::UserCanSetNoBorder;
        }
        if (kw->skipTaskbar()) {
            state |= WindowStateFlags::SkipTaskbar;
        }
        if (kw->skipPager()) {
            state |= WindowStateFlags::SkipPager;
        }
    }
    if (ew->isWaylandClient()) {
        snap.protocol = ClientProtocol::Wayland;
    } else if (ew->isX11Client()) {
        snap.protocol = ClientProtocol::X11;
    }
    snap.state = state;

    WindowRoleFlags role = WindowRoleFlags::None;
    if (ew->isNormalWindow()) {
        role |= WindowRoleFlags::Normal;
    }
    if (ew->isDialog()) {
        role |= WindowRoleFlags::Dialog;
    }
    if (ew->isUtility()) {
        role |= WindowRoleFlags::Utility;
    }
    if (ew->isSplash()) {
        role |= WindowRoleFlags::Splash;
    }
    if (ew->isDock()) {
        role |= WindowRoleFlags::Dock;
    }
    if (ew->isDesktop()) {
        role |= WindowRoleFlags::Desktop;
    }
    if (ew->isPopupWindow()) {
        role |= WindowRoleFlags::Popup;
    }
    if (ew->isModal()) {
        role |= WindowRoleFlags::Modal;
    }
    if (ew->isSpecialWindow()) {
        role |= WindowRoleFlags::Special;
    }
    if (kw && kw->isTransient()) {
        role |= WindowRoleFlags::Transient;
    }
    snap.role = role;

    snap.stableId = m_effect.getWindowId(ew);
    snap.appId = ::PhosphorIdentity::WindowId::extractAppId(snap.stableId);
    snap.windowClass = ew->windowClass();
    snap.caption = ew->caption();
    snap.screenId = m_effect.getWindowScreenId(ew);

    const auto dts = ew->desktops();
    snap.desktops.reserve(dts.size());
    for (const KWin::VirtualDesktop* dt : dts) {
        if (dt) {
            snap.desktops.append(dt->id());
        }
    }
    const auto acts = ew->activities();
    snap.activities.reserve(acts.size());
    for (const QString& act : acts) {
        snap.activities.append(act);
    }

    return snap;
}

std::optional<OutputSnapshot> KWinHost::snapshotForOutput(OutputId id, KWin::LogicalOutput* output) const
{
    if (!id.isValid() || !output) {
        return std::nullopt;
    }
    OutputSnapshot snap;
    snap.id = id;
    snap.geometry = QRectF(output->geometry());
    snap.workArea = KWin::effects ? QRectF(KWin::effects->clientArea(KWin::MaximizeArea, output)) : snap.geometry;
    snap.scale = output->scale();
    snap.pixelSize = output->pixelSize();
    snap.refreshRateMilliHz = static_cast<int>(output->refreshRate());
    snap.screenId = m_effect.outputScreenId(output);
    snap.name = output->name();
    return snap;
}

std::optional<OutputSnapshot> KWinHost::outputSnapshot(OutputId id) const
{
    KWin::LogicalOutput* out = liveOutputFor(id);
    if (!out) {
        return std::nullopt;
    }
    return snapshotForOutput(id, out);
}

QVector<WindowId> KWinHost::stackingOrder() const
{
    QVector<WindowId> result;
    if (!KWin::effects) {
        return result;
    }
    const auto windows = KWin::effects->stackingOrder();
    result.reserve(windows.size());
    for (KWin::EffectWindow* ew : windows) {
        if (!ew || ew->isDeleted()) {
            continue;
        }
        const WindowId id = windowIdFor(ew);
        if (id.isValid()) {
            result.append(id);
        }
    }
    return result;
}

WindowId KWinHost::findWindowByStableId(const QString& stableId) const
{
    if (stableId.isEmpty()) {
        return {};
    }
    KWin::EffectWindow* ew = m_effect.findWindowByIdExact(stableId);
    return ew ? windowIdFor(ew) : WindowId{};
}

WindowId KWinHost::activeWindow() const
{
    if (!KWin::effects) {
        return {};
    }
    return windowIdFor(KWin::effects->activeWindow());
}

QPointF KWinHost::cursorPosition() const
{
    return KWin::effects ? KWin::effects->cursorPos() : QPointF();
}

QVector<OutputSnapshot> KWinHost::outputs() const
{
    QVector<OutputSnapshot> result;
    if (!KWin::effects) {
        return result;
    }
    const auto screens = KWin::effects->screens();
    result.reserve(screens.size());
    for (KWin::LogicalOutput* out : screens) {
        if (!out || out->isPlaceholder()) {
            continue;
        }
        const OutputId id = outputIdFor(out);
        if (auto snap = snapshotForOutput(id, out); snap.has_value()) {
            result.append(std::move(*snap));
        }
    }
    return result;
}

OutputId KWinHost::outputAt(const QPointF& point) const
{
    if (!KWin::effects) {
        return {};
    }
    for (KWin::LogicalOutput* out : KWin::effects->screens()) {
        if (out && !out->isPlaceholder() && QRectF(out->geometry()).contains(point)) {
            return outputIdFor(out);
        }
    }
    return {};
}

QString KWinHost::currentDesktop(OutputId outputId) const
{
    if (!KWin::effects) {
        return {};
    }
    if (outputId.isValid()) {
        KWin::LogicalOutput* out = liveOutputFor(outputId);
        if (!out) {
            return {};
        }
        KWin::VirtualDesktop* dt = KWin::effects->currentDesktop(out);
        return dt ? dt->id() : QString();
    }
    KWin::VirtualDesktop* dt = KWin::effects->currentDesktop();
    return dt ? dt->id() : QString();
}

QString KWinHost::currentActivity() const
{
    return KWin::effects ? KWin::effects->currentActivity() : QString();
}

bool KWinHost::isShowingDesktop() const
{
    return PlasmaZonesEffect::isShowingDesktop();
}

// ═══════════════════════════════════════════════════════════════════════════════
// Window Commands
// ═══════════════════════════════════════════════════════════════════════════════

void KWinHost::applyGeometry(WindowId id, const QRectF& geometry, GeometryApplyFlags flags)
{
    KWin::EffectWindow* ew = effectWindowFor(id);
    if (!ew) {
        return;
    }
    if (hasFlag(flags, GeometryApplyFlags::Raw)) {
        if (KWin::Window* kw = ew->window(); kw && !kw->isInternal()) {
            // The effect's own command, like every apply: the frame change
            // must not reach the effect's slots as a KWin request or as a
            // resize of the client's own (the snap hold, the tile hold).
            const auto applyGuard = m_effect.geometryApplyScope();
            const QRect asked = QRectF(kw->moveResizeGeometry()).toRect();
            kw->moveResize(geometry);
            m_effect.noteSnapHoldCommand(ew, geometry.toRect(),
                                         SnapHoldDecisions::answerDueFor(geometry.toRect(), asked));
        }
        return;
    }
    const bool allowDuringDrag = hasFlag(flags, GeometryApplyFlags::Interactive);
    const bool skipAnim = hasFlag(flags, GeometryApplyFlags::SkipAnimation);
    m_effect.applyWindowGeometry(ew, PhosphorCompositor::GeometryHelpers::snapToRect(geometry), allowDuringDrag,
                                 skipAnim);
}

void KWinHost::moveToOutput(WindowId id, OutputId outputId)
{
    KWin::EffectWindow* ew = effectWindowFor(id);
    KWin::LogicalOutput* out = liveOutputFor(outputId);
    if (!ew || !out || !KWin::effects) {
        return;
    }
    KWin::effects->windowToScreen(ew, out);
}

void KWinHost::moveToDesktop(WindowId id, const QString& desktopId)
{
    KWin::EffectWindow* ew = effectWindowFor(id);
    if (!ew || desktopId.isEmpty() || !KWin::effects) {
        return;
    }
    KWin::VirtualDesktopManager* vdm = KWin::VirtualDesktopManager::self();
    if (!vdm) {
        return;
    }
    const auto allDesktops = vdm->desktops();
    for (KWin::VirtualDesktop* dt : allDesktops) {
        if (dt && dt->id() == desktopId) {
            KWin::effects->windowToDesktops(ew, {dt});
            return;
        }
    }
}

void KWinHost::setMaximized(WindowId id, bool horizontal, bool vertical)
{
    KWin::EffectWindow* ew = effectWindowFor(id);
    if (!ew) {
        return;
    }
    KWin::Window* kw = ew->window();
    if (!kw) {
        return;
    }
    KWin::MaximizeMode mode = KWin::MaximizeRestore;
    if (horizontal && vertical) {
        mode = KWin::MaximizeFull;
    } else if (horizontal) {
        mode = KWin::MaximizeHorizontal;
    } else if (vertical) {
        mode = KWin::MaximizeVertical;
    }
    kw->maximize(mode);
}

void KWinHost::setFullscreen(WindowId id, bool fullscreen)
{
    KWin::EffectWindow* ew = effectWindowFor(id);
    if (!ew) {
        return;
    }
    if (KWin::Window* kw = ew->window()) {
        kw->setFullScreen(fullscreen);
    }
}

void KWinHost::setKeepAbove(WindowId id, bool keepAbove)
{
    KWin::EffectWindow* ew = effectWindowFor(id);
    if (!ew) {
        return;
    }
    if (KWin::Window* kw = ew->window()) {
        kw->setKeepAbove(keepAbove);
    }
}

void KWinHost::setKeepBelow(WindowId id, bool keepBelow)
{
    KWin::EffectWindow* ew = effectWindowFor(id);
    if (!ew) {
        return;
    }
    if (KWin::Window* kw = ew->window()) {
        kw->setKeepBelow(keepBelow);
    }
}

void KWinHost::setNoBorder(WindowId id, bool noBorder)
{
    KWin::EffectWindow* ew = effectWindowFor(id);
    if (!ew) {
        return;
    }
    if (KWin::Window* kw = ew->window()) {
        // The decoration the hide takes away: the frame of the window has it
        // again when the title bar comes back (noteTitleBarHidden). It is
        // read before the hide, and kept only when the hide took effect. A
        // KWin rule can force the border to stay.
        const QMargins decoration = kw->isDecorated() ? kw->frameMargins() : QMargins();
        const bool hadNoBorder = kw->noBorder();
        {
            const auto applyGuard = m_effect.geometryApplyScope();
            kw->setNoBorder(noBorder);
        }
        m_effect.noteTitleBarHidden(ew, noBorder && kw->noBorder() ? decoration : QMargins());
        // A border change is a command: KWin configures the client again,
        // and the commit that answers it is not a resize of the client's own.
        // The window keeps its zone. A call that changed nothing (a KWin rule
        // that forces the border, or the state that the window has) gets no
        // answer.
        if (const QRect zone = m_effect.snapHoldZone(ew); zone.isValid()) {
            m_effect.noteSnapHoldCommand(ew, zone, kw->noBorder() != hadNoBorder);
        }
    }
}

void KWinHost::activateWindow(WindowId id)
{
    KWin::EffectWindow* ew = effectWindowFor(id);
    if (!ew || !KWin::effects) {
        return;
    }
    if (PlasmaZonesEffect::isShowingDesktop()) {
        qCDebug(lcEffect) << "KWinHost::activateWindow: dropped during show desktop";
        return;
    }
    KWin::effects->activateWindow(ew);
}

void KWinHost::raiseWindow(WindowId id)
{
    KWin::EffectWindow* ew = effectWindowFor(id);
    if (!ew) {
        return;
    }
    if (KWin::Window* kw = ew->window()) {
        if (KWin::Workspace* ws = KWin::Workspace::self()) {
            ws->raiseWindow(kw);
        }
    }
}

// ═══════════════════════════════════════════════════════════════════════════════
// Clock, Per-Output Timers, and Repaint
// ═══════════════════════════════════════════════════════════════════════════════

std::int64_t KWinHost::monotonicMs() const
{
    return static_cast<std::int64_t>(m_clock.elapsed());
}

TimerToken KWinHost::scheduleOutputTimer(OutputId outputId, int delayMs)
{
    if (!isOutputAlive(outputId)) {
        return {};
    }
    const TimerToken token{m_nextTimerToken++};
    if (m_nextTimerToken == 0) {
        m_nextTimerToken = 1;
    }

    auto timer = std::make_unique<QTimer>();
    timer->setSingleShot(true);
    const int clampedDelay = std::max(0, delayMs);
    QTimer* rawTimer = timer.get();

    QObject::connect(rawTimer, &QTimer::timeout, [this, token, outputId]() {
        // Erase entry before notifying observers so re-entrant cancel/schedule is safe.
        const auto it = std::find_if(m_timers.begin(), m_timers.end(), [token](const PendingTimer& e) {
            return e.token == token;
        });
        std::unique_ptr<QTimer> finishedTimer;
        if (it != m_timers.end()) {
            finishedTimer = std::move(it->timer);
            m_timers.erase(it);
        }
        if (isOutputAlive(outputId)) {
            notifyObservers([outputId, token](IHostObserver& obs) {
                obs.onOutputTimerFired(outputId, token);
            });
        }
        // Defer QTimer deletion until after its timeout signal returns.
        if (finishedTimer) {
            finishedTimer.release()->deleteLater();
        }
    });

    m_timers.push_back(PendingTimer{
        .token = token,
        .outputId = outputId,
        .timer = std::move(timer),
    });
    rawTimer->start(clampedDelay);
    return token;
}

void KWinHost::cancelOutputTimer(TimerToken token)
{
    if (!token.isValid()) {
        return;
    }
    const auto it = std::find_if(m_timers.begin(), m_timers.end(), [token](const PendingTimer& e) {
        return e.token == token;
    });
    if (it != m_timers.end()) {
        if (it->timer) {
            it->timer->stop();
        }
        m_timers.erase(it);
    }
}

void KWinHost::requestRepaint(OutputId outputId)
{
    if (!KWin::effects) {
        return;
    }
    if (outputId.isValid()) {
        if (KWin::LogicalOutput* out = liveOutputFor(outputId)) {
            KWin::effects->addRepaint(out->geometry());
        }
        return;
    }
    KWin::effects->addRepaintFull();
}

} // namespace PlasmaZones
