// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <PhosphorAnimation/AnimationController.h>

#include <QMarginsF>
#include <QRectF>

#include <functional>
#include <optional>

namespace KWin {
class EffectWindow;
class LogicalOutput;
class WindowPaintData;
} // namespace KWin

namespace PlasmaZones {

/**
 * @brief KWin window snap-animation controller.
 *
 * Adapts PhosphorAnimation::AnimationController<KWin::EffectWindow*> to KWin's
 * per-output motion clocks, damage scheduling, and WindowPaintData transform
 * pipeline.
 */
class WindowAnimator final : public PhosphorAnimation::AnimationController<KWin::EffectWindow*>
{
public:
    WindowAnimator() = default;
    ~WindowAnimator() override = default;

    WindowAnimator(const WindowAnimator&) = delete;
    WindowAnimator& operator=(const WindowAnimator&) = delete;

    // ─── Callbacks ───

    using OutputClockResolver = std::function<PhosphorAnimation::IMotionClock*(KWin::LogicalOutput*)>;
    using AnimationCompleteCallback = std::function<void(KWin::EffectWindow*)>;

    void setOutputClockResolver(OutputClockResolver resolver);
    void setOnAnimationCompleteCallback(AnimationCompleteCallback callback);

    // ─── Configuration overrides ───

    /// Reap in-flight animations when disabled so stale trajectories cannot
    /// conflict with immediate geometry commits.
    void setEnabled(bool enabled);

    /// Reset non-finite or non-positive durations to library default instead
    /// of clamping to zero.
    void setDuration(qreal ms);

    /// Start an animation, normalizing non-positive override durations to
    /// library default before delegating to AnimationController.
    bool startAnimation(KWin::EffectWindow* handle, const QRectF& oldFrame, const QRectF& newFrame,
                        const PhosphorAnimation::Profile* profileOverride = nullptr);

    // ─── KWin paint integration ───

    void applyTransform(KWin::EffectWindow* window, KWin::WindowPaintData& data) const;

protected:
    void onAnimationStarted(KWin::EffectWindow* window, const PhosphorAnimation::AnimatedValue<QRectF>& anim) override;
    void onAnimationComplete(KWin::EffectWindow* window, const PhosphorAnimation::AnimatedValue<QRectF>& anim) override;
    void onAnimationReplaced(KWin::EffectWindow* window,
                             const PhosphorAnimation::AnimatedValue<QRectF>& displaced) override;
    void onAnimationRetargeted(KWin::EffectWindow* window,
                               const PhosphorAnimation::AnimatedValue<QRectF>& anim) override;
    void onAnimationReaped(KWin::EffectWindow* window, const PhosphorAnimation::AnimatedValue<QRectF>& anim) override;
    void onAnimationAbandoned(KWin::EffectWindow* window,
                              const PhosphorAnimation::AnimatedValue<QRectF>& anim) override;
    void onRepaintNeeded(KWin::EffectWindow* window, const QRectF& bounds) const override;
    bool isHandleValid(KWin::EffectWindow* window) const override;
    QMarginsF expandedPadding(KWin::EffectWindow* window,
                              const PhosphorAnimation::AnimatedValue<QRectF>& anim) const override;
    PhosphorAnimation::IMotionClock* clockForHandle(KWin::EffectWindow* window) const override;
    std::optional<int> resolveMaxLifetimeMs(const PhosphorAnimation::Profile& profile) const override;

private:
    OutputClockResolver m_outputClockResolver;
    AnimationCompleteCallback m_onAnimationCompleteCallback;
};

} // namespace PlasmaZones
