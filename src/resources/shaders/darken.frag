#version 330 core

out vec4 frag_color;

uniform float u_darken_amount; // 0.0 = no darken, 1.0 = fully black

void main()
{
    frag_color = vec4(0.0, 0.0, 0.0, u_darken_amount);
}