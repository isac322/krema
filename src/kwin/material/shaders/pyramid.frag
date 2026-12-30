#version 140
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// One step of the blur pyramid: 13 bilinear taps, then half the size. Around the
// captured area, every level repeats its own edge.

#ifdef GL_ES
precision highp sampler2D;
#endif

uniform sampler2D source; // restricted to the level above
uniform vec2 texel; // of that level
uniform vec4 content; // first and last position in the captured area, on this level
uniform bool mirrorEdge; // of the area, whose edges `content` then is

out vec4 fragColor;

#include "mirror.glsl"

vec3 tap(float x, float y)
{
    vec2 pos = mirrorEdge ? mirrored(gl_FragCoord.xy, content.xy, content.zw) : clamp(gl_FragCoord.xy, content.xy, content.zw);
    return textureLod(source, (2.0 * pos + vec2(x, y)) * texel, 0.0).rgb;
}

void main()
{
    const float A = 1.960085;
    const float B = 3.920676;
    vec3 sum = 0.105497 * tap(0.0, 0.0);
    sum += 0.090186 * (tap(A, 0.0) + tap(-A, 0.0) + tap(0.0, A) + tap(0.0, -A));
    sum += 0.077098 * (tap(A, A) + tap(-A, A) + tap(A, -A) + tap(-A, -A));
    sum += 0.056341 * (tap(B, 0.0) + tap(-B, 0.0) + tap(0.0, B) + tap(0.0, -B));
    fragColor = vec4(sum, 1.0);
}
