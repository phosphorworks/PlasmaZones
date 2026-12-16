// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "desktoplegkind.h"

#include <PhosphorAnimation/AnimationShaderContract.h> // kMaxCustomParams
#include <PhosphorAnimation/Curve.h> // per-event timing curve + CurveState

#include <QHash> // std::hash<QString> specialization (used by the unordered_map key below)
#include <QRectF>
#include <QString>
#include <QVariant> // QVariantMap
#include <QVector4D>

#include <array>
#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

namespace KWin {
class EffectWindow;
class EffectWindowVisibleRef;
class GLShader;
class GLTexture;
class LogicalOutput;
class RenderTarget;
class RenderViewport;
class Region;
class VirtualDesktop;
}

namespace PlasmaZones {

class PlasmaZonesEffect;

/// Full-screen two-texture transitions: virtual-desktop switch + show-desktop peek.
///
/// Unlike the per-window shader transitions (ShaderTransitionManager, which runs
/// on the OffscreenEffect's redirected per-window quad), these are full-screen
/// TWO-texture blends: two per-output scene captures cross-faded with a
/// desktop-class transition shader (packs/animation/<id>, appliesTo
/// ["desktop"], sampling uFromDesktop / uToDesktop via desktop_transition.glsl).
/// A desktop SWITCH blends the OUTGOING desktop into the INCOMING one; a
/// show-desktop PEEK blends the windows scene into the bare desktop, forwards
/// on the hide leg and backwards on the show leg, driven by the same shader
/// node (`desktop.peek`).
///
/// The effect owns one instance. On `desktopChanged` / `showingDesktopChanged`
/// the effect resolves the `desktop.switch` / `desktop.peek` shader from the
/// shader profile tree and calls begin() / beginPeek(). With no shader assigned
/// begin() returns immediately, while beginPeek() still reaps any live peek leg
/// (see its empty-id contract below). Either way KWin's normal behavior
/// proceeds. When a transition does start the manager forces a full-screen paint
/// via the mask and routes paintScreen through paintOutput(), which draws the
/// blend instead of the live scene until progress reaches 1.
///
/// Both sides of the blend are live. paintOutput renders each endpoint again
/// on every frame (the incoming desktop through the scene, the outgoing one
/// window by window), so a client that draws, or a window that moves, shows
/// during the transition as it does with KWin's Slide. The outgoing windows
/// get a visibility reference for the switch, so that KWin does not suspend
/// their clients. The pass also draws the cursor itself, on top of the blend:
/// it holds KWin's cursor hidden while it paints the output under the pointer,
/// so the scene walk of the incoming capture leaves the cursor out. Without
/// this the cursor was in the incoming capture and stood still on the screen
/// until the switch ended (a pass that replaces the frame never reaches the
/// scene's overlay item, and the switch blocks the cursor plane).
///
/// A new switch during a switch continues from the picture on the screen (a
/// retarget): the displaced leg goes on blending below the new one, as its
/// outgoing side, until its own lifetime ends.
///
/// The fullscreen claim differs per kind. A desktop SWITCH claims
/// `setActiveFullScreenEffect(m_effect)` so KWin's built-in Slide bows out —
/// taken only when no other effect holds the screen, released only while KWin
/// still reports it as ours. A PEEK never touches the claim:
/// EffectsHandler::setActiveFullScreenEffect itself cancels show desktop on
/// every null↔non-null transition, so claiming from the showingDesktopChanged
/// handler would re-entrantly unhide every window (the "animation plays but
/// windows don't hide" bug). beginPeek instead bows out if another effect
/// already holds the screen. Suppressing KWin's show-desktop script effects
/// doesn't need the claim either (windowaperture / eyeonscreen never consult
/// it) — those are unloaded by syncStockEffectSuppression while a peek
/// pack is assigned, which also keeps the peek captures free of their
/// transforms.
class DesktopTransitionManager
{
public:
    explicit DesktopTransitionManager(PlasmaZonesEffect* effect);
    ~DesktopTransitionManager();

