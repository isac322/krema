// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// The glass as GlassRenderer draws it into its own surface. glass.frag of the
// KWin effect does this with KWin's colour management.

uniform sampler2D backdrop; // device resolution, the first row on top
uniform sampler2D pyramid; // starts at a texel per logical pixel
uniform vec2 backdropSize;
uniform vec2 pyramidSize;
uniform vec2 pyramidOrigin; // in the backdrop
uniform vec3 surface; // origin in the backdrop, height
uniform vec4 panelBox; // centre and half size
uniform float panelRadius;
uniform float deviceScale;
uniform float diffusion;
uniform float light;
uniform float opacity;

uniform bool isAcrylic;
uniform vec3 acrylicTint; // sRGB
uniform vec2 acrylicBlend; // luminosity, colour
uniform float acrylicBlur;

out vec4 fragColor;

#include "glass_colors.glsl"

vec3 glassBlurred(vec2 pos, float level)
{
    return textureLod(pyramid, pos / pyramidSize, level).rgb;
}

vec3 glassSharp(vec2 pos)
{
    ivec2 texel = ivec2(pos * deviceScale + pyramidOrigin);
    return glassFromStream(texelFetch(backdrop, clamp(texel, ivec2(0), ivec2(backdropSize) - 1), 0).rgb);
}

#include "liquid_glass.glsl"
#define ACRYLIC_PYRAMID
#include "acrylic.glsl"

void main()
{
    GlassPanel panel;
    panel.center = panelBox.xy;
    panel.halfSize = panelBox.zw;
    panel.radius = panelRadius;
    panel.scale = deviceScale;
    panel.diffusion = diffusion;
    panel.light = light;

    vec2 devicePos = vec2(gl_FragCoord.x, surface.z - gl_FragCoord.y) + surface.xy;
    vec2 pos = (devicePos - pyramidOrigin) / deviceScale;
    vec4 glass;
    if (isAcrylic) {
        Acrylic acrylic = Acrylic(glassFromStream(acrylicTint), acrylicBlend.x, acrylicBlend.y, acrylicBlur);
        glass = acrylicPixel(pos, panel.center, panel.halfSize, panel.radius, panel.scale, acrylic, gl_FragCoord.xy);
    } else {
        glass = clamp(glassPixel(pos, panel), 0.0, 1.0);
    }
    if (wide && glass.a > 0.0) {
        glass.rgb = glassToSurface(glass.rgb / glass.a) * glass.a;
    }
    fragColor = glass * opacity;
}
