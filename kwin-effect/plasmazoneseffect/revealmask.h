// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "raisedecisions.h"

#include <PhosphorAnimation/AnimationShaderContract.h>

#include <QByteArray>
#include <QString>

/// The GLSL of the reveal mask, for the Revealed mode of
/// Animations.FocusedMode (see ShaderTransition::coverMask). Header-only and
/// free of KWin, so that test_animation_shader_kwin_bake and
/// test_reveal_mask_glsl compile the same text that the effect splices.
namespace PlasmaZones::RevealMask {

/// The pzCover* uniforms and a PHOSPHOR_FINALIZE_COLOR redefinition. The effect
/// splices it right after its finalize block (FinalizeColor::glsl),
/// on the window-animation path only, because the
/// macro body names vTexCoord and surfaceColor(), which the pointer shaders do
/// not have. A pack's main() that writes fragColor through PHOSPHOR_FINALIZE_COLOR
/// must have both in scope where the macro expands. The generated mains and
/// bmw_compat.glsl's setOutputColor do.
///
/// It composites the pack's output against the plain surface before the
/// colorspace conversion, so the mask works in sRGB and the HDR conversion
/// runs once:
/// - Deep inside the covered rects the pack's output stands as it is.
/// - Outside them the pack's output is laid OVER the plain surface, so the
///   window never thins where it was already visible, and that overlay fades
///   to the plain surface over pzCoverFeather pixels. Both colors already carry
///   the window's opacity, so the overlay is scaled back to the larger of the
///   two alphas: a translucent window does not get more opaque in the band.
/// - Inside the rects, the overlay also fades into the pack's own output over
///   pzCoverFeather pixels. So a pack that thins the window (fade, dissolve)
///   has no hard line at the edge of the cover.
///
/// A pack that moves the window inside its texture (slide, glide, popin)
/// shows the moved window over the still one in the band. That is the cost of
/// the overlay, which keeps the visible part from thinning.
///
/// A pack that includes covers.glsl and reads iCoverCount handles the covers
/// itself. The effect then fills iCoverCount and iCoverRects, and leaves
/// pzCoverCount at 0, so the output of that pack stands unmasked. This also
/// works for a surface-extent pack, which the mask cannot serve.
///
/// The rects are x0, y0, x1, y1 in pixels of the rect that vTexCoord spans
/// (Y-down). iCoverRects has the same space. With pzCoverCount 0, which every
/// other leg pushes, the macro is the pack's color unchanged and samples
/// nothing extra.
inline const QString& glsl()
{
    static const QString block =
        QStringLiteral(
            "uniform int pzCoverCount;\n"
            "uniform vec4 pzCoverRects[%1];\n"
            "uniform vec2 pzCoverSize;\n"
            "uniform float pzCoverFeather;\n"
            "float pzCoverRectDist(vec2 p, vec4 r) {\n"
            "    vec2 d = max(r.xy - p, p - r.zw);\n"
            "    return -(length(max(d, vec2(0.0))) + min(max(d.x, d.y), 0.0));\n"
            "}\n"
            "vec4 pzCoverComposite(vec4 c, vec4 s, vec2 uv) {\n"
            "    if (pzCoverCount <= 0) return c;\n"
            "    vec2 p = uv * pzCoverSize;\n"
            "    float sd = pzCoverRectDist(p, pzCoverRects[0]);\n"
            "    for (int i = 1; i < %1; ++i) {\n"
            "        if (i < pzCoverCount) sd = max(sd, pzCoverRectDist(p, pzCoverRects[i]));\n"
            "    }\n"
            "    vec4 o = c + s * (1.0 - c.a);\n"
            "    float a = max(c.a, s.a);\n"
            "    if (o.a > a) o *= a / o.a;\n"
            "    float f = max(pzCoverFeather, 1.0);\n"
            "    if (sd >= 0.0) return mix(o, c, smoothstep(0.0, f, sd));\n"
            "    return mix(s, o, 1.0 - smoothstep(0.0, f, -sd));\n"
            "}\n"
            "#undef PHOSPHOR_FINALIZE_COLOR\n"
            "#define PHOSPHOR_FINALIZE_COLOR(c) phosphorFinalizeColor(pzCoverComposite((c), "
            "pzCoverCount > 0 ? surfaceColor(vTexCoord) : vec4(0.0), vTexCoord))\n")
            .arg(RaiseDecisions::MaxRevealCovers);
    return block;
}

/// The name of the uniform of rect @p index, for a location lookup.
inline QByteArray rectUniformName(int index)
{
    return QByteArrayLiteral("pzCoverRects[") + QByteArray::number(index) + QByteArrayLiteral("]");
}

/// The effect keeps at most MaxRevealCovers rects, and covers.glsl declares kMaxCovers.
static_assert(RaiseDecisions::MaxRevealCovers == PhosphorAnimationShaders::AnimationShaderContract::kMaxCovers,
              "the effect must upload as many covers as covers.glsl declares");

/// The same for iCoverRects, which a pack that handles the covers itself reads.
inline QByteArray packRectUniformName(int index)
{
    return QByteArray(PhosphorAnimationShaders::AnimationShaderContract::kICoverRects) + QByteArrayLiteral("[")
        + QByteArray::number(index) + QByteArrayLiteral("]");
}

} // namespace PlasmaZones::RevealMask
