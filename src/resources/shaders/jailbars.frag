#version 330 core

// Applies the jailbars to the frame of the Spectrum, pixel by pixel, before the display shader

out vec4 frag_color;

uniform sampler2D u_frame;        // the frame of the Spectrum
uniform sampler2D u_jailbars;     // the jailbars of the frame: one texel per T-state (2 pixels), 1 where the ULA drew one

// A jailbar clears low bits of each channel (red, green, blue): 0xfdf9f9 on the left pixel of its T-state, 0xf9f9fd on the right one
const uvec3 LEFT_MASK  = uvec3(0xfdu, 0xf9u, 0xf9u);
const uvec3 RIGHT_MASK = uvec3(0xf9u, 0xf9u, 0xfdu);

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    vec4 color = texelFetch(u_frame, pixel, 0);

    if (texelFetch(u_jailbars, ivec2(pixel.x >> 1, pixel.y), 0).r > 0.0)
    {
        uvec3 bits = uvec3(color.rgb * 255.0 + 0.5) & ((pixel.x & 1) != 0 ? RIGHT_MASK : LEFT_MASK);
        color.rgb = vec3(bits) / 255.0;
    }

    frag_color = color;
}
