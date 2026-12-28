#version 440

layout(location = 0) in vec2 pos;
layout(location = 0) out vec4 fragColor;

// Lengths and positions are pixels in the coordinates of the IconShadowLayer.
// Filled by iconshadow.cpp.
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float placeholderRadius; // corner radius of an icon without a picture, or -1
    float cutout;            // 1 = no shadow under the icon itself
    float outlineSize;       // texels of `silhouette` on each side
    vec4 icon;               // centre, size, angle in radians
    vec4 panel;              // centre, half its size
    vec4 lamp;               // foot, softness: Gaussian sigma as in outer_shadow.frag,
                             // 1 = shadows show within the panel's outline
    vec4 spread;             // enlargement of an icon's shadow on the panel and
                             // on the desktop, of the panel's own shadow, 1 = it has one
    vec4 ground;             // panel corner radius, 1 = the desktop shows shadows,
                             // 1 = the panel's shadow is drawn under the panel too,
                             // 1 = the icon covers its shadow
    vec4 ink;                // color, intensity
};
layout(binding = 1) uniform sampler2D silhouette;

float roundedBoxSDF(vec2 center, vec2 halfSize, float radius) {
    vec2 d = abs(center) - halfSize + vec2(radius);
    return min(max(d.x, d.y), 0.0) + length(max(d, 0.0)) - radius;
}

float erf_approx(float x) {
    float s = sign(x);
    float a = abs(x);
    float t = 1.0 + (0.278393 + (0.230389 + 0.078108 * (a * a)) * a) * a;
    t *= t;
    return s - s / (t * t);
}

float blurredEdge(float distance) {
    return 0.5 - 0.5 * erf_approx(distance / (lamp.z * 1.4142135));
}

// Alpha of the icon's picture, fading to nothing past its border like a
// texture with a transparent border.
float pictureAlpha(vec2 uv, float lod, float texels) {
    vec2 rim = clamp(min(uv, 1.0 - uv) * texels + 0.5, 0.0, 1.0);
    return textureLod(silhouette, uv, lod).a * rim.x * rim.y;
}

// The point in icon coordinates: 0..1 inside the icon.
vec2 inIcon(vec2 point) {
    vec2 d = point - icon.xy;
    float c = cos(icon.w);
    float s = sin(icon.w);
    return vec2(c * d.x + s * d.y, c * d.y - s * d.x) / icon.z + 0.5;
}

// The silhouette blurred with a Gaussian. The blur of the mipmap whose texels
// are as large as the distance between the taps fills the gaps between them, so
// 25 taps do for any softness and zoom.
float blurredIcon(vec2 uv) {
    if (placeholderRadius >= 0.0) {
        return blurredEdge(roundedBoxSDF((uv - 0.5) * icon.z, vec2(icon.z * 0.5), placeholderRadius));
    }
    float sigma = lamp.z / icon.z;
    float stride = 0.9 * sigma;
    float lod = max(log2(stride * outlineSize), 0.0);
    float texels = outlineSize / exp2(lod);
    // The variance a texel adds is taken off the kernel.
    float variance = max(sigma * sigma - 0.25 / (texels * texels), 0.09 * stride * stride);
    float total = 0.0;
    float weights = 0.0;
    for (int y = 0; y < 5; ++y) {
        for (int x = 0; x < 5; ++x) {
            vec2 offset = (vec2(float(x), float(y)) - 2.0) * stride;
            float weight = exp(-dot(offset, offset) / (2.0 * variance));
            total += weight * pictureAlpha(uv + offset, lod, texels);
            weights += weight;
        }
    }
    return total / weights;
}

void main() {
    // Nothing shows through the solid parts of the icon.
    vec2 uv = inIcon(pos);
    vec2 inside = step(vec2(0.0), uv) * step(uv, vec2(1.0));
    float drawn = ground.w * inside.x * inside.y * (placeholderRadius >= 0.0 ? 1.0 : textureLod(silhouette, uv, 0.0).a);
    float shown = drawn > 0.995 ? 0.0 : 1.0 - cutout * drawn;

    float edge = roundedBoxSDF(pos - panel.xy, panel.zw, ground.x);
    float px = max(length(vec2(dFdx(edge), dFdy(edge))), 1e-4);
    float onPanel = clamp(0.5 - edge / px, 0.0, 1.0);
    shown *= mix(ground.y, lamp.w, onPanel);

    if (shown <= 0.0) {
        fragColor = vec4(0.0);
        return;
    }

    // The ray from the lamp through this pixel meets the icons' plane here.
    vec2 hit = lamp.xy + (pos - lamp.xy) / mix(spread.y, spread.x, onPanel);
    vec2 hitIcon = inIcon(hit);
    // The area drawn spans the shadow on the panel and the one on the desktop.
    // Between them is nothing to blur. 2.6 sigma as in iconshadow.cpp.
    if (any(greaterThan(abs(hitIcon - 0.5), vec2(0.5 + 2.6 * lamp.z / icon.z)))) {
        fragColor = vec4(0.0);
        return;
    }
    float shadow = shown * blurredIcon(hitIcon);

    // Light the panel already blocks is not blocked again: together they are
    // as dark as one shadow.
    vec2 panelHit = lamp.xy + (pos - lamp.xy) / spread.z;
    float taken = spread.w * blurredEdge(roundedBoxSDF(panelHit - panel.xy, panel.zw, ground.x))
        * (1.0 - onPanel * (1.0 - ground.z));
    shadow *= ink.a * (1.0 - taken) / max(1.0 - ink.a * taken, 1e-3);

    float alpha = shadow * qt_Opacity;
    fragColor = vec4(ink.rgb * alpha, alpha);
}