    DesktopTransitionManager(const DesktopTransitionManager&) = delete;
    DesktopTransitionManager& operator=(const DesktopTransitionManager&) = delete;

    /// Start a transition. @p output is the switched output, or nullptr for a
    /// global (all-output) switch — in which case every output transitions from
    /// @p from to @p to. Resolves nothing itself: the caller passes the already
    /// resolved @p effectId (empty → no-op), @p params (the profile's effective
    /// pack parameters, translated into the customParams/customColors pools),
    /// @p durationMs (the motion-cascade resolved duration; floored into the
    /// animation envelope, so even a 0 becomes a sane minimum) and the optional
    /// @p progressCurve (the node's timing curve; null → linear iTime). Every
    /// resolved lifetime is clamped into the animation envelope. Capture is
    /// deferred to the first paintOutput() for each output, where a live GL
    /// context exists.
    void begin(KWin::VirtualDesktop* from, KWin::VirtualDesktop* to, KWin::LogicalOutput* output,
               const QString& effectId, const QVariantMap& params, int durationMs,
               std::shared_ptr<const PhosphorAnimation::Curve> progressCurve = nullptr);

    /// Start a show-desktop peek transition on every output. @p showing follows
    /// EffectsHandler::showingDesktopChanged: true is the HIDE leg, false the
    /// SHOW leg. Inputs mirror begin() and are resolved by the caller from the
    /// `desktop.peek` node.
    ///
    /// Both legs share ONE endpoint pair — FROM = the windows scene, TO = the
    /// bare desktop — and differ only in the direction time runs: the hide leg
    /// drives progress 0 → 1, the show leg 1 → 0, so the show leg is literally
    /// the hide leg played backwards and an asymmetric pack retraces its own
    /// motion (see legProgress for why swapping the textures with forward
    /// progress would NOT be equivalent). The show leg takes its TO from the
    /// bare-desktop texture the hide leg cached per output, because that scene
    /// cannot be rendered again once the windows are back. It renders its FROM
    /// live on every frame, since KWin unhides the windows before the signal. Outputs with no usable cache entry are
    /// skipped and settle instantly.
    ///
    /// An EMPTY @p effectId is NOT a no-op: it reaps any live peek leg and drops
    /// the bare-desktop cache, then returns. Callers rely on this — the
    /// showingDesktopChanged handler calls beginPeek unconditionally, with an
    /// empty id when no pack is runnable, so that clearing the pack mid-peek
    /// tears the leg down instead of stranding it. The same reap runs on every
    /// other bail-out (a foreign fullscreen claim, a pack that failed to
    /// prepare).
    void beginPeek(bool showing, const QString& effectId, const QVariantMap& params, int durationMs,
                   std::shared_ptr<const PhosphorAnimation::Curve> progressCurve = nullptr);

    /// True while any output has a live transition. Feeds PlasmaZonesEffect::isActive()
    /// so KWin keeps the effect in the paint chain.
    bool isRunning() const
    {
        return !m_active.empty();
    }

    /// True while @p screen specifically has a live transition. prePaintScreen gates
    /// the full-screen PAINT_SCREEN_TRANSFORMED mask on this so a per-output switch
    /// (Plasma 6.7 per-output desktops) doesn't force every NON-transitioning output
    /// through the transformed-paint path for the transition's duration.
    bool isRunningForOutput(KWin::LogicalOutput* screen) const
    {
        return m_active.find(screen) != m_active.end();
    }

    /// True while the manager holds compositor state that only its paint
    /// hooks give back: KWin's cursor hidden, or a visibility reference on an
    /// outgoing window. Both outlive the last leg by one frame, because they
    /// are released from postPaintScreen (scheduleRepaints). Feeds
    /// PlasmaZonesEffect::isActive() with isRunning(), so the effect stays in
    /// the chain for the frame that releases them.
    bool holdsCompositorState() const
    {
        return m_cursorHidden || !m_visibleRefs.empty();
    }

