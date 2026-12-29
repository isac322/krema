#version 440
#extension GL_GOOGLE_include_directive : require

// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// KWin's blur behind a rounded panel over a picture that Krema has itself, for
// the settings previews. KWin reads nothing from outside the panel: like here,
// its picture ends there and repeats its edge.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;

    float panelWidth;
    float panelHeight;
    float cornerRadius;
    float blurRadius; // standard deviation in item pixels
    float saturation;
};
layout(binding = 1) uniform sampler2D backdrop; // the panel's part, mipmapped

// Twice those of the glass: this blur is far wider, and with fewer the stripes of
// a wallpaper stay faintly visible.
#define BLUR_TAPS 48
#include "preview_blur.glsl"

float roundedBoxSDF(vec2 pos, vec2 halfSize, float radius)
{
    vec2 d = abs(pos) - halfSize + radius;
    return min(max(d.x, d.y), 0.0) + length(max(d, 0.0)) - radius;
}

void main()
{
    vec2 size = vec2(panelWidth, panelHeight);
    vec2 pos = (qt_TexCoord0 - 0.5) * size;
    float pixel = length(vec2(dFdx(pos.x), dFdy(pos.x)));

    float radius = blurRadius / pixel;
    vec3 color = previewBlur(qt_TexCoord0, size / pixel, radius * radius);
    float grey = dot(color, vec3(0.2126, 0.7152, 0.0722));
    color = clamp(mix(vec3(grey), color, saturation), 0.0, 1.0);

    float coverage = clamp(0.5 - roundedBoxSDF(pos, 0.5 * size, cornerRadius) / pixel, 0.0, 1.0);
    fragColor = vec4(color, 1.0) * coverage * qt_Opacity;
}
