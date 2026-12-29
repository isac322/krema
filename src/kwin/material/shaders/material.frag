#version 140
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#ifdef GL_ES
precision highp sampler2D;
#endif

// Set up for material -> render target; backdropTransform is the way back.
#include "colormanagement.glsl"

uniform sampler2D backdrop; // device resolution, encoded like the render target
uniform sampler2D pyramid; // starts at a texel per logical pixel, encoded for the display
uniform mat4 backdropTransform;
uniform float whiteLevel; // encoded SDR white of the render target
uniform vec2 backdropSize;
uniform vec2 pyramidSize;
uniform vec2 pyramidOrigin; // in the backdrop
uniform vec4 panelBox; // centre and half size
uniform float panelRadius;
uniform bool smoothCorners;
uniform float deviceScale;
uniform float diffusion;
uniform float light;
uniform float opacity;

uniform bool isAcrylic;
uniform vec3 acrylicTint; // encoded for the display
uniform vec2 acrylicBlend; // luminosity, colour
uniform float acrylicBlur;

in vec2 devicePos; // from the top left of the backdrop texture

out vec4 fragColor;

vec3 backdropBlurred(vec2 pos, float level)
{
    vec2 uv = pos / pyramidSize;
    return textureLod(pyramid, vec2(uv.x, 1.0 - uv.y), level).rgb;
}

vec3 backdropSharp(vec2 pos)
{
    ivec2 texel = ivec2(pos * deviceScale + pyramidOrigin);
    vec4 color = vec4(texelFetch(backdrop, ivec2(texel.x, int(backdropSize.y) - 1 - texel.y), 0).rgb / whiteLevel, 1.0);
    color = encodingToNits(color, destinationNamedTransferFunction, destinationTransferFunctionParams.x, destinationTransferFunctionParams.y);
    color.rgb = (backdropTransform * vec4(color.rgb, 1.0)).rgb;
    color = nitsToEncoding(color, sourceNamedTransferFunction, sourceTransferFunctionParams.x, sourceTransferFunctionParams.y);
    return clamp(color.rgb, 0.0, 1.0);
}

#include "corner.glsl"
#include "liquid_glass.glsl"
#define ACRYLIC_PYRAMID
#include "acrylic.glsl"

void main()
{
    GlassPanel panel;
    panel.center = panelBox.xy;
    panel.halfSize = panelBox.zw;
    panel.radius = panelRadius;
    panel.smoothCorners = smoothCorners;
    panel.scale = deviceScale;
    panel.diffusion = diffusion;
    panel.light = light;

    vec2 pos = (devicePos - pyramidOrigin) / deviceScale;
    Acrylic acrylic = Acrylic(acrylicTint, acrylicBlend.x, acrylicBlend.y, acrylicBlur);
    vec4 pixel = isAcrylic ? acrylicPixel(pos, panel.center, panel.halfSize, panel.radius, panel.smoothCorners, panel.scale, acrylic, gl_FragCoord.xy)
                           : glassPixel(pos, panel);
    if (pixel.a <= 0.0) {
        discard;
    }
    vec4 color = vec4(pixel.rgb / pixel.a, 1.0);
    color = encodingToNits(color, sourceNamedTransferFunction, sourceTransferFunctionParams.x, sourceTransferFunctionParams.y);
    color.rgb = (colorimetryTransform * vec4(color.rgb, 1.0)).rgb;
    color = nitsToDestinationEncoding(color);
    // Floating point targets would keep the negative values of other gamuts.
    fragColor = vec4(max(color.rgb, 0.0) * whiteLevel, 1.0) * (pixel.a * opacity);
}
