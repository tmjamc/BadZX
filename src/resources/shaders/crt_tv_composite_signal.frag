#version 330 core

// The picture of the composite filter as the TV decodes it, without the scanlines, which crt_tv_composite.frag adds. It's drawn with the
// lines of the Spectrum and a few texels per pixel, so its cost doesn't depend on the size of the window.

out vec4 frag_color;

uniform vec2 u_frame_size;        // size of the frame texture, in Spectrum pixels
uniform float u_texels_per_pixel; // of what is drawn here, across the picture
uniform sampler2D u_frame;        // the frame of the Spectrum
uniform sampler2D u_previous_frame; // the one before, for GigaScreen: mixed after decoding each one with its own subcarrier
uniform float u_previous_weight;  // of the previous frame in the mix, 0 for none

// ---- PAL composite signal ----
// The picture is encoded as the composite signal is (luma + chroma on a subcarrier, with V inverted on every other line) and decoded
// again as a TV does. The TV takes the fine patterns of the luma for colour: fringes on the edges, and solid colours made with black
// and white pixels. In flat areas the picture doesn't change.
uniform float u_pixels_per_cycle; // Spectrum pixels per cycle of the subcarrier
uniform float u_line_phase;       // cycles that the subcarrier advances from the start of a line to the start of the next one
uniform vec2 u_frame_phases;      // cycles at the start of the first line of the frame, and of the previous one
uniform vec2 u_first_v_signs;     // of V in the first line of each one: 1.0 or -1.0

#define compositeStrength   0.5   // of the decoded picture over the clean one: 0.0 = off, 1.0 = the whole signal, too soft and wavy
#define lumaWidth           1.0   // luma filter half-width, in subcarrier cycles
#define chromaWidth         2.0   // chroma filter half-width, in cycles (more = more colour bleed)
                                  //   keep both whole so the carrier is cancelled and flat areas stay clean
#define SUBSAMPLES          4     // signal samples per Spectrum pixel
#define TAPS                4     // pixels on each side that can be inside the filters: chromaWidth cycles

const float TAU = 6.2831853;

// PAL (BT.601) YUV
const mat3 RGB_TO_YUV = mat3(0.299, -0.14713,  0.615,
                             0.587, -0.28886, -0.51499,
                             0.114,  0.436,   -0.10001);

const mat3 YUV_TO_RGB = mat3(1.0,      1.0,      1.0,
                             0.0,     -0.39465,  2.03211,
                             1.13983, -0.58060,  0.0);

// What the decoding of a line needs, and what is added up of it. Each vec2 has a value of the line above (for the delay line) and of this one
struct Lines
{
    vec2 sines;         // of the phase of the subcarrier at the start of the line
    vec2 cosines;
    vec2 vSigns;
    float luma;         // only of this line
    vec2 sinChromas;
    vec2 cosChromas;
};

Lines startLines(vec2 lines, float framePhase, float firstVSign)
{
    vec2 phases = TAU * fract(lines * u_line_phase + framePhase);
    return Lines(sin(phases), cos(phases), firstVSign * (1.0 - 2.0 * mod(lines, 2.0)), 0.0, vec2(0.0), vec2(0.0));
}

// Adds one Spectrum pixel of each line, with the weights of its luma, sine and cosine in the luma, and in the chroma multiplied by the
// carrier (sine and cosine)
void addPixels(inout Lines l, sampler2D frame, float u, vec2 rows, vec3 lumaWeights, vec3 sinWeights, vec3 cosWeights)
{
    // explicit LOD 0: no derivative / LOD computation per fetch
    mat2x3 yuv = RGB_TO_YUV * mat2x3(textureLod(frame, vec2(u, rows.x), 0.0).rgb,
                                     textureLod(frame, vec2(u, rows.y), 0.0).rgb);

    // U sin(p + phase) + V cos(p + phase), as a sine and a cosine of p: p is the same in both lines
    vec2 us          = vec2(yuv[0].y, yuv[1].y);
    vec2 vs          = vec2(yuv[0].z, yuv[1].z) * l.vSigns;
    vec2 sines       = us * l.cosines - vs * l.sines;
    vec2 cosines     = us * l.sines + vs * l.cosines;
    vec3 signalAbove = vec3(yuv[0].x, sines.x, cosines.x);
    vec3 signal      = vec3(yuv[1].x, sines.y, cosines.y);

    l.luma       += dot(signal, lumaWeights);
    l.sinChromas += vec2(dot(signalAbove, sinWeights), dot(signal, sinWeights));
    l.cosChromas += vec2(dot(signalAbove, cosWeights), dot(signal, cosWeights));
}

