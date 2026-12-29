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
    float smoothCorners;
    float blurRadius; // standard deviation in item pixels
    float saturation;
};
layout(binding = 1) uniform sampler2D backdrop; // the panel's part, mipmapped

// See acrylic_preview.frag.
#define BLUR_TAPS 48
#define BLUR_TEXEL 0.55
#define BLUR_WRAP(uv) (uv)
#include "preview_blur.glsl"
#include "corner.glsl"

void main()
{
    vec2 size = vec2(panelWidth, panelHeight);
    vec2 pos = (qt_TexCoord0 - 0.5) * size;
    float pixel = length(vec2(dFdx(pos.x), dFdy(pos.x)));

    float radius = blurRadius / pixel;
    vec3 color = previewBlur(qt_TexCoord0, size / pixel, radius * radius);
    float grey = dot(color, vec3(0.2126, 0.7152, 0.0722));
    color = clamp(mix(vec3(grey), color, saturation), 0.0, 1.0);

    float coverage = edgeCoverage(panelShape(pos, 0.5 * size, cornerRadius, smoothCorners > 0.5).x, 1.0 / pixel);
    fragColor = vec4(color, 1.0) * coverage * qt_Opacity;
}
