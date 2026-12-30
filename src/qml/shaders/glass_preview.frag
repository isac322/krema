#version 440
#extension GL_GOOGLE_include_directive : require

// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Liquid Glass over a picture that Krema has itself, for the settings previews.
// The KWin effect (src/kwin/material) draws the real one.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;

    float panelWidth;
    float panelHeight;
    float margin;
    float cornerRadius;
    float smoothCorners;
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

#define BLUR_TAPS 24
#define BLUR_TEXEL 0.3
#define BLUR_WRAP(uv) (uv)
#include "preview_blur.glsl"

// As wide a blur as `level` of the effect's pyramid, which has a variance of
// 1.45 * 4^level - 1.2 dock pixels.
vec3 backdropBlurred(vec2 pos, float level)
{
    float variance = 1.4525 * exp2(2.0 * floor(level)) * (1.0 + 3.0 * fract(level)) - 1.2;
    return previewBlur(backdropUv(pos), backdropTexels, variance * deviceScale * deviceScale);
}

vec3 backdropSharp(vec2 pos) { return textureLod(backdrop, backdropUv(pos), 0.0).rgb; }

#include "corner.glsl"
#include "liquid_glass.glsl"

void main() {
    vec2 size = vec2(panelWidth, panelHeight);
    vec2 pos = (qt_TexCoord0 - 0.5) * (size + 2.0 * margin) / unit;
    deviceScale = 1.0 / length(vec2(dFdx(pos.x), dFdy(pos.x)));
    backdropSize = size + 2.0 * backdropMargin;
    backdropTexels = backdropSize * deviceScale / unit;

    GlassPanel panel = GlassPanel(vec2(0.0), 0.5 * size / unit, cornerRadius / unit, smoothCorners > 0.5, deviceScale, diffusion, light);
    fragColor = glassPixel(pos, panel) * qt_Opacity;
}
