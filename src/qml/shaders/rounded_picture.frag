#version 440
#extension GL_GOOGLE_include_directive : require

// A picture cut to the outline of the panels, with a hairline inside its edge that
// keeps a window apart from a background of the same color.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;

    float pictureWidth;
    float pictureHeight;
    float cornerRadius;
    float smoothCorners;
    float lineWidth;
    vec4 lineColor; // premultiplied
};

layout(binding = 1) uniform sampler2D source;

#include "corner.glsl"

void main() {
    vec2 size = vec2(pictureWidth, pictureHeight);
    vec2 pos = (qt_TexCoord0 - 0.5) * size;
    float scale = 1.0 / length(vec2(dFdx(pos.x), dFdy(pos.x)));
    float dist = panelShape(pos, 0.5 * size, cornerRadius, smoothCorners > 0.5).x;

    vec4 picture = texture(source, qt_TexCoord0);
    float line = 1.0 - edgeCoverage(dist + lineWidth, scale);
    picture = mix(picture, lineColor + picture * (1.0 - lineColor.a), line);
    fragColor = picture * edgeCoverage(dist, scale) * qt_Opacity;
}