    /// True while this pass holds KWin's cursor hidden to draw its own copy.
    /// The pointer pass reads it so that the raised hide counter does not
    /// read as a pointer that went away (PointerDecorationPass::cursorSpriteGone).
    bool holdsCursorHide() const
    {
        return m_cursorHidden;
    }

    /// Show KWin's cursor again once no live leg paints the output under the
    /// pointer. A no-op unless this manager holds the hide. The effect calls it
    /// before it paints an output that has no leg, so that a pointer that moved
    /// there from a switching output is drawn in that same paint.
    void updateCursorHiding();

    /// True when a scene walk must skip @p w: the manager holds a visibility
    /// reference on it for a switch, and it is off the current desktop. The
    /// pass draws it itself into the outgoing side (@p directDrive). See
    /// desktopPassCullsWindow. prePaintWindow also marks such a window
    /// translucent, so that its opaque region culls nothing it does not draw.
    bool cullsWindow(const KWin::EffectWindow* w, bool directDrive) const;

    /// Drop the visibility reference on a window that KWin deletes. Wired to
    /// EffectsHandler::windowDeleted.
    void windowDeleted(KWin::EffectWindow* w);

    /// Paint one output's transition. Returns true when the blend was drawn (the
    /// caller must then SKIP the normal scene paint for this output); false when
    /// this output has no live transition (or it just settled) and the normal
    /// KWin scene paint should proceed. Performs the deferred capture on the
    /// first call for an output, advances progress, and tears the output's
    /// transition down when it completes.
    bool paintOutput(const KWin::RenderTarget& renderTarget, const KWin::RenderViewport& viewport, int mask,
                     const KWin::Region& deviceRegion, KWin::LogicalOutput* screen);

    /// Schedule the next frame while any transition is live (called from
    /// postPaintScreen). No-op when idle.
    ///
    /// Also REAPS transitions whose lifetime has run out. paintOutput() settles an
    /// output only when that output is painted, so an output that stops being
    /// painted mid-transition (DPMS-asleep but still enabled, or one KWin has
    /// stopped rendering) would never settle while a sibling output kept painting:
    /// m_active would never empty, the active-fullscreen-effect claim would never
    /// release, and Slide/Overview/Cube would stay suppressed for the rest of the
    /// session. postPaintScreen runs regardless of which output painted, so the
    /// wall-clock reap here makes settling independent of being painted.
    void scheduleRepaints();

    /// Drop every compiled desktop-transition shader so the next switch recompiles
    /// against freshly reloaded pack source. Called from the AnimationShaderRegistry
    /// hot-reload handler: desktop packs are served by the SAME registry as the
    /// per-window effects, so editing a `desktop.switch` pack must invalidate this
    /// cache too (the per-window ShaderTransitionManager cache clears in the same
    /// handler). Makes the compositor context current to free the GLShaders.
    void invalidateShaderCache();

    /// Drop any live transition with a leg that blends @p desktop, which was
    /// just removed from the pager. begin() stores raw VirtualDesktop* pointers
    /// that renderDesktopInto() compares on every frame; a removed desktop
    /// leaves them dangling, so reap the entry (releasing the fullscreen claim
    /// when the last one goes). Wired to EffectsHandler::desktopRemoved.
    void desktopRemoved(KWin::VirtualDesktop* desktop);

    /// End @p screen's live desktop-switch leg, if it has one, and leave a peek
    /// leg alone. Called when the daemon corrects that output's desktop: the
    /// user's own switch the correction undoes would otherwise go on blending
    /// toward a desktop the output no longer shows (F242).
    void cancelSwitch(KWin::LogicalOutput* screen);

    /// Drop a removed output's live transition (if any). Called from the effect's
    /// screenRemoved handler: a disconnected LogicalOutput* left in m_active would
    /// dangle — paintOutput()/scheduleRepaints() deref the key, and the fullscreen
    /// claim would never release once its output vanished. Releases the claim when
    /// the last transition goes.
    void outputRemoved(KWin::LogicalOutput* screen);

