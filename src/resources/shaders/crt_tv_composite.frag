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

// ---- Composite video color artifacts ----
// The picture is encoded the way a composite signal is (luma + chroma on a
// subcarrier), then decoded again with simple filters. Sharp luma edges leak
// into chroma (colored fringes, dither turning into solid colors) and chroma
// leaks into luma (dot crawl pattern). Flat areas pass through unchanged.
#define artifactStrength        0.3         // 0.0 = off, 1.0 = full composite decode
#define artifactPixelsPerCycle  1.6         // source pixels per subcarrier cycle
                                            //   4.0  ~ 14.3 MHz pixel clock (CGA 640, Apple II 560)
                                            //   2.0  ~ 7.16 MHz pixel clock (CGA 320, Apple II 280)
                                            //   ~1.6 ~ ZX Spectrum (7 MHz pixel clock, 4.43 MHz PAL)
#define artifactPhaseOffset     0.0         // radians, rotates the artifact hues
#define artifactLinePhase       TAU / 14.0  // radians added per scanline (PI = NTSC 180 deg/line)
#define artifactSaturation      0.4         // chroma gain
#define artifactLumaWidth       1.0         // luma filter half-width, in subcarrier cycles
#define artifactChromaWidth     2.0         // chroma filter half-width, in cycles (2.0 = more color bleed)
                                            //   keep both widths whole numbers so the carrier is
                                            //   cancelled exactly and flat areas stay clean
#define artifactSubsamples      3           // signal samples per source pixel (quality vs. speed)

const float TAU = 6.2831853;

const mat3 RGB2YIQ = mat3(0.299,  0.596,  0.211,
                          0.587, -0.274, -0.523,
                          0.114, -0.322,  0.312);

const mat3 YIQ2RGB = mat3(1.0,    1.0,    1.0,
                          0.956, -0.272, -1.106,
                          0.621, -0.647,  1.703);

// Filter half-width in source pixels; the loop covers every pixel that can contribute
const int ARTIFACT_TAPS = int(ceil(max(artifactLumaWidth, artifactChromaWidth) * artifactPixelsPerCycle));

vec3 compositeArtifacts(vec2 uv)
{
    float x       = uv.x * u_frame_size.x;
    float lineIdx = floor(uv.y * u_frame_size.y);
    float base    = floor(x);
    float phase0  = lineIdx * artifactLinePhase + artifactPhaseOffset;

    float hLuma   = artifactLumaWidth   * artifactPixelsPerCycle;
    float hChroma = artifactChromaWidth * artifactPixelsPerCycle;

    float yAcc = 0.0;
    float yW   = 0.0;
    vec2  cAcc = vec2(0.0);
    float cW   = 0.0;

    for (int k = -ARTIFACT_TAPS; k <= ARTIFACT_TAPS; k++)
    {
        float n  = base + float(k);                // source pixel index
        float nc = clamp(n, 0.0, u_frame_size.x - 1.0);
        vec3 rgb = texture(u_frame, vec2((nc + 0.5) / u_frame_size.x, uv.y)).rgb;
        vec3 yiq = RGB2YIQ * rgb;

        // The pixel is a constant color, but the subcarrier keeps running inside it
        for (int j = 0; j < artifactSubsamples; j++)
        {
            float t = n + (float(j) + 0.5) / float(artifactSubsamples);
            float d = abs(t - x);

            // Triangle windows, one for the luma path and one for the chroma path
            float wl = max(0.0, 1.0 - d / hLuma);
            float wc = max(0.0, 1.0 - d / hChroma);

            // Encode: luma + chroma modulated on the subcarrier
            float ph = TAU * t / artifactPixelsPerCycle + phase0;
            vec2  cs = vec2(cos(ph), sin(ph));
            float s  = yiq.x + artifactSaturation * dot(yiq.yz, cs);

            // Decode: low-pass for luma, synchronous demodulation + low-pass for chroma
            yAcc += s * wl;
            yW   += wl;
            cAcc += s * cs * wc;
            cW   += wc;
        }
    }

    float Y  = yAcc / max(yW, 1e-4);
    vec2  IQ = 2.0 * cAcc / max(cW, 1e-4);

    return YIQ2RGB * vec3(Y, IQ);
}

void main()
{
    vec4 final = texture(u_frame, tex_coord);

    // Composite color artifacts
    final.rgb = mix(final.rgb, clamp(compositeArtifacts(tex_coord), 0.0, 1.0), artifactStrength);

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
