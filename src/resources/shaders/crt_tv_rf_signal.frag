#version 330 core

// The picture of the RF filter as the TV decodes it, without the noise nor the scanlines, which crt_tv_rf.frag adds. It's drawn with the
// lines of the Spectrum and a few texels per pixel, so its cost doesn't depend on the size of the window.

out vec4 frag_color;

uniform vec2 u_frame_size;        // size of the frame texture, in Spectrum pixels
uniform float u_texels_per_pixel; // of what is drawn here, across the picture
uniform sampler2D u_frame;        // the frame of the Spectrum, already mixed with the one before (GigaScreen)
uniform sampler2D u_previous_frame; // the one before
uniform float u_previous_weight;  // its part in u_frame, 0 for none
uniform float u_pixels_per_cycle; // Spectrum pixels per cycle of the colour subcarrier
uniform float u_line_phase;       // cycles that the subcarrier advances from the start of a line to the start of the next one
uniform vec2 u_frame_phases;      // cycles at the start of the first line of the frame, and of the previous one
uniform vec2 u_first_v_signs;     // of V in the first line of each one: 1.0 or -1.0

// ---------------------------------------------------------------------------
// RF signal
// The Spectrum's modulator sends a PAL composite signal on a UHF carrier, and the
// TV tuner and IF filters cut its bandwidth. All widths and delays are in source pixels.
// ---------------------------------------------------------------------------
#define rfLumaSigma       0.7    // luma low-pass: the tuner and IF filters soften the picture
#define rfChromaSigma     2.0    // chroma low-pass, much narrower: colours bleed over several pixels
#define rfChromaDelay     1.0    // chroma arrives later than luma, so colours trail to the right
#define rfPalAverage      0.5    // PAL delay line: weight of the previous line in the chroma (0.5 = real PAL, 0 = off)
#define rfPeaking         0.25   // the TV's sharpening of the soft luma: bright and dark rims on edges
#define rfGhostDelay      4.0    // a reflected copy of the signal (aerial cable, multipath) ...
#define rfGhostLevel      0.12   // ... this much weaker, drawn to the right of the picture
#define rfSaturation      0.85   // chroma level after the tuner
#define rfCrossColour     1.0    // false colours of the fine patterns of the luma, which the TV takes for chroma (0 = off, 1.0 = real)

#define LUMA_TAPS         2      // taps on each side of the centre
#define CHROMA_TAPS       4
#define CROSS_COLOUR_TAPS 6      // whole pixels: 3 times rfChromaSigma

const float TAU  = 6.2831853;
const vec3  LUMA = vec3(0.299, 0.587, 0.114);

// PAL (BT.601) YUV
const mat3 RGB_TO_YUV = mat3(0.299, -0.14713,  0.615,
                             0.587, -0.28886, -0.51499,
                             0.114,  0.436,   -0.10001);

const mat3 YUV_TO_RGB = mat3(1.0,      1.0,      1.0,
                             0.0,     -0.39465,  2.03211,
                             1.13983, -0.58060,  0.0);

// Horizontal gaussian low-pass of the picture, on one source line, centred at x (in source pixels)
vec3 lowPass(float x, float v, float sigma, int taps)
{
    float spacing = max(0.75 * sigma, 0.5);    // taps close enough that no source pixel falls between them
    vec3  acc     = vec3(0.0);
    float weights = 0.0;
    for (int j = -taps; j <= taps; ++j)
    {
        float o = float(j) * spacing;
        float w = exp(-0.5 * o * o / (sigma * sigma));
        // Explicit LOD 0: no derivative / LOD computation per fetch
        acc     += w * textureLod(u_frame, vec2((x + o) / u_frame_size.x, v), 0.0).rgb;
        weights += w;
    }
    return acc / weights;
}

