#version 330 core

in  vec2 tex_coord;

out vec4 frag_color;

uniform vec2 u_viewport_size;     // size of the viewport, in screen pixels
uniform vec2 u_frame_size;        // size of the frame texture, in Spectrum pixels
uniform sampler2D u_frame;        // the frame of the Spectrum
uniform bool u_scanlines;         // draw the dark gaps between the lines

#define scanlineStrength  0.35  // 0.0 = off, 1.0 = fully black gaps between lines
#define scanlineSharpness 1.5   // higher = thinner bright line, wider dark gap
#define scanlineBoost     1.15  // brightness compensation for the darkening

// ---- PAL composite signal ----
// The picture is encoded as the composite signal is (luma + chroma on a subcarrier, with V inverted on every other line) and decoded
// again as a TV does. The TV takes the fine patterns of the luma for colour: fringes on the edges, and solid colours made with black
// and white pixels. In flat areas the picture doesn't change.
uniform float u_pixels_per_cycle; // Spectrum pixels per cycle of the subcarrier
uniform float u_line_phase;       // cycles that the subcarrier advances from the start of a line to the start of the next one
uniform float u_frame_phase;      // cycles at the start of the first line of the frame
uniform float u_first_v_sign;     // of V in the first line: 1.0 or -1.0

#define compositeStrength   1.0   // 0.0 = off, 1.0 = the whole decoded picture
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

vec3 compositePicture(vec2 uv)
{
    float x     = uv.x * u_frame_size.x;
    float y     = uv.y * u_frame_size.y - 0.5;
    float base  = floor(x);

    // The two lines to blend, and the one above them for the delay line. Each vec3 has a value of each line.
    vec3 lines  = floor(y) + vec3(-1.0, 0.0, 1.0);
    vec3 rows   = (clamp(lines, 0.0, u_frame_size.y - 1.0) + 0.5) / u_frame_size.y;
    vec3 phases = TAU * fract(lines * u_line_phase + u_frame_phase);
    vec3 sines  = sin(phases);
    vec3 cosines = cos(phases);
    vec3 vSigns = u_first_v_sign * (1.0 - 2.0 * mod(lines, 2.0));

    float hLuma   = lumaWidth   * u_pixels_per_cycle;
    float hChroma = chromaWidth * u_pixels_per_cycle;

    vec3  lumas         = vec3(0.0);
    vec3  sinChromas    = vec3(0.0);
    vec3  cosChromas    = vec3(0.0);
    float lumaWeights   = 0.0;
    float chromaWeights = 0.0;

    for (int k = -TAPS; k <= TAPS; k++)
    {
        float n = base + float(k);
        float u = (clamp(n, 0.0, u_frame_size.x - 1.0) + 0.5) / u_frame_size.x;
        // explicit LOD 0: no derivative / LOD computation per fetch
        mat3 yuv = transpose(RGB_TO_YUV * mat3(textureLod(u_frame, vec2(u, rows.x), 0.0).rgb,
                                               textureLod(u_frame, vec2(u, rows.y), 0.0).rgb,
                                               textureLod(u_frame, vec2(u, rows.z), 0.0).rgb));

        // U sin(p + phase) + V cos(p + phase), as a sine and a cosine of p: p is the same in the three lines
        vec3 v         = yuv[2] * vSigns;
        vec3 sinLevels = yuv[1] * cosines - v * sines;
        vec3 cosLevels = yuv[1] * sines + v * cosines;

        // The pixel has one colour, but the subcarrier keeps running inside it
        for (int j = 0; j < SUBSAMPLES; j++)
        {
            float t = n + (float(j) + 0.5) / float(SUBSAMPLES);
            float d = abs(t - x);
            float p = TAU * t / u_pixels_per_cycle;
            float s = sin(p);
            float c = cos(p);

            vec3 signal = yuv[0] + sinLevels * s + cosLevels * c;

            // Triangle windows: a low-pass for the luma, and for the chroma after multiplying it by the carrier
            float wl = max(0.0, 1.0 - d / hLuma);
            float wc = max(0.0, 1.0 - d / hChroma);

            lumas         += signal * wl;
            lumaWeights   += wl;
            sinChromas    += signal * (s * wc);
            cosChromas    += signal * (c * wc);
            chromaWeights += wc;
        }
    }

    lumas      /= lumaWeights;
    sinChromas *= 2.0 / chromaWeights;
    cosChromas *= 2.0 / chromaWeights;

    vec3 us = sinChromas * cosines + cosChromas * sines;
    vec3 vs = (cosChromas * cosines - sinChromas * sines) * vSigns;

    // The TV averages the chroma of each line with the one of the line above (the PAL delay line)
    float blend   = y - lines.y;
    vec3  weights = vec3(0.5 * (1.0 - blend), 0.5, 0.5 * blend);
    return YUV_TO_RGB * vec3(mix(lumas.y, lumas.z, blend), dot(us, weights), dot(vs, weights));
}

void main()
{
    vec4 final = texture(u_frame, tex_coord);

    final.rgb = mix(final.rgb, clamp(compositePicture(tex_coord), 0.0, 1.0), compositeStrength);

    if (u_scanlines)
    {
        float line = tex_coord.y * u_frame_size.y;
        float scan = 0.5 + 0.5 * cos(6.2831853 * fract(line - 0.5));
        scan = pow(scan, scanlineSharpness);
        float mask = mix(1.0 - scanlineStrength, 1.0, scan) * scanlineBoost;
        float lineFade = clamp(u_viewport_size.y / u_frame_size.y - 1.0, 0.0, 1.0);
        final.rgb *= mix(1.0, mask, lineFade);
    }

    frag_color = final;
}