    /// Drop all live transitions and release GL resources (effect teardown /
    /// compositor reset). Clears the active-fullscreen-effect claim.
    void reset();

private:
    /// What a transition blends. Switch reconstructs the outgoing desktop and
    /// captures the incoming live scene. Both peek legs share ONE endpoint
    /// pair and differ only in the direction time runs: FROM = the windows
    /// scene (reconstructed on the hide leg from the just-hidden windows held
    /// renderable, captured live on the show leg — they are back by then), TO
    /// = the bare desktop (captured live on the hide leg, replayed from the
    /// per-output cache on the show leg — it cannot be re-captured once the
    /// windows return).
    using Kind = DesktopLegKind;

    struct OutputTransition
    {
        Kind kind = Kind::Switch;
        // Outgoing desktop for Kind::Switch (renderDesktopInto compares it on
        // every frame, see desktopRemoved). Stays null for the peek kinds — they reference no
        // desktop, so desktop removal never reaps them.
        KWin::VirtualDesktop* from = nullptr;
        // Incoming desktop for Kind::Switch. The live leg of an output takes
        // its incoming side from the scene, so it reads this only once it is
        // displaced, to render that desktop window by window.
        KWin::VirtualDesktop* to = nullptr;
        // shared_ptr, not unique_ptr: the peek hide leg shares its bare-desktop
        // capture with m_peekDesktopCache, which outlives the transition to feed
        // the show leg. The switch kind still holds the only reference.
        std::shared_ptr<KWin::GLTexture> fromTex;
        std::shared_ptr<KWin::GLTexture> toTex;
        QString effectId;
        // Resolved p_<name> values packed into customParams[] slots (metadata
        // defaults merged with the profile's overrides). Same value for every
        // output in one begin(); copied per-output for the paint upload.
        std::array<QVector4D, PhosphorAnimationShaders::AnimationShaderContract::kMaxCustomParams> customParams{};
        // Resolved color params packed into customColors[] slots as normalized
        // rgba, in declaration order — the color pool the per-window path also
        // uploads (see shader_transitions.cpp). A `"type":"color"` pack param's
        // `p_<name>` define resolves to `customColors[N]`, so without this a
        // desktop pack's colors read transparent black.
        std::array<QVector4D, PhosphorAnimationShaders::AnimationShaderContract::kMaxCustomColors> customColors{};
        // Actual switch direction for direction-aware packs: wrap-corrected
        // desktop-grid delta in cells (.xy, +x = one column right, +y = one
        // row down) and the same delta normalized (.zw). Zeros when the grid
        // positions could not be resolved. Computed once in begin(), uploaded
        // as `iSwitchDelta` (declared in desktop_transition.glsl).
        QVector4D switchDelta;
        qint64 startTimeMs = 0;
        int durationMs = 0;
        // Per-event timing curve, resolved through the cascade
        // `global → desktop → desktop.switch` or `→ desktop.peek` for whichever
        // event began this leg. paintOutput eases the linear
        // `elapsed / durationMs` through it before uploading iTime, so the node's
        // curve (e.g. "Ease Out") shapes the transition exactly as it shapes the
        // per-window shader path. Null → linear iTime.
        std::shared_ptr<const PhosphorAnimation::Curve> progressCurve;
        // Integration state for a STATEFUL (spring) progressCurve; stepped toward
        // target 1 by the inter-frame dt in paintOutput. Unused for stateless.
        // A peek leg displaced by its opposite re-seeds this mirrored
        // (value = 1 - old, velocity negated) — see beginPeek, which is where the
        // resume for a spring lives, since a spring reads nothing from the clock.
        PhosphorAnimation::CurveState progressCurveState;
        // Previous paintOutput tick time (shader-clock ms) for the spring dt.
        // -1 = no prior paint (first step gets dt 0).
        qint64 lastPaintTimeMs = -1;
        // Monotonic paint counter uploaded as iFrame, so glitch-style desktop
        // packs get a per-frame stutter that is independent of the linear iTime
        // progress — matching the canonical animation contract's iFrame.
        int frameCount = 0;
        // Per-leg random seed uploaded as iLegSeed, in [0, 1). Drawn in the
        // shared resolve prologue. The outputs of one switch share one value
        // through m_switchSeedMemo, because KWin reports a global switch as
        // one begin() per output. The outputs of one peek leg share the
        // prototype's value. The next leg draws a new one. A peek leg that
        // resumes the displaced one continues its visible motion, so every
        // output of it takes that leg's seed (see beginPeek).
        float legSeed = 0.0f;
        // True once the leg set up its endpoints on a paint. The endpoints
        // are rendered again on every paint after that; this marks only the
        // first one (a show leg takes its cached bare desktop then).
        bool captured = false;
        // The switch legs that this one retargeted from, oldest first
        // (Kind::Switch only). Each one renders into the outgoing side of the
        // next, and the newest into this leg's outgoing side, so the picture
        // continues from what was on the screen. A leg leaves when its own
        // lifetime ends (see displacedLegsToDrop).
        std::vector<OutputTransition> displaced;
    };

