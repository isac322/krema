#version 140
// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

uniform mat4 modelViewProjectionMatrix;

in vec4 position;
in vec4 texcoord;

out vec2 devicePos;

void main()
{
    devicePos = texcoord.st;
    gl_Position = modelViewProjectionMatrix * position;
}
