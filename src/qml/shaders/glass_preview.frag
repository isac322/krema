#version 440
#extension GL_GOOGLE_include_directive : require

// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Liquid Glass over a picture that Krema has itself, for the settings previews.
// The KWin effect (src/kwin/liquidglass) draws the real one.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;

    float panelWidth;
    float panelHeight;
    float margin;
    float cornerRadius;
    float unit; // item pixels per dock pixel
    float light;
    float diffusion;
    float backdropMargin;
};
layout(binding = 1) uniform sampler2D backdrop; // mipmapped

vec2 backdropSize; // item pixels
vec2 backdropTexels;
float deviceScale; // device pixels per dock pixel

vec2 backdropUv(vec2 pos) { return 0.5 + pos * unit / backdropSize; }

// As wide a blur as `level` of the effect's pyramid, which has a variance of
// 1.45 * 4^level - 1.2 dock pixels. A spiral of taps with the density of a
// Gaussian; each reads a mip whose texels are a third as wide as the blur, which
// hides both the texels and the gaps between the taps. One read of a higher mip
// would show blocks, and the mips of a texture of odd size drop pixels.
const int BLUR_TAPS = 24;
vec3 glassBlurred(vec2 pos, float level)
{
    float variance = 1.4525 * exp2(2.0 * floor(level)) * (1.0 + 3.0 * fract(level)) - 1.2;
    variance *= deviceScale * deviceScale;
    float lod = max(0.5 * log2(0.09 * variance), 0.0);
    // Without what a tap itself spreads.
    vec2 reach = sqrt(2.03 * max(variance - 0.25 * exp2(2.0 * lod), 0.0)) / backdropTexels;
    vec2 uv = backdropUv(pos);
    vec2 direction = vec2(1.0, 0.0);
    vec3 sum = vec3(0.0);
    for (int i = 0; i < BLUR_TAPS; ++i) {
        float radius = sqrt(-log(1.0 - (float(i) + 0.5) / float(BLUR_TAPS)));
        sum += textureLod(backdrop, uv + direction * radius * reach, lod).rgb;
        direction = mat2(-0.7373688, 0.6754903, -0.6754903, -0.7373688) * direction; // golden angle
    }
    return sum / float(BLUR_TAPS);
}

vec3 glassSharp(vec2 pos) { return textureLod(backdrop, backdropUv(pos), 0.0).rgb; }

#include "liquid_glass.glsl"

void main() {
    vec2 size = vec2(panelWidth, panelHeight);
    vec2 pos = (qt_TexCoord0 - 0.5) * (size + 2.0 * margin) / unit;
    deviceScale = 1.0 / length(vec2(dFdx(pos.x), dFdy(pos.x)));
    backdropSize = size + 2.0 * backdropMargin;
    backdropTexels = backdropSize * deviceScale / unit;

    GlassPanel panel = GlassPanel(vec2(0.0), 0.5 * size / unit, cornerRadius / unit, deviceScale, diffusion, light);
    fragColor = glassPixel(pos, panel) * qt_Opacity;
}
