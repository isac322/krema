// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Optics of the Liquid Glass panel, after the Dock of macOS 27. Shared by the
// KWin effect (src/kwin/material) and Krema's own shaders, so it uses only
// GLSL that both 1.40 / ES 3.00 and qsb accept.
//
// Lengths are logical pixels (points on a Mac). The colour maths runs on
// gamma-encoded values in the primaries of the display, as on a Mac: running it
// on linear light gives other colours.
//
// glassColor() reads what is behind the panel through two functions that the
// including shader defines first:
//   vec3 backdropBlurred(vec2 pos, float level);  // blur pyramid, trilinear. Level
//                                              // 0 has a texel per logical pixel
//   vec3 backdropSharp(vec2 pos);                 // unblurred, device resolution

const float GLASS_LENS_HEIGHT = 13.28;
const float GLASS_LENS_AMOUNT = -29.88;
// A continuous corner reaches this many radii along each side.
const float GLASS_CORNER_SPAN = 1.528665;
const vec3 GLASS_LUMA = vec3(0.2126, 0.7152, 0.0722);

struct GlassPanel {
    vec2 center;
    vec2 halfSize;
    float radius;
    float scale; // device pixels per logical pixel
    float diffusion; // 0 clear, 0.5 default, 1 frosted
    float light; // 0 dark, 1 light appearance
};

float glassSaturate(float x) { return clamp(x, 0.0, 1.0); }

// Signed distance to the edge (negative inside) and the outward normal. The
// continuous corner turns into a circle where a side is too short for it.
vec3 glassShape(vec2 pos, vec2 halfSize, float radius)
{
    vec2 side = vec2(pos.x < 0.0 ? -1.0 : 1.0, pos.y < 0.0 ? -1.0 : 1.0);
    vec2 p = abs(pos) - halfSize;
    float r = max(min(radius, min(halfSize.x, halfSize.y)), 1e-3);
    float span = GLASS_CORNER_SPAN * r;
    vec2 circular = clamp((GLASS_CORNER_SPAN - halfSize / r) / (GLASS_CORNER_SPAN - 1.0), 0.0, 1.0);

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
    float blend = mix(circular.x, circular.y, a.y > a.x ? glassSaturate(t - 0.5) : glassSaturate(1.5 - t));

    vec2 q = p + mix(span, r, max(circular.x, circular.y));
    vec2 normal = max(q, 0.0);
    normal = normal.x + normal.y > 0.0 ? normalize(normal) : (q.x > q.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0));
    return vec3(mix(smoothCorner, circle, blend), normal * side);
}

// Coverage of a pixel whose centre is at `dist`.
float glassCoverage(float dist, float scale) { return glassSaturate(0.5 - dist * scale); }

// The lens: a quarter circle, steepest at the edge and flat at its height.
// Moves the point that is read inward along the normal, so the outer 7.9 px
// show a mirrored picture.
float glassShift(float dist)
{
    float t = glassSaturate(-dist / GLASS_LENS_HEIGHT);
    return GLASS_LENS_AMOUNT * (1.0 - sqrt(t * (2.0 - t)));
}

float glassLevel(float blurRadius)
{
    float r = 1.6 * blurRadius;
    return log2(r < 2.0 ? 0.5 * r + 1.0 : r);
}

// The blur is half as wide at the edge as deep inside.
float glassBlurRadius(float dist, float diffusion)
{
    return 1.5 * min(2.0 * diffusion, 1.0) * mix(1.0, 0.5, glassSaturate((dist + 83.0) / 82.0));
}

// black, white and saturation of a tone curve
vec3 glassTone(vec3 c, vec3 curve)
{
    float y = dot(c, GLASS_LUMA);
    return vec3(curve.x + (curve.y - curve.x) * y) + curve.z * (c - y);
}

vec3 glassFaceCurve(float light) { return mix(vec3(0.05, 0.92, 1.25), vec3(0.15, 0.90, 1.25), light); }
vec3 glassRimCurve(float light) { return mix(vec3(0.25, 0.95, 1.2), vec3(0.2, 1.2, 1.3333), light); }

// The body of the glass. Dark glass holds bright content back.
vec3 glassFace(vec3 c, float light)
{
    float y = dot(c, GLASS_LUMA);
    float keep = 1.0 - y * mix(0.25, 0.0, light);
    vec3 held = keep * mix(vec3(y), c, 1.0 + 0.3 * (1.0 - keep));
    return glassTone(held, glassFaceCurve(light)) * mix(0.98, 1.0, light);
}

float glassSchlick(float v, float amount) { return v / ((1.0 / amount - 2.0) * (1.0 - v) + 1.0); }

// Light on the rim: a sharp line and a glow at the top and bottom, none at the
// sides. Exceeds 1 on purpose.
float glassRim(float dist, vec2 normal, float scale)
{
    float depth = -dist;
    // Cosines of the angles the line and the glow spread over.
    vec2 spread = vec2(0.04725, 0.54844);
    vec2 lobe = clamp((abs(normal.y) - spread) / (1.0 - spread), 0.0, 1.0);
    vec2 band = glassSaturate(depth * scale + 0.5) * clamp((vec2(1.0, 8.0) - depth) * scale + 0.5, 0.0, 1.0);
    // The line ends at 1, where at scale 1.5 a row of pixels has its centres: with
    // some room, rounding does not decide about that row.
    vec2 strength = vec2(depth < 1.001 ? 1.0 - 0.75 * max(depth, 0.0) : 0.0, 1.0 - glassSaturate(depth / 8.0));
    vec2 v = strength * band * lobe;
    return glassSchlick(v.x, 0.5) + glassSchlick(v.y, 0.075);
}