    /// An array of @p N uniform locations, every slot "unset" (-1).
    template<std::size_t N>
    static constexpr std::array<int, N> makeUnsetLocations()
    {
        std::array<int, N> locs{};
        for (int& loc : locs) {
            loc = -1;
        }
        return locs;
    }

    /// Compiled desktop-transition shader + cached uniform locations. Keyed by
    /// effectId, mirroring ShaderTransitionManager's per-effect cache.
    struct CompiledDesktopShader
    {
        std::unique_ptr<KWin::GLShader> shader; // null == compile failed (sentinel, don't retry)
        int iFromDesktopLoc = -1;
        int iToDesktopLoc = -1;
        int iTimeLoc = -1;
        int iResolutionLoc = -1;
        int iFrameLoc = -1;
        int iLegSeedLoc = -1;
        int iSwitchDeltaLoc = -1;
        // customParams[slot] / customColors[slot] uniform locations (-1 when the
        // shader omits the slot — the GLSL compiler prunes unreferenced ones).
        // Filled with -1 rather than left value-initialized: `{}` would default
        // every slot to 0, which is a VALID location, so an early-out between the
        // cache emplace and the location loop would hand out slot 0 for every
        // pruned uniform. The scalar members above default to -1 for the same
        // reason; these have to agree with them.
        std::array<int, PhosphorAnimationShaders::AnimationShaderContract::kMaxCustomParams> customParamsLoc =
            makeUnsetLocations<PhosphorAnimationShaders::AnimationShaderContract::kMaxCustomParams>();
        std::array<int, PhosphorAnimationShaders::AnimationShaderContract::kMaxCustomColors> customColorsLoc =
            makeUnsetLocations<PhosphorAnimationShaders::AnimationShaderContract::kMaxCustomColors>();
    };

    /// Make @p tex a texture that an endpoint of @p outputTarget can be
    /// rendered into: the output's device size, and the capture format of the
    /// target (see TransitionPass::captureFormatFor). Keeps the texture when it
    /// already fits, so a leg renders into the same textures on every frame.
    /// Returns false on allocation failure.
    static bool ensureEndpointTexture(std::shared_ptr<KWin::GLTexture>& tex, const KWin::RenderTarget& outputTarget,
                                      const KWin::RenderViewport& outputViewport);

    /// Render every window on @p desktop that intersects @p screen into @p tex,
    /// bottom-to-top in stacking order (wallpaper included — it is an
    /// on-all-desktops window). Used for a desktop that is not the live scene:
    /// the OUTGOING desktop of a switch, and both desktops of a displaced leg.
    /// Their windows are not in the scene walk, so they are drawn through the
    /// per-window pipeline. Returns false when the composite failed.
    ///
    /// @p outputTarget is the ON-SCREEN target this capture is blended into. It
    /// supplies the color space, so the blend is a pass-through rather than a
    /// conversion. See TransitionPass::captureFormatFor.
    [[nodiscard]] bool renderDesktopInto(KWin::GLTexture* tex, KWin::VirtualDesktop* desktop,
                                         KWin::LogicalOutput* screen, const KWin::RenderTarget& outputTarget);

