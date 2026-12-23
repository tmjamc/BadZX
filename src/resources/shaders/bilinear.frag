#version 330 core

in  vec2 tex_coord;
out vec4 frag_color;

uniform sampler2D u_frame;        // the frame of the Spectrum

void main()
{
    frag_color = texture(u_frame, tex_coord);
}