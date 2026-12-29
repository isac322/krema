// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Base of the blur pyramid of MaterialRenderer: the average of the backdrop over
// each logical pixel. Fills the whole texture by repeating the edge of the
// captured area. backdrop.frag of the KWin effect does this with KWin's colour
// management.

uniform sampler2D backdrop;
uniform vec4 captured; // first and last pixel
uniform bool mirrorEdge; // instead of repeating it
uniform vec2 pyramidOrigin; // in the backdrop
uniform float deviceScale;

out vec4 fragColor;

#include "material_colors.glsl"
#include "mirror.glsl"

void main()
{
    vec2 from = (gl_FragCoord.xy - 0.5) * deviceScale + pyramidOrigin;
    vec2 to = from + deviceScale;
    ivec2 first = ivec2(floor(from + 0.001));
    ivec2 end = ivec2(ceil(to - 0.001));
    ivec2 low = ivec2(captured.xy);
    ivec2 high = ivec2(captured.zw);
    vec4 sum = vec4(0.0);
    for (int y = first.y; y < end.y; ++y) {
        for (int x = first.x; x < end.x; ++x) {
            vec2 overlap = min(vec2(x + 1, y + 1), to) - max(vec2(x, y), from);
            ivec2 pos = mirrorEdge ? ivec2(mirrored(vec2(x, y) + 0.5, captured.xy, captured.zw + 1.0)) : clamp(ivec2(x, y), low, high);
            sum += overlap.x * overlap.y * vec4(materialFromStream(texelFetch(backdrop, pos, 0).rgb), 1.0);
        }
    }
    fragColor = vec4(sum.rgb / sum.a, 1.0);
}