    /// Render the LIVE composited scene for @p screen into @p tex via
    /// effects->paintScreen. Used for the INCOMING desktop: it is the current
    /// desktop after the switch, so the scene composite is the correct,
    /// reliable source. Returns false when the scene paint failed.
    [[nodiscard]] bool renderLiveSceneInto(KWin::GLTexture* tex, int mask, KWin::LogicalOutput* screen,
                                           const KWin::RenderTarget& outputTarget);

    /// The peek hide leg's FROM endpoint, rendered into @p tex: the bare
    /// desktop with every show-desktop-hidden window composited back on top
    /// through the direct per-window path, the same way renderDesktopInto
    /// reconstructs the outgoing desktop (the windows are already out of this
    /// frame's scene walk by the time showingDesktopChanged fires, so a live
    /// capture cannot include them; visibility refs cannot do the job either — a
    /// ref taken during paintOutput only affects the NEXT frame's scene walk).
    ///
    /// @p bareDesktop is the TO texture of this frame: it is blitted in as the
    /// base layer when the hardware supports framebuffer blits, so the
    /// bare-desktop scene is rendered once per frame, not twice. On a no-blit
    /// GPU the base layer re-renders via effects->paintScreen instead —
    /// identical output, one extra scene pass.
    [[nodiscard]] bool renderPeekWindowsSceneInto(KWin::GLTexture* tex, KWin::GLTexture* bareDesktop, int mask,
                                                  KWin::LogicalOutput* screen, const KWin::RenderTarget& outputTarget);

    /// Render the endpoints of @p tr for this frame, per kind. A switch renders
    /// its displaced legs first, each into the outgoing side of the next.
    /// Returns false when an endpoint could not be rendered: the caller then
    /// abandons the output.
    [[nodiscard]] bool renderEndpoints(OutputTransition& tr, int mask, KWin::LogicalOutput* screen,
                                       const KWin::RenderTarget& renderTarget, const KWin::RenderViewport& viewport);

    /// The eased progress of @p tr at @p nowMs, uploaded as iTime. Steps a
    /// stateful curve once (see ShaderInternal::easeProgress).
    static float legProgress(OutputTransition& tr, qint64 nowMs);

    /// Blend @p tr at progress @p t into the CURRENT framebuffer, sized
    /// @p targetSize, projected by @p viewport. Binds and unbinds both endpoint
    /// textures.
    void drawBlend(const CompiledDesktopShader& cs, OutputTransition& tr, float t, const KWin::RenderViewport& viewport,
                   const QSize& targetSize);

    /// Blend the displaced leg @p tr at progress @p t into @p target, an
    /// endpoint texture of the leg above it. Returns false when the
    /// framebuffer is not usable.
    [[nodiscard]] bool blendInto(KWin::GLTexture* target, const CompiledDesktopShader& cs, OutputTransition& tr,
                                 float t, KWin::LogicalOutput* screen, const KWin::RenderTarget& outputTarget);

    /// Take KWin's cursor hidden for the paint of @p screen, when the pointer
    /// is on it and nothing else holds the cursor hidden. paintOutput draws the
    /// cursor itself at the end of the paint (TransitionPass::drawSceneCursor).
    void hideCursorForPass(KWin::LogicalOutput* screen);

    /// True when the pointer is on @p screen (KWin's screenAt rule, which
    /// gives a shared edge to one output only).
    static bool cursorOnOutput(KWin::LogicalOutput* screen);

    /// Take a visibility reference on every window of @p desktop that is
    /// off the current desktop and intersects one of @p outputs, so that its
    /// client is not suspended while the switch shows it.
    void refOutgoingWindows(KWin::VirtualDesktop* desktop, const QList<KWin::LogicalOutput*>& outputs);

    /// Drop the visibility references once no Switch leg is left. Called from
    /// scheduleRepaints (postPaintScreen), never inside a paint, because a
    /// window whose reference goes mid-walk would change its visibility in a
    /// scene walk that already counted it.
    void releaseVisibleRefsIfIdle();

