#version 330 core

layout (location = 0) in vec2 vertex_coord;
layout (location = 1) in vec2 texture_coord;

out vec2 TEX0;

void main()
{
    gl_Position = vec4(vertex_coord, 0.0, 1.0);
    TEX0 = texture_coord * 1.00001;
}