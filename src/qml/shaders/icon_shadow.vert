#version 440

layout(location = 0) in vec4 vertex;
layout(location = 1) in vec2 position;
layout(location = 0) out vec2 pos;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
};

out gl_PerVertex { vec4 gl_Position; };

void main()
{
    pos = position;
    gl_Position = qt_Matrix * vertex;
}