    /// Composite every stacking-order window that passes @p includeWindow into
    /// the CURRENTLY PUSHED framebuffer, bottom-to-top, through the effect's
    /// own per-window pipeline in direct-drive mode (m_directPaintCapture).
    /// Shared tail of renderDesktopInto and renderPeekWindowsSceneInto. The
    /// path draws a window whether the scene walk paints it or not. The
    /// on-all-desktops windows (wallpaper, panels) always take it while the
    /// scene paints them, and the strip pass draws visible windows through
    /// the same direct drive (compositeWindowsDirect). A switch back to the
    /// desktop it left draws the now-current desktop through it as the
    /// outgoing side of the displaced leg.
    ///
    /// @p pillScreen, when non-null, asks for the compositor-drawn tab pills to
    /// be blitted into the capture at their stacking slot (right after the
    /// topmost scroll-managed window of that output that this loop paints),
    /// the way the live scene walk blits them at its anchor. The direct-drive
    /// walk bypasses paintWindow's own triggers (they are gated off under
    /// m_directPaintCapture, whose other callers paint with an infinite region
    /// and must not blit unclipped), so the blit is issued here explicitly,
    /// clipped to the capture's full region. renderDesktopInto passes its
    /// screen so the OUTGOING texture carries the pills the live scene was
    /// showing, and renderPeekWindowsSceneInto passes it for the same reason:
    /// its bare-desktop base was captured with the columns hidden, so the
    /// pills can only enter the FROM endpoint with the hidden columns.
    ///
    /// Returns false when a window's paint reported failure (6.8 only), leaving a
    /// PARTIAL composite the caller must not use as a transition endpoint.
    [[nodiscard]] bool compositeWindowsInto(const KWin::RenderTarget& renderTarget,
                                            const KWin::RenderViewport& viewport, const QRectF& logicalGeometry,
                                            const std::function<bool(KWin::EffectWindow*)>& includeWindow,
                                            KWin::LogicalOutput* pillScreen = nullptr);

    /// Shared resolve prologue of begin() and beginPeek(): validates the pack
    /// (installed + desktop-contract via shaderEffectAppliesToEventPath against
    /// @p eventPath) and fills @p proto's effectId, parameter pools, start time,
    /// clamped duration and curve. Returns false when the transition must not
    /// run (the caller bails and KWin's native behavior proceeds).
    bool prepareTransitionPrototype(const QString& effectId, const QVariantMap& params, const QString& eventPath,
                                    int durationMs, std::shared_ptr<const PhosphorAnimation::Curve> progressCurve,
                                    OutputTransition* proto);

    /// Compile (or fetch from cache) the desktop-transition shader for @p effectId.
    /// NEVER null: returns the cache entry, whose `shader` is null when the id is
    /// unknown or compilation failed. Callers must check `->shader`. Caching the
    /// failure as a non-null sentinel is what keeps a broken pack from recompiling
    /// every frame. Implemented in desktoptransitionshader.cpp (the assembly part).
    CompiledDesktopShader* compiledShader(const QString& effectId);

    /// Drop every live PEEK transition (kind-guarded; switches keep running),
    /// repainting each affected output. Called by every beginPeek bail-out so
    /// a stranded hide leg never keeps blending against a reversed toggle.
    void reapPeekTransitions();

    /// Free an output's transition and, when the last one goes, release the
    /// active-fullscreen-effect claim.
    ///
    /// This and the other teardown members (the private releaseFullScreenClaimIfIdle
    /// and ensureGlContextCurrent, and the public scheduleRepaints, cancelSwitch,
    /// outputRemoved, desktopRemoved, invalidateShaderCache and reset) are
    /// implemented in desktoptransitionteardown.cpp, the class's teardown part.
    void endOutput(KWin::LogicalOutput* screen);

