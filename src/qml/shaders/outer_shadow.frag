#version 440
#extension GL_GOOGLE_include_directive : require

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;

    float panelWidth;
    float panelHeight;
    float cornerRadius;
    float elevation;
    float lightX;
    float lightY;
    float lightZ;
    float lightRadius;
    float shadowR;
    float shadowG;
    float shadowB;
    float shadowA;
    float margin;
    float maskPanel;
};

// Only the outline of the glass is used here.
vec3 backdropBlurred(vec2 pos, float level) { return vec3(0.0); }
vec3 backdropSharp(vec2 pos) { return vec3(0.0); }

#include "liquid_glass.glsl"

float roundedBoxSDF(vec2 center, vec2 halfSize, float radius) {
    vec2 d = abs(center) - halfSize + vec2(radius);
    return min(max(d.x, d.y), 0.0) + length(max(d, 0.0)) - radius;
}

float panelSDF(vec2 pos, vec2 halfSize) {
    return maskPanel > 2.5 ? glassShape(pos, halfSize, cornerRadius).x : roundedBoxSDF(pos, halfSize, cornerRadius);
}

// erf approximation (Abramowitz & Stegun, max error ~5e-4)
float erf_approx(float x) {
    float s = sign(x);
    float a = abs(x);
    float t = 1.0 + (0.278393 + (0.230389 + 0.078108 * (a * a)) * a) * a;
    t *= t;
    return s - s / (t * t);
}

void main() {
    // Total ShaderEffect size = panel + margin on each side
    vec2 totalSize = vec2(panelWidth + margin * 2.0,
                          panelHeight + margin * 2.0);

    // Convert tex coords to ground-plane coordinates (panel center = origin)
    vec2 groundPos = qt_TexCoord0 * totalSize - totalSize * 0.5;

    // Project: ray from light L through ground pixel P hits panel plane (z = elevation)
    // t = (Lz - elevation) / Lz
    float t = (lightZ - elevation) / lightZ;
    vec2 lightXY = vec2(lightX, lightY);
    vec2 Q = lightXY + t * (groundPos - lightXY);

    // Evaluate panel SDF at projected point
    vec2 halfSize = vec2(panelWidth, panelHeight) * 0.5;
    float d = panelSDF(Q, halfSize);

    // lightRadius = Gaussian sigma directly (bigger light = softer shadow)
    float sigma = max(lightRadius, 0.5);

    // erf-based Gaussian-convolved SDF shadow
    // erf(d / (sigma * sqrt(2))) gives exact Gaussian blur for straight edges
    float shadow = 0.5 - 0.5 * erf_approx(d / (sigma * 1.4142135));

    // Mask out shadow inside the panel body (prevents dark overlay on panel);
    // maskPanel 0 keeps it, for a panel drawn floating above the ground.
    // maskPanel 2 cuts it exactly at the panel edge, so none of it shows
    // through a panel border.
    // maskPanel 3 is a Liquid Glass panel: cornerRadius is that of continuous
    // corners, and the shadow takes exactly what the glass leaves of a pixel.
    float panelDist = panelSDF(groundPos, halfSize);
    if (maskPanel > 2.5) {
        shadow *= 1.0 - glassCoverage(panelDist, 1.0 / length(vec2(dFdx(groundPos.x), dFdy(groundPos.x))));
    } else if (maskPanel > 1.5) {
        float px = max(length(vec2(dFdx(panelDist), dFdy(panelDist))), 1e-4);
        shadow *= clamp(0.5 + panelDist / px, 0.0, 1.0);
    } else if (maskPanel > 0.5) {
        shadow *= smoothstep(-1.5, 0.5, panelDist);
    }

    float alpha = shadow * shadowA * qt_Opacity;
    fragColor = vec4(shadowR * alpha, shadowG * alpha, shadowB * alpha, alpha);
}
