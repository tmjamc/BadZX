#version 330 core

// Each glyph is two triangles, without vertex data: its corners come from gl_VertexID

#define GLYPHS_MAX 100 // As in ui_text.c. OpenGL promises room for 256 vectors

out vec2 v_uv;

uniform vec2 u_screen_size;
uniform vec4 u_glyphs[GLYPHS_MAX * 2]; // of each glyph: its left, top, right and bottom, and the same in the texture

void main()
{
    int glyph  = gl_VertexID / 6 * 2;
    int corner = gl_VertexID % 6; // top left, top right, bottom right, top left, bottom right, bottom left
    bool right  = corner == 1 || corner == 2 || corner == 4;
    bool bottom = corner == 2 || corner == 4 || corner == 5;

    vec4 position = u_glyphs[glyph];
    vec4 uv       = u_glyphs[glyph + 1];

    float x = ((right ? position.z : position.x) / u_screen_size.x) * 2.0 - 1.0;
    float y = 1.0 - ((bottom ? position.w : position.y) / u_screen_size.y) * 2.0;
    gl_Position = vec4(x, y, 0.0, 1.0);
    v_uv = vec2(right ? uv.z : uv.x, bottom ? uv.w : uv.y);
}