    /// Release the active-fullscreen-effect claim once no transition is left.
    ///
    /// Releases only when KWin still reports US as the active full-screen effect.
    /// An unconditional `setActiveFullScreenEffect(nullptr)` would clear a claim
    /// that Overview or Cube took while our transition was in flight, unsuppressing
    /// every effect that was bowing out to THEM. The claim in begin() is guarded
    /// symmetrically: it only takes the screen when nobody else holds it.
    ///
    /// DEFERS while show-desktop is active, keeping both the claim and the flag.
    /// setActiveFullScreenEffect cancels show desktop in EITHER direction, so a
    /// switch that claimed before the user triggered show-desktop would, on
    /// settling, hide the windows and then spontaneously bring them back. begin()'s
    /// `!isShowingDesktop()` guard only covers TAKING the claim; this covers
    /// dropping it. The deferred release is retried by the peek path: every
    /// showingDesktopChanged runs beginPeek, whose every bail-out reaps and lands
    /// back here, and by the showing=false edge KWin has already cleared its own
    /// state, so the write is a no-op against it.
    ///
    /// @param force skip the show-desktop deferral. For teardown only (reset()),
    /// where a claim pointing at a dying effect must not outlive it — the cancel
    /// is moot when the compositor is dropping the effect anyway.
    void releaseFullScreenClaimIfIdle(bool force = false);

    /// Make the compositor GL context current so GLTexture/GLShader frees issue
    /// their glDelete* against a live context. Every off-paint-thread mutator that
    /// releases captured GL objects (begin's re-switch, output/desktop removal,
    /// shader-cache invalidation, reset) calls this first. A no-op at teardown
    /// (!effects), where the driver reclaims the objects regardless.
    void ensureGlContextCurrent();

    PlasmaZonesEffect* m_effect;
    /// The seed of the switch that this event-loop turn started, shared by
    /// the begin() call of each output of one switch (see SwitchSeedMemo).
    SwitchSeedMemo m_switchSeedMemo;
    bool m_switchSeedClearQueued = false;
    // Move-only mapped values (unique_ptr GL handles) — std::unordered_map, not
    // QHash, which is copy-on-write and would instantiate a deleted copy ctor.
    std::unordered_map<KWin::LogicalOutput*, OutputTransition> m_active;
    std::unordered_map<QString, CompiledDesktopShader> m_shaderCache;
    // Per-output bare-desktop capture seeded by the peek HIDE leg and consumed
    // by the SHOW leg (which cannot re-capture it — the windows are visible
    // again by the time showingDesktopChanged(false) fires). Refreshed on every
    // hide leg; validated against the show leg's viewport size and target format
    // before use. Seeded only once BOTH of the hide leg's captures succeed, so
    // an entry always has a hide leg that actually blended behind it.
    // Drop sites: with its output (outputRemoved), on reset(), on the three
    // beginPeek bail-outs that reap (reapPeekTransitions — a broken hide/show
    // pairing means the capture may no longer match the desktop's content; the
    // fourth bail-out, !insertedAny, needs no drop because it fires only when
    // every screen already missed the cache), on a desktop switch touching the
    // output (begin() — the capture is of the outgoing desktop), on consumption
    // by the show leg (paintOutput), and on every never-painted SHOW leg exit:
    // the wall-clock reap (scheduleRepaints), its own first-paint settle, the
    // foreign-claim bow-out, and the compile-failure abandon (all paintOutput).
    // Hide legs are exempt from the expiry drops — their cache is the pending
    // show-leg endpoint.
    std::unordered_map<KWin::LogicalOutput*, std::shared_ptr<KWin::GLTexture>> m_peekDesktopCache;
    bool m_fullScreenClaimed = false;
    /// True while this manager holds KWin's cursor hidden (hideCursorForPass).
    bool m_cursorHidden = false;
    /// The visibility references on the outgoing windows of the switches that
    /// run (refOutgoingWindows). Held until no Switch leg is left.
    std::unordered_map<KWin::EffectWindow*, std::unique_ptr<KWin::EffectWindowVisibleRef>> m_visibleRefs;
};

} // namespace PlasmaZones
