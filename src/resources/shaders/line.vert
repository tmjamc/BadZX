#version 330 core

layout(location = 0) in vec2 a_pos;

uniform vec2 u_resolution;
uniform vec2 u_offset;

void main()
{
    vec2 ndc = ((a_pos + u_offset) / u_resolution) * 2.0 - 1.0;
    ndc.y = -ndc.y;
    gl_Position = vec4(ndc, 0.0, 1.0);
}