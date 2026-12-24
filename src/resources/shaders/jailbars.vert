#version 330 core

// A triangle strip that covers the whole target, without vertex data (gl_VertexID 0 to 3)

void main()
{
    vec2 position = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)) * 2.0 - 1.0;
    gl_Position = vec4(position, 0.0, 1.0);
}