vec3 getPicture(Lines l, float lumaTotal, float chromaTotal)
{
    vec2 sinChromas = l.sinChromas * 2.0 / chromaTotal;
    vec2 cosChromas = l.cosChromas * 2.0 / chromaTotal;

    vec2 us = sinChromas * l.cosines + cosChromas * l.sines;
    vec2 vs = (cosChromas * l.cosines - sinChromas * l.sines) * l.vSigns;

    // The TV averages the chroma of each line with the one of the line above (the PAL delay line)
    vec2 weights = vec2(0.5);
    return clamp(YUV_TO_RGB * vec3(l.luma / lumaTotal, dot(us, weights), dot(vs, weights)), 0.0, 1.0);
}

// x is in Spectrum pixels
vec3 compositePicture(float x, float line)
{
    float base  = floor(x);
    vec2  lines = vec2(line - 1.0, line);
    vec2  rows  = (max(lines, 0.0) + 0.5) / u_frame_size.y;

    Lines current  = startLines(lines, u_frame_phases.x, u_first_v_signs.x);
    Lines previous = startLines(lines, u_frame_phases.y, u_first_v_signs.y);

    float hLuma       = lumaWidth   * u_pixels_per_cycle;
    float hChroma     = chromaWidth * u_pixels_per_cycle;
    float lumaTotal   = 0.0;
    float chromaTotal = 0.0;

    for (int k = -TAPS; k <= TAPS; k++)
    {
        float n = base + float(k);
        float u = (clamp(n, 0.0, u_frame_size.x - 1.0) + 0.5) / u_frame_size.x;

        // The pixel has one colour, but the subcarrier keeps running inside it
        vec3 lumaWeights = vec3(0.0);
        vec3 sinWeights  = vec3(0.0);
        vec3 cosWeights  = vec3(0.0);
        for (int j = 0; j < SUBSAMPLES; j++)
        {
            float t = n + (float(j) + 0.5) / float(SUBSAMPLES);
            float d = abs(t - x);
            float p = TAU * t / u_pixels_per_cycle;
            vec3  parts = vec3(1.0, sin(p), cos(p)); // of the signal: luma, sine and cosine

            // Triangle windows: a low-pass for the luma, and for the chroma after multiplying it by the carrier
            vec3 chromaParts = parts * max(0.0, 1.0 - d / hChroma);
            lumaWeights += parts * max(0.0, 1.0 - d / hLuma);
            sinWeights  += chromaParts * parts.y;
            cosWeights  += chromaParts * parts.z;
            chromaTotal += chromaParts.x;
        }
        lumaTotal += lumaWeights.x;

        addPixels(current, u_frame, u, rows, lumaWeights, sinWeights, cosWeights);
        if (u_previous_weight > 0.0)
        {
            addPixels(previous, u_previous_frame, u, rows, lumaWeights, sinWeights, cosWeights);
        }
    }

    vec3 picture = getPicture(current, lumaTotal, chromaTotal);
    if (u_previous_weight > 0.0)
    {
        picture = mix(picture, getPicture(previous, lumaTotal, chromaTotal), u_previous_weight);
    }
    return picture;
}

// Without the signal, mixed with the frame before (GigaScreen)
vec3 cleanPicture(vec2 uv)
{
    vec3 picture = textureLod(u_frame, uv, 0.0).rgb;
    if (u_previous_weight > 0.0)
    {
        picture = mix(picture, textureLod(u_previous_frame, uv, 0.0).rgb, u_previous_weight);
    }
    return picture;
}

void main()
{
    float x     = gl_FragCoord.x / u_texels_per_pixel;
    vec2  uv    = vec2(x, gl_FragCoord.y) / u_frame_size;
    vec3  final = mix(cleanPicture(uv), compositePicture(x, floor(gl_FragCoord.y)), compositeStrength);

    frag_color = vec4(final, 1.0);
}
