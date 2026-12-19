#version 330 core

in vec2 v_uv;

out vec4 frag_color;

uniform sampler2D u_atlas;
uniform vec4 u_text_rgba;

void main()
{
    vec4 c = texture(u_atlas, v_uv);
    frag_color = c * u_text_rgba;
}