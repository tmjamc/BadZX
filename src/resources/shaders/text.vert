#version 330 core

layout(location = 0) in vec2 a_pos;
layout(location = 1) in vec2 a_uv;

out vec2 v_uv;

uniform vec2 u_screen_size;

void main()
{
    float x = (a_pos.x / u_screen_size.x) * 2.0 - 1.0;
    float y = 1.0 - (a_pos.y / u_screen_size.y) * 2.0;
    gl_Position = vec4(x, y, 0.0, 1.0);
    v_uv = a_uv;
}