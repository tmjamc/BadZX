#version 330 core

// Draws the jailbars on the frame of the Spectrum before the display shader: faint vertical lines over the screen (not the
// border), from the noise of the ULA's memory reads on the power rails, which leaks into the analog video. The ULA reads the
// screen in groups of 8 T-states, 16 pixels, the same on every line, so the lines stay still. Photos of a 48K and a 128K show
// two thin lines in each group, and some groups darker than others

out vec4 frag_color;

uniform sampler2D u_frame;        // the frame of the Spectrum

#define JAILBARS_STRENGTH   0.04            // darkening at the centre of a line
#define JAILBARS_PERIOD     16.0            // pixels between groups: one group of fetches of the ULA (8 T-states)
#define JAILBARS_PHASE      2.0             // pixels from the left edge of the screen to the first line of the first group
#define JAILBARS_SECOND     6.0             // pixels from the first line of a group to the second
#define JAILBARS_SECOND_LEVEL 0.7           // strength of the second line, against the first
#define JAILBARS_SIGMA      1.0             // width of a line, in pixels
#define JAILBARS_VARIATION  0.5             // how much the strength changes from one group to the next (0 to 1)

#define SCREEN_LEFT         48.0
#define SCREEN_RIGHT        304.0
#define SCREEN_TOP          48.0
#define SCREEN_BOTTOM       240.0

// A fixed value between 0 and 1 for each group
float group_level(float group)
{
    return fract(sin(group * 12.9898 + 4.1414) * 43758.5453);
}

float line(float distance)
{
    return exp(-(distance * distance) / (2.0 * JAILBARS_SIGMA * JAILBARS_SIGMA));
}

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    vec4 color = texelFetch(u_frame, pixel, 0);
    vec2 position = gl_FragCoord.xy;

    if (position.x < SCREEN_LEFT || position.x >= SCREEN_RIGHT || position.y < SCREEN_TOP || position.y >= SCREEN_BOTTOM)
    {
        frag_color = color;
        return;
    }

    // Position inside the group, from its first line; the nearest copy of each line, also from the groups on each side
    float x = position.x + 0.5 - SCREEN_LEFT - JAILBARS_PHASE;
    float group = floor(x / JAILBARS_PERIOD);
    float offset = x - group * JAILBARS_PERIOD;

    float amount = max(line(offset), line(offset - JAILBARS_PERIOD))
        + JAILBARS_SECOND_LEVEL * max(line(offset - JAILBARS_SECOND), line(offset + JAILBARS_PERIOD - JAILBARS_SECOND));
    amount *= 1.0 - JAILBARS_VARIATION * group_level(group);

    frag_color = vec4(color.rgb * (1.0 - JAILBARS_STRENGTH * amount), color.a);
}
