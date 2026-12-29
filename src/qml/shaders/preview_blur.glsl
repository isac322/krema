// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// A Gaussian blur of any width for the settings previews. The including shader
// declares `backdrop`, a mipmapped sampler2D of `texels` texels, and defines
// BLUR_TAPS, BLUR_TEXEL and BLUR_WRAP, which says where to read for a texture
// coordinate that can be outside. `variance` is in texels.
//
// A spiral of taps with the density of a Gaussian; each reads a mip whose texels
// are BLUR_TEXEL times as wide as the blur, about a third to a half, which hides
// both the texels and the gaps between the taps. One read of a higher mip would
// show blocks, and the mips of a texture of odd size drop pixels.
vec3 previewBlur(vec2 uv, vec2 texels, float variance)
{
    float lod = max(0.5 * log2(BLUR_TEXEL * BLUR_TEXEL * variance), 0.0);
    // Without what a tap itself spreads.
    vec2 reach = sqrt(2.03 * max(variance - 0.25 * exp2(2.0 * lod), 0.0)) / texels;
    vec2 direction = vec2(1.0, 0.0);
    vec3 sum = vec3(0.0);
    for (int i = 0; i < BLUR_TAPS; ++i) {
        float radius = sqrt(-log(1.0 - (float(i) + 0.5) / float(BLUR_TAPS)));
        sum += textureLod(backdrop, BLUR_WRAP(uv + direction * radius * reach), lod).rgb;
        direction = mat2(-0.7373688, 0.6754903, -0.6754903, -0.7373688) * direction; // golden angle
    }
    return sum / float(BLUR_TAPS);
}
