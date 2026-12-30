#version 330 core

// What is done to the frame of the Spectrum before the display shader. The first thing is the mix of GigaScreen with the frame before.
//
// Then the jailbars: faint vertical lines over the screen (not the
// border), from the noise of the ULA's memory reads on the power rails, which leaks into the analog video. The ULA reads the
// screen in groups of 8 T-states, 16 pixels, the same on every line, so the lines stay still. Photos of a 48K and a 128K show
// two thin lines in each group, and some groups darker than others.
//
// Also draws the bus noise (16K, 48K): the noise of the CPU's accesses outside the ROM, faint lines at the T-states where
// they happen. In the border a loop whose length isn't a multiple of the line moves a little on each line, so the lines are diagonal,
// and they change with the code the CPU runs. Only what stands out from the accesses around it on the same line is drawn, so a busy
// loop shows its shape instead of an even shade.
//
// And the power ripple (any model): the ripple of a switching power adapter or of dried smoothing capacitors added to the video.
// Its frequency isn't locked to the lines, so each line starts a little further on the wave: thin diagonal lines that roll slowly,
// and the broad bands of the mains ripple (100 Hz, two per frame)

out vec4 frag_color;

uniform sampler2D u_frame;        // the frame of the Spectrum
uniform sampler2D u_previous_frame;
uniform float u_previous_weight; // of the previous frame in the mix, 0 for none
uniform sampler2D u_bus_noise;    // the accesses outside the ROM: one texel per T-state (2 pixels), their count
uniform float u_jailbars_level;  // 0 (off) to 1, from the display settings
uniform float u_bus_noise_level;
uniform float u_power_ripple_level;
uniform float u_time;             // seconds
uniform float u_line_pixels;      // pixels of a whole line of the model, borders and retrace included (2 per T-state)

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

#define RIPPLE_STRENGTH     0.08            // darkening at the centre of a ripple line, at the highest level
#define RIPPLE_PERIOD       44.5            // pixels of the beam between two ripples: on the 48K (448 per line) each line starts 3 pixels later
#define RIPPLE_SHARPNESS    8.0             // 1 is a plain wave; higher makes the lines thinner
#define RIPPLE_ROLL         30.0            // pixels per second the lines move along the beam
#define RIPPLE_WANDER       0.0005          // the frequency wanders with the load: part of the period
#define HUM_LEVEL           0.3             // part of the strength in the broad bands of the mains ripple
#define HUM_LINES           156.0           // lines between two bands: 100 Hz in a frame of 312 lines
#define HUM_ROLL            0.05            // bands per second that roll down the screen

#define PI                  3.14159265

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

// 1 where the CPU accessed memory outside the ROM in the T-state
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

float power_ripple(vec2 position)
{
    float period = RIPPLE_PERIOD * (1.0 + RIPPLE_WANDER * sin(u_time * 0.7));
    float beam = floor(position.y) * u_line_pixels + position.x + RIPPLE_ROLL * u_time;
    float lines = pow(0.5 + 0.5 * cos(2.0 * PI * beam / period), RIPPLE_SHARPNESS);
    float hum = 0.5 + 0.5 * cos(2.0 * PI * (position.y / HUM_LINES - HUM_ROLL * u_time));

    return (1.0 - HUM_LEVEL) * lines + HUM_LEVEL * hum;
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
    if (u_previous_weight > 0.0)
    {
        color = mix(color, texelFetch(u_previous_frame, pixel, 0), u_previous_weight);
    }

    float darkening = 0.0;
    if (u_jailbars_level > 0.0)
    {
        darkening += u_jailbars_level * JAILBARS_STRENGTH * jailbars(gl_FragCoord.xy);
    }
    if (u_bus_noise_level > 0.0)
    {
        darkening += u_bus_noise_level * BUS_NOISE_STRENGTH * bus_noise(pixel);
    }
    if (u_power_ripple_level > 0.0)
    {
        darkening += u_power_ripple_level * RIPPLE_STRENGTH * power_ripple(gl_FragCoord.xy);
    }

    frag_color = vec4(color.rgb * (1.0 - darkening), color.a);
}
