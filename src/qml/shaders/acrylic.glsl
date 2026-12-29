// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// The Acrylic of Windows 11, after AcrylicBrush of WinUI: a wide blur, a blend that
// takes the lightness from the tint, one that takes its hue and saturation, and a
// grain. Shared by the KWin effect (src/kwin/material) and Krema's own shaders,
// so it uses only GLSL that both 1.40 / ES 3.00 and qsb accept. The colour maths
// runs on gamma-encoded values, as on Windows.

struct Acrylic {
    vec3 tint;
    float luminosity; // opacity of the lightness blend
    float color; // opacity of the hue and saturation blend
    float blur; // standard deviation in logical pixels, 30 in WinUI
};

float acrylicLuminosity(vec3 c) { return dot(c, vec3(0.3, 0.59, 0.11)); }

// `c` with another luminosity, as in the blend modes of Direct2D and CSS.
vec3 acrylicWithLuminosity(vec3 c, float luminosity)
{
    c += luminosity - acrylicLuminosity(c);
    float low = min(c.r, min(c.g, c.b));
    float high = max(c.r, max(c.g, c.b));
    if (low < 0.0) {
        c = luminosity + (c - luminosity) * luminosity / (luminosity - low);
    }
    if (high > 1.0) {
        c = luminosity + (c - luminosity) * (1.0 - luminosity) / (high - luminosity);
    }
    return c;
}

// Between -0.01 and 0.01, for whole pixels (hash without sine by Dave Hoskins).
float acrylicGrain(vec2 pixel)
{
    vec3 p = fract(pixel.xyx * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return 0.02 * (fract((p.x + p.y) * p.z) - 0.5);
}

vec3 acrylicMaterial(vec3 blurred, Acrylic acrylic, vec2 pixel)
{
    vec3 c = mix(blurred, acrylicWithLuminosity(blurred, acrylicLuminosity(acrylic.tint)), acrylic.luminosity);
    c = mix(c, acrylicWithLuminosity(acrylic.tint, acrylicLuminosity(c)), acrylic.color);
    return clamp(c + acrylicGrain(pixel), 0.0, 1.0);
}

// Coverage of a pixel by a panel around the origin. `scale` is device pixels per
// unit of the lengths.
float acrylicCoverage(vec2 pos, vec2 halfSize, float radius, float scale)
{
    vec2 d = abs(pos) - halfSize + radius;
    float dist = min(max(d.x, d.y), 0.0) + length(max(d, 0.0)) - radius;
    return clamp(0.5 - dist * scale, 0.0, 1.0);
}

#ifdef ACRYLIC_PYRAMID
// The including shader defines vec3 backdropBlurred(vec2 pos, float level) and
// vec3 backdropSharp(vec2 pos), as for liquid_glass.glsl. `pos` is in logical pixels.

// A level of the pyramid through a cubic B-spline. The texels of the levels that
// Acrylic needs are up to 32 pixels wide and would show with a linear filter.
vec3 acrylicLevel(vec2 pos, float level)
{
    float texel = exp2(level);
    vec2 p = pos / texel - 0.5;
    vec2 f = fract(p);
    vec2 center = p - f + 0.5;
    vec2 g = 1.0 - f;
    vec2 w0 = g * g * g / 6.0;
    vec2 w1 = (4.0 - 6.0 * f * f + 3.0 * f * f * f) / 6.0;
    vec2 w3 = f * f * f / 6.0;
    vec2 high = 1.0 - w0 - w1;
    // Each read takes two texels at once, in the ratio of their weights.
    vec2 a = (center - 1.0 + w1 / (w0 + w1)) * texel;
    vec2 b = (center + 1.0 + w3 / high) * texel;
    return mix(mix(backdropBlurred(a, level), backdropBlurred(vec2(b.x, a.y), level), high.x),
               mix(backdropBlurred(vec2(a.x, b.y), level), backdropBlurred(b, level), high.x), high.y);
}

// With the B-spline, level n has a variance of 1.619 * 4^n - 1.2. The two levels
// around that of the blur are mixed; pyramidLevels() in C++ provides them.
vec3 acrylicBlurred(vec2 pos, float blur)
{
    float variance = blur * blur;
    if (variance < 0.419) {
        return mix(backdropSharp(pos), acrylicLevel(pos, 0.0), variance / 0.419);
    }
    float level = 0.5 * log2((variance + 1.2) / 1.619);
    float lower = floor(level);
    return mix(acrylicLevel(pos, lower), acrylicLevel(pos, lower + 1.0), (exp2(2.0 * (level - lower)) - 1.0) / 3.0);
}

// What a device pixel shows, premultiplied. `scale` is device pixels per logical
// pixel, `pixel` the position of the pixel on the screen.
vec4 acrylicPixel(vec2 pos, vec2 center, vec2 halfSize, float radius, float scale, Acrylic acrylic, vec2 pixel)
{
    float cover = acrylicCoverage(pos - center, halfSize, radius, scale);
    return cover > 0.0 ? vec4(acrylicMaterial(acrylicBlurred(pos, acrylic.blur), acrylic, floor(pixel)), 1.0) * cover : vec4(0.0);
}
#endif
