#version 330 core

uniform vec2 u_resolution;
uniform float u_scale;
uniform vec2 u_rect_pos;
uniform vec2 u_rect_size;

// What is drawn around the rectangle, in pixels at 100 %: the room of its shadow (rect.frag)
vec2 u_pad_tl = vec2(20.0); // left, top
vec2 u_pad_br = vec2(25.0); // right, bottom

out vec2 frag_coord;

void main()
{
    // Strip order: (0,0) (1,0) (0,1) (1,1)
    vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    vec2 pos    = u_rect_pos - u_pad_tl * u_scale + corner * (u_rect_size + (u_pad_tl + u_pad_br) * u_scale);
    frag_coord = pos;

    // Pixels (origin top-left, Y down) -> NDC (origin center, Y up)
    vec2 ndc = pos / u_resolution * 2.0 - 1.0;
    ndc.y = -ndc.y;
    gl_Position = vec4(ndc, 0.0, 1.0);
}
