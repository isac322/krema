#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float margin;
};

layout(binding = 1) uniform sampler2D shadow;
layout(binding = 2) uniform sampler2D icon;

void main()
{
    // In icon sizes: the shadow reaches `margin` past the icon on every side.
    vec2 pos = qt_TexCoord0 * (1.0 + 2.0 * margin) - margin;
    vec2 inside = step(vec2(0.0), pos) * step(pos, vec2(1.0));
    // Nothing under the artwork: a translucent icon would show it.
    float covered = texture(icon, pos).a * inside.x * inside.y;
    fragColor = vec4(0.0, 0.0, 0.0, texture(shadow, qt_TexCoord0).a * (1.0 - covered) * qt_Opacity);
}
