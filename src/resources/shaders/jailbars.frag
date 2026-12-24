#version 330 core

// Applies the jailbars to the frame of the Spectrum before the display shader. A jailbar is noise on the video signal, so it
// darkens a soft spot of the line around its T-state: a short horizontal blur of the jailbars, as an analog signal would

out vec4 frag_color;

uniform sampler2D u_frame;        // the frame of the Spectrum
uniform sampler2D u_jailbars;     // the jailbars of the frame: one texel per T-state (2 pixels), 1 where the ULA drew one

#define JAILBARS_STRENGTH   0.03                        // darkening at the centre of a jailbar
#define JAILBARS_TINT       vec3(1.0, 1.0, 1.0)         // darkening of each channel: a little more green, like the old masks
#define JAILBARS_RADIUS     3                           // pixels on each side
#define JAILBARS_SIGMA      1.4                         // width of the blur, in pixels

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    vec4 color = texelFetch(u_frame, pixel, 0);
    int last_tact = textureSize(u_jailbars, 0).x - 1;

    float amount = 0.0;
    float total = 0.0;

    for (int i = -JAILBARS_RADIUS; i <= JAILBARS_RADIUS; i++)
    {
        float weight = exp(-float(i * i) / (2.0 * JAILBARS_SIGMA * JAILBARS_SIGMA));
        int tact = clamp((pixel.x + i) >> 1, 0, last_tact);
        amount += weight * texelFetch(u_jailbars, ivec2(tact, pixel.y), 0).r;
        total += weight;
    }

    // A jailbar covers 2 pixels: its centre gets about 2 / 3 of the full weight, scaled up to reach the strength
    amount = min(amount / total * 1.5, 1.0);

    frag_color = vec4(color.rgb * (1.0 - JAILBARS_STRENGTH * amount * JAILBARS_TINT), color.a);
}
