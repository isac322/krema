// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Outline of the panel. Shared by the KWin effect (src/kwin/material) and Krema's
// own shaders, so it uses only GLSL that both 1.40 / ES 3.00 and qsb accept.
// computeInnerRegion() in C++ has the same curve.

// A continuous corner reaches this many radii along each side.
const float CORNER_SPAN = 1.528665;

// Signed distance to the edge (negative inside) and the outward normal. The corners
// are parts of a circle or, if `smoothCorners`, continuous as on macOS. Those turn
// into a circle where a side is too short for them.
vec3 panelShape(vec2 pos, vec2 halfSize, float radius, bool smoothCorners)
{
    vec2 side = vec2(pos.x < 0.0 ? -1.0 : 1.0, pos.y < 0.0 ? -1.0 : 1.0);
    vec2 p = abs(pos) - halfSize;
    float r = max(min(radius, min(halfSize.x, halfSize.y)), 1e-3);
    float span = CORNER_SPAN * r;
    vec2 circular = smoothCorners ? clamp((CORNER_SPAN - halfSize / r) / (CORNER_SPAN - 1.0), 0.0, 1.0) : vec2(1.0);

    vec2 a = max(p + span, 0.0) / span;
    float len = length(a);
    float major = max(a.x, a.y);
    float t = major > 0.0 ? min(a.x, a.y) / major : 0.0;
    // Distance of the edge from the centre of the corner's square, in spans.
    // Fitted to what the lens of a Mac shows in a corner: it magnifies an error
    // of this curve about five times.
    float rho = 1.0 + t * t * (0.290091 + t * (1.009841 + t * (-2.371583 + t * (1.325566 + t * (-0.373452 + t * (0.618094 - 0.355447 * t))))));
    float smoothCorner = span * (len - 1.0 - (rho - 1.0) * min(len, 1.0)) + min(max(p.x, p.y) + span, 0.0);
    float circle = length(max(p + r, 0.0)) - r + min(max(p.x, p.y) + r, 0.0);
    float blend = mix(circular.x, circular.y, a.y > a.x ? clamp(t - 0.5, 0.0, 1.0) : clamp(1.5 - t, 0.0, 1.0));

    vec2 q = p + mix(span, r, max(circular.x, circular.y));
    vec2 normal = max(q, 0.0);
    normal = normal.x + normal.y > 0.0 ? normalize(normal) : (q.x > q.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0));
    return vec3(mix(smoothCorner, circle, blend), normal * side);
}

// Coverage of a pixel whose centre is at `dist`. `scale` is device pixels per unit
// of the lengths.
float edgeCoverage(float dist, float scale) { return clamp(0.5 - dist * scale, 0.0, 1.0); }
