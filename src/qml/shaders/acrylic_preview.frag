#version 440
#extension GL_GOOGLE_include_directive : require

// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Acrylic over a picture that Krema has itself, for the settings previews. The KWin
// effect (src/kwin/material) or MaterialRenderer draws the real one.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;

    float panelWidth;
    float panelHeight;
    float cornerRadius;
    float smoothCorners;
    float unit; // item pixels per dock pixel
    float backdropMargin; // item pixels of the backdrop around the panel
    float luminosity;
    float colorBlend;
    float blur; // standard deviation in dock pixels
    vec4 tint;
};
layout(binding = 1) uniform sampler2D backdrop; // mipmapped

// More than for the glass: this blur is far wider, and with less the stripes of a
// wallpaper stay faintly visible.
#define BLUR_TAPS 48
#define BLUR_TEXEL 0.55
#include "mirror.glsl"
#define BLUR_WRAP(uv) mirrored(uv, vec2(0.0), vec2(1.0))
#include "preview_blur.glsl"
#include "corner.glsl"
#include "acrylic.glsl"

void main()
{
    vec2 size = vec2(panelWidth, panelHeight);
    vec2 pos = (qt_TexCoord0 - 0.5) * size;
    float pixel = length(vec2(dFdx(pos.x), dFdy(pos.x)));

    vec2 backdropSize = size + 2.0 * backdropMargin;
    float radius = blur * unit / pixel;
    vec3 blurred = previewBlur(0.5 + pos / backdropSize, backdropSize / pixel, radius * radius);
    vec3 color = acrylicMaterial(blurred, Acrylic(tint.rgb, luminosity, colorBlend, blur), floor(gl_FragCoord.xy));

    float coverage = edgeCoverage(panelShape(pos, 0.5 * size, cornerRadius, smoothCorners > 0.5).x, 1.0 / pixel);
    fragColor = vec4(color, 1.0) * coverage * qt_Opacity;
}