// The false colours (U and V): what the luma has at the frequency of the colour subcarrier, decoded as if it was chroma.
// x is the centre of the chroma filter.
vec2 crossColour(float x, float line)
{
    // The line above, for the delay line, and this one. Each vec2 has a value of each line.
    vec2 lines = vec2(line - 1.0, line);
    vec2 rows  = (max(lines, 0.0) + 0.5) / u_frame_size.y;

    // Of each frame: the sines and cosines of the luma at the subcarrier, before the phase of each line
    vec2  sin0 = vec2(0.0), cos0 = vec2(0.0);
    vec2  sin1 = vec2(0.0), cos1 = vec2(0.0);
    float total = 0.0;
    float base  = floor(x);

    for (int k = -CROSS_COLOUR_TAPS; k <= CROSS_COLOUR_TAPS; k++)
    {
        float centre = base + float(k) + 0.5;
        float u = clamp(centre, 0.5, u_frame_size.x - 0.5) / u_frame_size.x;
        float d = centre - x;
        float w = exp(-0.5 * d * d / (rfChromaSigma * rfChromaSigma));
        float p = TAU * centre / u_pixels_per_cycle;
        vec2  carrier = w * vec2(sin(p), cos(p));
        total += w;

        vec2 luma = vec2(dot(LUMA, textureLod(u_frame, vec2(u, rows.x), 0.0).rgb),
                         dot(LUMA, textureLod(u_frame, vec2(u, rows.y), 0.0).rgb));
        if (u_previous_weight > 0.0)
        {
            // Each frame has its own phase, so the previous one is taken out of the mix
            vec2 previous = u_previous_weight * vec2(dot(LUMA, textureLod(u_previous_frame, vec2(u, rows.x), 0.0).rgb),
                                                     dot(LUMA, textureLod(u_previous_frame, vec2(u, rows.y), 0.0).rgb));
            luma -= previous;
            sin1 += previous * carrier.x;
            cos1 += previous * carrier.y;
        }
        sin0 += luma * carrier.x;
        cos0 += luma * carrier.y;
    }

    vec2 phases0 = TAU * fract(lines * u_line_phase + u_frame_phases.x);
    vec2 phases1 = TAU * fract(lines * u_line_phase + u_frame_phases.y);
    vec2 vSigns  = 1.0 - 2.0 * mod(lines, 2.0);
    vec2 us = sin0 * cos(phases0) + cos0 * sin(phases0) + sin1 * cos(phases1) + cos1 * sin(phases1);
    vec2 vs = vSigns * (u_first_v_signs.x * (cos0 * cos(phases0) - sin0 * sin(phases0)) + u_first_v_signs.y * (cos1 * cos(phases1) - sin1 * sin(phases1)));

    // A pixel has one colour and the subcarrier keeps running inside it: the average of the carrier in the pixel is the one of its centre by this
    float half_angle = 0.5 * TAU / u_pixels_per_cycle;
    float level = 2.0 * sin(half_angle) / half_angle / total;

    vec2 weights = vec2(rfPalAverage, 1.0 - rfPalAverage);
    return level * vec2(dot(us, weights), dot(vs, weights));
}

void main()
{
    float x   = gl_FragCoord.x / u_texels_per_pixel;
    float v   = gl_FragCoord.y / u_frame_size.y;
    float vUp = (gl_FragCoord.y - 1.0) / u_frame_size.y;    // the texture repeats its first line above it

    // Chroma: narrow band and late. Its wide low-pass also gives the base of the luma peaking.
    vec3 wide    = RGB_TO_YUV * lowPass(x - rfChromaDelay, v,   rfChromaSigma, CHROMA_TAPS);
    vec2 uvAbove = (RGB_TO_YUV * lowPass(x - rfChromaDelay, vUp, rfChromaSigma, CHROMA_TAPS)).yz;
    vec2 chroma  = mix(wide.yz, uvAbove, rfPalAverage);                  // the PAL delay line averages two lines
    chroma = (chroma + rfCrossColour * crossColour(x - rfChromaDelay, floor(gl_FragCoord.y))) * rfSaturation;

    // Luma: soft, sharpened again by the TV, plus the ghost (only its edges: the AGC keeps the flat areas)
    float y      = (RGB_TO_YUV * lowPass(x, v, rfLumaSigma, LUMA_TAPS)).x;
    float yGhost = (RGB_TO_YUV * lowPass(x - rfGhostDelay, v, rfLumaSigma, LUMA_TAPS)).x;
    y += rfPeaking * (y - wide.x) + rfGhostLevel * (yGhost - y);

    frag_color = vec4(YUV_TO_RGB * vec3(y, chroma), 1.0);                // also under 0.0 and over 1.0: the noise is added to it
}
