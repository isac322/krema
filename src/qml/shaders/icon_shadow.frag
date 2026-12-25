#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float margin;
    vec4 firstRect;
    vec4 secondRect;
};

layout(binding = 1) uniform sampler2D shadow;
layout(binding = 2) uniform sampler2D icon;
layout(binding = 3) uniform sampler2D firstIcon;
layout(binding = 4) uniform sampler2D secondIcon;

// What an icon drawn at `rect` leaves uncovered at `pos`.
float uncovered(sampler2D image, vec4 rect, vec2 pos)
{
    vec2 uv = (pos - rect.xy) / max(rect.zw, vec2(1e-6));
    vec2 inside = step(vec2(0.0), uv) * step(uv, vec2(1.0));
    return 1.0 - texture(image, uv).a * inside.x * inside.y * step(1e-6, rect.z);
}

void main()
{
    // In icon sizes: the shadow reaches `margin` past the icon on every side.
    vec2 pos = qt_TexCoord0 * (1.0 + 2.0 * margin) - margin;
    // Nothing under any artwork: a translucent icon would show it.
    float alpha = texture(shadow, qt_TexCoord0).a
        * uncovered(icon, vec4(0.0, 0.0, 1.0, 1.0), pos)
        * uncovered(firstIcon, firstRect, pos)
        * uncovered(secondIcon, secondRect, pos);
    fragColor = vec4(0.0, 0.0, 0.0, alpha * qt_Opacity);
}
