// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// The colour management of the KWin effect, for MaterialRenderer: the material is computed
// in the primaries of the display. See MaterialEffect::updateColors() for the two
// curves. The stream is sRGB, and the surface has the primaries of the display with
// gamma 2.2: eight bits are too few for saturated colours in BT.2020.

uniform bool wide; // whether the display has other colours than sRGB
uniform mat3 srgbToBlending;
uniform mat3 blendingToDisplay;
uniform mat3 displayToBlending;

vec3 materialDecode(vec3 c)
{
    return mix(pow((max(c, 0.0) + 0.055) / 1.055, vec3(2.4)), c / 12.92, lessThanEqual(c, vec3(0.04045)));
}

vec3 materialEncode(vec3 c)
{
    return mix(1.055 * pow(max(c, 0.0), vec3(1.0 / 2.4)) - 0.055, 12.92 * c, lessThanEqual(c, vec3(0.0031308)));
}

vec3 materialFromStream(vec3 c)
{
    if (!wide) {
        return c;
    }
    vec3 blended = pow(max(srgbToBlending * pow(c, vec3(2.2)), 0.0), vec3(1.0 / 2.2));
    return clamp(materialEncode(blendingToDisplay * materialDecode(blended)), 0.0, 1.0);
}

vec3 materialToSurface(vec3 c)
{
    vec3 blended = max(materialEncode(displayToBlending * materialDecode(c)), 0.0);
    return clamp(pow(max(blendingToDisplay * pow(blended, vec3(2.2)), 0.0), vec3(1.0 / 2.2)), 0.0, 1.0);
}
