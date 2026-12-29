// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// Where a picture from `low` to `high` that goes on as its own mirror image shows
// what is at `p`. The blur of Acrylic reads nothing from outside the panel: WinUI
// sets EffectBorderMode::Hard, for which Direct2D mirrors the picture.
vec2 mirrored(vec2 p, vec2 low, vec2 high)
{
    vec2 size = high - low;
    return low + size - abs(size - mod(p - low, 2.0 * size));
}
