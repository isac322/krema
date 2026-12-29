#version 440
#extension GL_GOOGLE_include_directive : require

// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Liquid Glass without Krema's KWin effect: its tones and rim over KWin's blur.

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
};

// The overlay does not see the backdrop.
vec3 backdropBlurred(vec2 pos, float level) { return vec3(0.0); }
vec3 backdropSharp(vec2 pos) { return vec3(0.0); }

#include "corner.glsl"
#include "liquid_glass.glsl"

void main() {
    vec2 size = vec2(panelWidth, panelHeight);
    vec2 pos = (qt_TexCoord0 - 0.5) * (size + 2.0 * margin) / unit;
    float scale = 1.0 / length(vec2(dFdx(pos.x), dFdy(pos.x)));
    GlassPanel panel = GlassPanel(vec2(0.0), 0.5 * size / unit, cornerRadius / unit, smoothCorners > 0.5, scale, 0.5, light);
    fragColor = glassOverlay(pos, panel) * qt_Opacity;
}
