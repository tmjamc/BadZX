#version 330 core

// Draws the jailbars on the frame of the Spectrum before the display shader: faint vertical lines over the screen (not the
// border), from the noise of the ULA's memory reads on the power rails, which leaks into the analog video. The ULA reads the
// screen in groups of 8 T-states, 16 pixels, the same on every line, so the lines stay still. Photos of a 48K and a 128K show
// two thin lines in each group, and some groups darker than others.
//
// Also draws the bus noise (16K, 48K): the noise of the CPU's accesses to the lower 16K of RAM, faint lines at the T-states where
// they happen. In the border a loop whose length isn't a multiple of the line moves a little on each line, so the lines are diagonal,
// and they change with the code the CPU runs. Only what stands out from the accesses around it on the same line is drawn, so a busy
// loop shows its shape instead of an even shade

out vec4 frag_color;

uniform sampler2D u_frame;        // the frame of the Spectrum
uniform sampler2D u_bus_noise;    // the accesses to the lower 16K of RAM: one texel per T-state (2 pixels), their count
uniform float u_jailbars_level;  // 0 (off) to 1, from the display settings
uniform float u_bus_noise_level;

#define JAILBARS_STRENGTH   0.08            // darkening at the centre of a line, at the highest level
#define JAILBARS_PERIOD     16.0            // pixels between groups: one group of fetches of the ULA (8 T-states)
#define JAILBARS_PHASE      2.0             // pixels from the left edge of the screen to the first line of the first group
#define JAILBARS_SECOND     6.0             // pixels from the first line of a group to the second
#define JAILBARS_SECOND_LEVEL 0.7           // strength of the second line, against the first
#define JAILBARS_SIGMA      1.0             // width of a line, in pixels
#define JAILBARS_VARIATION  0.5             // how much the strength changes from one group to the next (0 to 1)

#define BUS_NOISE_STRENGTH  0.10            // darkening of a lone access, at the highest level
#define BUS_NOISE_RADIUS    4               // pixels on each side of the blur
#define BUS_NOISE_SIGMA     1.5             // width of the blur, in pixels
#define BUS_NOISE_AVERAGE   16              // T-states on each side for the average of the accesses around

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

// 1 where the CPU accessed the lower 16K of RAM in the T-state
float bus_access(int tact, int y, int last_tact)
{
    return min(texelFetch(u_bus_noise, ivec2(clamp(tact, 0, last_tact), y), 0).r * 255.0, 1.0);
}

float bus_noise(ivec2 pixel)
{
    int last_tact = textureSize(u_bus_noise, 0).x - 1;

    float blurred = 0.0;
    float total = 0.0;
    for (int i = -BUS_NOISE_RADIUS; i <= BUS_NOISE_RADIUS; i++)
    {
        float weight = exp(-float(i * i) / (2.0 * BUS_NOISE_SIGMA * BUS_NOISE_SIGMA));
        blurred += weight * bus_access((pixel.x + i) >> 1, pixel.y, last_tact);
        total += weight;
    }

    float average = 0.0;
    int tact = pixel.x >> 1;
    for (int i = -BUS_NOISE_AVERAGE; i <= BUS_NOISE_AVERAGE; i++)
    {
        average += bus_access(tact + i, pixel.y, last_tact);
    }
    average /= float(2 * BUS_NOISE_AVERAGE + 1);

    // A lone access covers 2 pixels: its centre gets about half of the blur, scaled up to reach the strength
    return clamp((blurred / total - average) * 2.0, 0.0, 1.0);
}

float jailbars(vec2 position)
{
    if (position.x < SCREEN_LEFT || position.x >= SCREEN_RIGHT || position.y < SCREEN_TOP || position.y >= SCREEN_BOTTOM)
    {
        return 0.0;
    }

    // Position inside the group, from its first line; the nearest copy of each line, also from the groups on each side
    float x = position.x + 0.5 - SCREEN_LEFT - JAILBARS_PHASE;
    float group = floor(x / JAILBARS_PERIOD);
    float offset = x - group * JAILBARS_PERIOD;

    float amount = max(line(offset), line(offset - JAILBARS_PERIOD))
        + JAILBARS_SECOND_LEVEL * max(line(offset - JAILBARS_SECOND), line(offset + JAILBARS_PERIOD - JAILBARS_SECOND));
    return amount * (1.0 - JAILBARS_VARIATION * group_level(group));
}

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    vec4 color = texelFetch(u_frame, pixel, 0);

    float darkening = 0.0;
    if (u_jailbars_level > 0.0)
    {
        darkening += u_jailbars_level * JAILBARS_STRENGTH * jailbars(gl_FragCoord.xy);
    }
    if (u_bus_noise_level > 0.0)
    {
        darkening += u_bus_noise_level * BUS_NOISE_STRENGTH * bus_noise(pixel);
    }

    frag_color = vec4(color.rgb * (1.0 - darkening), color.a);
}
