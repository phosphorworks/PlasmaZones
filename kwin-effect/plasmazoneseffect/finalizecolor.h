// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>

/// The GLSL that converts the color of a pack to the color space of the render
/// target. Header-only and free of KWin, so that test_finalize_color_glsl
/// compiles and runs the same text that the effect splices.
namespace PlasmaZones::FinalizeColor {

/// The name of the uniform with the peak of the output (TransitionPass::
/// outputPeakOf). Each draw with this block must set it: the program is shared
/// by all outputs.
inline constexpr const char* PeakUniform = "pzOutputPeak";

/// KWin's colormanagement.glsl and the PHOSPHOR_FINALIZE_COLOR override of the
/// packs, which the shared uniform headers default to identity. Each pass that
/// draws new sRGB content (window animations, pointer packs) splices it after
/// `#version`. The passes whose inputs are captures in the blending space must
/// not. Splice it after the phosphor includes are expanded, because only KWin's
/// own preprocess resolves the include.
///
/// With a peak of 1.0 or less, which each SDR output has, this is KWin's
/// base.frag step for step: encoding to nits, colorimetry transform, tone
/// mapping, destination encoding. It does not call
/// sourceEncodingToNitsInDestinationColorspace(), which has doTonemapping() at
/// its end: a second call would compress HDR content twice.
///
/// On an HDR output, a pack can draw a glow above white (outputPeak()).
/// doTonemapping() would cut it off: it clips to the peak of the source, which
/// is SDR white. So the color is split as in the UBO branch of the packs. The
/// covered part is at most white. The rest is light that the pack adds, and it
/// is not divided by alpha, or a faint edge of a glow would become a bright one.
/// Where the pack covers the target, the sum is encoded. Where it does not, only
/// the added light is, because blending adds it to the encoded picture below.
inline const QString& glsl()
{
    static const QString block = QStringLiteral(
        "#include \"colormanagement.glsl\"\n"
        "uniform float pzOutputPeak;\n"
        "vec3 pzToNits(vec3 srgb) {\n"
        "    vec4 nits = encodingToNits(vec4(srgb, 1.0), sourceNamedTransferFunction,\n"
        "                               sourceTransferFunctionParams.x, sourceTransferFunctionParams.y);\n"
        "    return (colorimetryTransform * vec4(nits.rgb, 1.0)).rgb;\n"
        "}\n"
        "vec3 pzToTarget(vec3 nits) {\n"
        "    vec3 limited = clamp(nits, vec3(0.0), vec3(destinationReferenceLuminance * pzOutputPeak));\n"
        "    return nitsToDestinationEncoding(vec4(limited, 1.0)).rgb;\n"
        "}\n"
        "vec4 phosphorFinalizeColor(vec4 c) {\n"
        "    if (pzOutputPeak > 1.0) {\n"
        "        float a = clamp(c.a, 0.0, 1.0);\n"
        "        vec3 base = a > 1.0e-5 ? clamp(c.rgb / a, vec3(0.0), vec3(1.0)) : vec3(0.0);\n"
        "        vec3 black = pzToNits(vec3(0.0));\n"
        "        vec3 light = pzToNits(max(c.rgb - vec3(a), vec3(0.0))) - black;\n"
        "        vec3 covered = pzToTarget(pzToNits(base) + light);\n"
        "        vec3 added = max(pzToTarget(black + light) - pzToTarget(black), vec3(0.0));\n"
        "        return vec4(mix(added, covered, a), a);\n"
        "    }\n"
        "    c = encodingToNits(c, sourceNamedTransferFunction,\n"
        "                       sourceTransferFunctionParams.x, sourceTransferFunctionParams.y);\n"
        "    c.rgb = (colorimetryTransform * vec4(c.rgb, 1.0)).rgb;\n"
        "    c.rgb = doTonemapping(c.rgb);\n"
        "    return nitsToDestinationEncoding(c);\n"
        "}\n"
        "#define PHOSPHOR_FINALIZE_COLOR(c) phosphorFinalizeColor(c)\n");
    return block;
}

} // namespace PlasmaZones::FinalizeColor
