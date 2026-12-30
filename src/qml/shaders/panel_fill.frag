#version 440
#extension GL_GOOGLE_include_directive : require

// The panel of the styles that are a colour, where a Rectangle cannot draw it: with
// the grain of Acrylic or with smooth corners.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;

    // Tint color (from DockView.backgroundColor)
    float tintR;
    float tintG;
    float tintB;
    float tintOpacity;

    // Noise
    float noiseStrength;
    float panelWidth;
    float panelHeight;
    float margin; // around the panel

    // Rounded corner mask
    float cornerRadius;
    float smoothCorners;

    // Border inside the panel edge (0 = none), premultiplied color
    float borderWidth;
    vec4 borderColor;
};

// Hash-based noise (deterministic, no animation)
float hash21(vec2 p) {
    p = fract(p * vec2(233.34, 851.73));
    p += dot(p, p + 23.45);
    return fract(p.x * p.y);
}

#include "corner.glsl"

void main() {
    // Layer 1: Tint overlay
    vec3 result = vec3(tintR, tintG, tintB);
    vec2 size = vec2(panelWidth, panelHeight);
    vec2 pos = (qt_TexCoord0 - 0.5) * (size + 2.0 * margin);

    // Layer 2: Per-pixel noise grain
    if (noiseStrength > 0.001) {
        vec2 noiseCoord = floor(pos + 0.5 * size);
        float n = hash21(noiseCoord);
        result += (n - 0.5) * noiseStrength;
    }

    // Rounded corner mask via SDF, with one device pixel of antialiasing whatever
    // the display scale
    float scale = 1.0 / length(vec2(dFdx(pos.x), dFdy(pos.x)));
    float dist = panelShape(pos, 0.5 * size, cornerRadius, smoothCorners > 0.5).x;

    // Premultiplied alpha (Qt Quick uses GL_ONE, GL_ONE_MINUS_SRC_ALPHA)
    vec4 panel = vec4(clamp(result, 0.0, 1.0) * tintOpacity, tintOpacity);
    if (borderWidth > 0.0) {
        // ShaderEffect passes colors premultiplied.
        float line = 1.0 - edgeCoverage(dist + borderWidth, scale);
        panel = mix(panel, borderColor + panel * (1.0 - borderColor.a), line);
    }

    fragColor = panel * edgeCoverage(dist, scale) * qt_Opacity;
}