// The dark line: one device pixel just outside the left and right edges.
float glassSideLine(float dist, vec2 normal, float scale)
{
    float side = glassSaturate((abs(normal.x) - 0.25882) / 0.74118) * glassSaturate(1.5 - dist * scale);
    return glassSchlick(side, 0.4);
}

// Frosted glass: a wide blur that the lens does not bend, and how much of it to mix
// in.
vec4 glassFrost(vec2 pos, float diffusion)
{
    if (diffusion <= 0.5) {
        return vec4(0.0);
    }
    float level = glassLevel(8.0);
    vec2 offset = vec2(0.25 * level);
    return vec4(0.5 * (backdropBlurred(pos - offset, level) + backdropBlurred(pos + offset, level)), 2.0 * diffusion - 1.0);
}

// Premultiplied colour of the glass at `pos`, for source-over blending.
vec4 glassColor(vec2 pos, GlassPanel panel)
{
    vec3 shape = glassShape(pos - panel.center, panel.halfSize, panel.radius);
    float dist = shape.x;
    vec2 normal = shape.yz;
    float cover = glassCoverage(dist, panel.scale);
    vec4 result = vec4(0.0);

    if (cover > 0.0) {
        float shift = glassShift(dist);
        vec3 c = backdropBlurred(pos + normal * shift, glassLevel(glassBlurRadius(dist + shift, panel.diffusion)));
        vec4 frost = glassFrost(pos, panel.diffusion);
        c = mix(c, frost.rgb, frost.a);
        float outer = 0.2 * glassSaturate(dist + 1.0);
        if (outer > 0.0) {
            c = mix(c, backdropBlurred(pos, glassLevel(glassBlurRadius(dist, panel.diffusion))), outer);
        }
        vec3 face = clamp(glassFace(c, panel.light), 0.0, 1.0);
        vec3 lit = clamp(glassTone(face, glassRimCurve(panel.light)), -0.75, 1.0);
        face = clamp(face + glassRim(dist, normal, panel.scale) * (lit - face), 0.0, 1.0);
        result = vec4(face, 1.0) * cover;
    }

    float line = cover < 1.0 ? glassSideLine(dist, normal, panel.scale) : 0.0;
    if (line > 0.0) {
        vec3 behind = backdropSharp(pos);
        vec3 dark = mix(behind, min(glassFace(behind, panel.light), behind), line);
        dark *= 1.0 - 0.25 * line * (3.0 - 2.0 * dark);
        result += vec4(dark, 1.0) * (1.0 - cover);
    }
    return result;
}

// The body of the glass where it is flat.
vec3 glassFlat(vec2 pos, float level, vec4 frost, float light)
{
    return clamp(glassFace(mix(backdropBlurred(pos, level), frost.rgb, frost.a), light), 0.0, 1.0);
}

// What a device pixel shows. A Mac at scale 1 blurs twice as far and draws the
// dark line twice as wide as on a Retina display. People know the latter, so
// scale 1 gets its picture, scaled down.
vec4 glassPixel(vec2 pos, GlassPanel panel)
{
    bool reduced = panel.scale <= 1.02;
    vec2 quarter = vec2(0.25 / panel.scale);
    vec2 other = vec2(quarter.x, -quarter.y);

    // Most of the panel is flat: the lens and the rim end before.
    float dist = glassShape(pos - panel.center, panel.halfSize, panel.radius).x;
    if (dist < -GLASS_LENS_HEIGHT - 0.5) {
        float level = glassLevel(glassBlurRadius(dist, panel.diffusion));
        vec4 frost = glassFrost(pos, panel.diffusion);
        if (!reduced) {
            return vec4(glassFlat(pos, level, frost, panel.light), 1.0);
        }
        return vec4(0.25 * (glassFlat(pos - quarter, level, frost, panel.light) + glassFlat(pos + quarter, level, frost, panel.light)
                            + glassFlat(pos + other, level, frost, panel.light) + glassFlat(pos - other, level, frost, panel.light)), 1.0);
    }

    if (!reduced) {
        return glassColor(pos, panel);
    }
    panel.scale *= 2.0;
    return 0.25 * (glassColor(pos - quarter, panel) + glassColor(pos + quarter, panel)
                   + glassColor(pos + other, panel) + glassColor(pos - other, panel));
}

// The glass without a view of the backdrop: the same tone curves and rim as a
// layer over whatever the compositor shows there. No lens and no saturation.
vec4 glassOverlay(vec2 pos, GlassPanel panel)
{
    vec3 shape = glassShape(pos - panel.center, panel.halfSize, panel.radius);
    vec3 face = glassFaceCurve(panel.light);
    // Dark glass holds bright content back, which takes a view of that content.
    // This straight line stays within 8/255 of the curve that comes out of it.
    face.xy = mix(vec2(0.07, 0.71), face.xy, panel.light);
    vec4 result = vec4(vec3(face.x), 1.0 - (face.y - face.x));
    vec3 rim = glassRimCurve(panel.light);
    float light = glassRim(shape.x, shape.yz, panel.scale);
    vec4 lit = vec4(vec3(rim.x), 1.0 - (rim.y - rim.x)) * light;
    result = clamp(lit + result * (1.0 - lit.a), 0.0, 1.0);
    return result * glassCoverage(shape.x, panel.scale);
}
