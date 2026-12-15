// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorCompositor/IHost.h>

#include <QElapsedTimer>
#include <QHash>
#include <QPointer>
#include <QTimer>
#include <QVector>

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace KWin {
class EffectWindow;
class LogicalOutput;
} // namespace KWin

namespace PlasmaZones {

class PlasmaZonesEffect;

/**
 * @brief KWin implementation of PhosphorCompositor::IHost.
 *
 * Maps KWin::EffectWindow* and KWin::LogicalOutput* onto generational
 * WindowId and OutputId handles backed by QPointer liveness guards so stale
 * handles never dereference destroyed compositor objects.
 */
class KWinHost final : public PhosphorCompositor::IHost
{
public:
    explicit KWinHost(PlasmaZonesEffect& effect);
    ~KWinHost() override;

    // ═══════════════════════════════════════════════════════════════════
    // KWin handle mapping and lifecycle hooks
    // ═══════════════════════════════════════════════════════════════════

    /// Return the live WindowId for @p w, allocating a generational slot if needed.
    /// Returns an invalid WindowId for nullptr or deleted windows.
    [[nodiscard]] PhosphorCompositor::WindowId windowIdFor(KWin::EffectWindow* w) const;

    /// Return an already-assigned WindowId for @p w without allocating.
    /// Still resolves during windowClosed before forgetWindow() retires the slot.
    [[nodiscard]] PhosphorCompositor::WindowId existingWindowIdFor(const KWin::EffectWindow* w) const noexcept;

    /// Resolve @p id back to a live non-deleted EffectWindow*, or nullptr if stale.
    [[nodiscard]] KWin::EffectWindow* effectWindowFor(PhosphorCompositor::WindowId id) const noexcept;

    /// Retire @p w's slot and bump its generation so any previously issued WindowId
    /// immediately becomes stale.
    void forgetWindow(const KWin::EffectWindow* w);

    /// Return the live OutputId for @p output, allocating a generational slot if needed.
    /// Returns an invalid OutputId for nullptr or placeholder/untracked outputs.
    [[nodiscard]] PhosphorCompositor::OutputId outputIdFor(KWin::LogicalOutput* output) const;

    /// Return an already-assigned OutputId for @p output without allocating.
    [[nodiscard]] PhosphorCompositor::OutputId existingOutputIdFor(const KWin::LogicalOutput* output) const noexcept;

    /// Resolve @p id back to a tracked LogicalOutput*, or nullptr if stale.
    [[nodiscard]] KWin::LogicalOutput* outputFor(PhosphorCompositor::OutputId id) const noexcept;

    /// Retire @p output's slot, bump its generation, and cancel pending output timers.
    void forgetOutput(const KWin::LogicalOutput* output);

    // ═══════════════════════════════════════════════════════════════════
    // IHost implementation
    // ═══════════════════════════════════════════════════════════════════

    void addObserver(PhosphorCompositor::IHostObserver* observer) override;
    void removeObserver(PhosphorCompositor::IHostObserver* observer) override;

    [[nodiscard]] bool isWindowAlive(PhosphorCompositor::WindowId id) const override;
    [[nodiscard]] bool isOutputAlive(PhosphorCompositor::OutputId id) const override;

    [[nodiscard]] std::optional<PhosphorCompositor::WindowSnapshot>
    windowSnapshot(PhosphorCompositor::WindowId id) const override;
    [[nodiscard]] std::optional<PhosphorCompositor::OutputSnapshot>
    outputSnapshot(PhosphorCompositor::OutputId id) const override;

    [[nodiscard]] QVector<PhosphorCompositor::WindowId> stackingOrder() const override;
    [[nodiscard]] PhosphorCompositor::WindowId findWindowByStableId(const QString& stableId) const override;
    [[nodiscard]] PhosphorCompositor::WindowId activeWindow() const override;
    [[nodiscard]] QPointF cursorPosition() const override;

