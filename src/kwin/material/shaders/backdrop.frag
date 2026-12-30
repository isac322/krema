#version 140
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Base of the blur pyramid: the average of the backdrop over each logical pixel,
// in the encoded colours of the display. Fills the whole texture by repeating
// the edge of the captured area, so that no later pass has to know where that
// area ends.

#ifdef GL_ES
precision highp sampler2D;
#endif

#include "colormanagement.glsl"
#include "mirror.glsl"

uniform sampler2D backdrop;
uniform vec4 captured; // first and last pixel, from the top left
uniform bool mirrorEdge; // instead of repeating it
uniform vec2 backdropSize;
uniform vec2 pyramidSize;
uniform vec2 pyramidOrigin; // in the backdrop
uniform float deviceScale;
uniform float whiteLevel; // encoded SDR white of the backdrop

out vec4 fragColor;

vec3 materialTexel(ivec2 pos)
{
    pos = mirrorEdge ? ivec2(mirrored(vec2(pos) + 0.5, captured.xy, captured.zw + 1.0)) : clamp(pos, ivec2(captured.xy), ivec2(captured.zw));
    vec4 color = vec4(texelFetch(backdrop, ivec2(pos.x, int(backdropSize.y) - 1 - pos.y), 0).rgb / whiteLevel, 1.0);
    color = encodingToNits(color, sourceNamedTransferFunction, sourceTransferFunctionParams.x, sourceTransferFunctionParams.y);
    color.rgb = (colorimetryTransform * vec4(color.rgb, 1.0)).rgb;
    return clamp(nitsToDestinationEncoding(color).rgb, 0.0, 1.0);
}

void main()
{
    // Texture rows count from the bottom.
    vec2 texel = vec2(gl_FragCoord.x, pyramidSize.y - gl_FragCoord.y) - 0.5;
    vec2 from = texel * deviceScale + pyramidOrigin;
    vec2 to = from + deviceScale;
    ivec2 first = ivec2(floor(from + 0.001));
    ivec2 end = ivec2(ceil(to - 0.001));
    vec4 sum = vec4(0.0);
    for (int y = first.y; y < end.y; ++y) {
        for (int x = first.x; x < end.x; ++x) {
            vec2 overlap = min(vec2(x + 1, y + 1), to) - max(vec2(x, y), from);
            sum += overlap.x * overlap.y * vec4(materialTexel(ivec2(x, y)), 1.0);
        }
    }
    fragColor = vec4(sum.rgb / sum.a, 1.0);
}