    [[nodiscard]] QVector<PhosphorCompositor::OutputSnapshot> outputs() const override;
    [[nodiscard]] PhosphorCompositor::OutputId outputAt(const QPointF& point) const override;

    [[nodiscard]] QString currentDesktop(PhosphorCompositor::OutputId outputId) const override;
    [[nodiscard]] QString currentActivity() const override;
    [[nodiscard]] bool isShowingDesktop() const override;

    void applyGeometry(PhosphorCompositor::WindowId id, const QRectF& geometry,
                       PhosphorCompositor::GeometryApplyFlags flags) override;
    void moveToOutput(PhosphorCompositor::WindowId id, PhosphorCompositor::OutputId outputId) override;
    void moveToDesktop(PhosphorCompositor::WindowId id, const QString& desktopId) override;
    void setMaximized(PhosphorCompositor::WindowId id, bool horizontal, bool vertical) override;
    void setFullscreen(PhosphorCompositor::WindowId id, bool fullscreen) override;
    void setKeepAbove(PhosphorCompositor::WindowId id, bool keepAbove) override;
    void setKeepBelow(PhosphorCompositor::WindowId id, bool keepBelow) override;
    void setNoBorder(PhosphorCompositor::WindowId id, bool noBorder) override;
    void activateWindow(PhosphorCompositor::WindowId id) override;
    void raiseWindow(PhosphorCompositor::WindowId id) override;

    [[nodiscard]] std::int64_t monotonicMs() const override;
    [[nodiscard]] PhosphorCompositor::TimerToken scheduleOutputTimer(PhosphorCompositor::OutputId outputId,
                                                                     int delayMs) override;
    void cancelOutputTimer(PhosphorCompositor::TimerToken token) override;
    void requestRepaint(PhosphorCompositor::OutputId outputId) override;

private:
    struct WindowSlot
    {
        QPointer<KWin::EffectWindow> window;
        std::uint32_t generation = 1;
        bool occupied = false;
    };

    struct OutputSlot
    {
        QPointer<KWin::LogicalOutput> output;
        std::uint32_t generation = 1;
        bool occupied = false;
    };

    struct PendingTimer
    {
        PhosphorCompositor::TimerToken token;
        PhosphorCompositor::OutputId outputId;
        std::unique_ptr<QTimer> timer;
    };

    template<typename Fn>
    void notifyObservers(Fn&& fn);

    void retireWindowSlot(PhosphorCompositor::WindowId id) const noexcept;
    void retireOutputSlot(PhosphorCompositor::OutputId id) const;
    [[nodiscard]] KWin::LogicalOutput* liveOutputFor(PhosphorCompositor::OutputId id) const noexcept;
    [[nodiscard]] std::optional<PhosphorCompositor::OutputSnapshot>
    snapshotForOutput(PhosphorCompositor::OutputId id, KWin::LogicalOutput* output) const;

    PlasmaZonesEffect& m_effect;
    QElapsedTimer m_clock;

    // Mutable slot tables allow const IHost query methods (stackingOrder,
    // outputs, outputAt, activeWindow, windowSnapshot) to mint generational
    // IDs on first observation without mutating compositor state.
    mutable std::vector<WindowSlot> m_windowSlots;
    mutable std::vector<std::uint32_t> m_freeWindowSlots;
    mutable QHash<const KWin::EffectWindow*, PhosphorCompositor::WindowId> m_windowIds;

    mutable std::vector<OutputSlot> m_outputSlots;
    mutable std::vector<std::uint32_t> m_freeOutputSlots;
    mutable QHash<const KWin::LogicalOutput*, PhosphorCompositor::OutputId> m_outputIds;

    QVector<PhosphorCompositor::IHostObserver*> m_observers;
    std::uint64_t m_nextTimerToken = 1;
    mutable std::vector<PendingTimer> m_timers;
};

} // namespace PlasmaZones
