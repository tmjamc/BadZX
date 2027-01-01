#version 330 core

in  vec2 tex_coord;

out vec4 frag_color;

uniform vec2 u_viewport_size;     // size of the viewport, in screen pixels
uniform vec2 u_frame_size;        // size of the frame texture, in Spectrum pixels
uniform sampler2D u_frame;        // the picture decoded by crt_tv_rf_signal.frag, with the lines of the Spectrum
uniform bool u_scanlines;         // draw the dark gaps between the lines
uniform float u_time;            // seconds, drives the RF noise animation

#define sharpness         0.3    // of the edge between two lines, as in the RGB monitor: lines of even height at any size

#define scanlineStrength  0.35  // 0.0 = off, 1.0 = fully black gaps between lines
#define scanlineSharpness 1.5   // higher = thinner bright line, wider dark gap
#define scanlineBoost     1.15  // brightness compensation for the darkening

// ---------------------------------------------------------------------------
// RF noise (weak / badly tuned antenna signal)
// ---------------------------------------------------------------------------
#define rfNoiseAmount     0.3    // master level, 0.0 = off
#define rfFps             50.0   // noise refresh rate (50 = PAL fields, 60 = NTSC)

#define rfSnowLuma        0.10   // brightness snow
#define rfSnowChroma      0.04   // coloured snow
#define rfSnowGrain       1.0    // luma speck width, in source pixels   (was 1.5)
#define rfSnowChromaGrain 2.0    // chroma speck width, in source pixels (was 6.0)
#define rfSnowRows        2.0    // noise rows per source line, 2.0 = half-height specks (was 1.0)

// The position to sample (in source lines), which only blends two lines close to the edge between them
float evenLine(float y)
{
    float c    = 2.0 / (1.0 - sharpness) - 1.0;
    float edge = y + 0.5;
    float base = floor(edge);
    float d    = edge - base;
    float near = d < 0.5 ? d : 1.0 - d;
    float s    = pow(near, c) / pow(0.5, c - 1.0);
    return base + (d < 0.5 ? s : 1.0 - s) - 0.5;
}

// ---------------------------------------------------------------------------
// RF noise
// ---------------------------------------------------------------------------
// PCG integer hash: exact on the GPU, no precision loss as the frame counter grows
uint pcg(uint v)
{
    uint st = v * 747796405u + 2891336453u;
    uint w  = ((st >> ((st >> 28u) + 4u)) ^ st) * 277803737u;
    return (w >> 22u) ^ w;
}

// one hash -> two independent values in -1..1 (low / high 16 bits)
vec2 lattice(uint i, uint seed)
{
    uint h = pcg(i + seed);
    return vec2(float(h & 0xffffu), float(h >> 16u)) * (2.0 / 65535.0) - 1.0;
}

// returns an RGB offset to add to the picture
vec3 rfNoise(vec2 tc)
{
    vec2 px   = tc * u_frame_size;                              // source pixel coordinates
    uint row  = uint(floor(px.y * rfSnowRows));
    uint fr   = uint(max(u_time * rfFps, 0.0));
    uint seed = pcg(row * 0x9e3779b1u + fr * 0x85ebca6bu);      // one seed per noise row per frame

    // luma snow: value noise along x. The second hash half drives the dash noise.
    float xl = px.x * (1.0 / rfSnowGrain);
    float fl = fract(xl);  fl = fl * fl * (3.0 - 2.0 * fl);
    uint  il = uint(floor(xl));
    vec2  la = lattice(il,      seed);
    vec2  lb = lattice(il + 1u, seed);
    vec2  nl = mix(la, lb, fl);                                  // x = snow, y = dash noise

    // chroma snow: wider specks, independent I / Q from one hash
    float xc = px.x * (1.0 / rfSnowChromaGrain);
    float fc = fract(xc);  fc = fc * fc * (3.0 - 2.0 * fc);
    uint  ic = uint(floor(xc));
    vec2  nc = mix(lattice(ic, seed + 0x7f4a7c15u), lattice(ic + 1u, seed + 0x7f4a7c15u), fc) * rfSnowChroma;

    // standard YIQ -> RGB for the chroma noise
    vec3 n = vec3(nl.x * rfSnowLuma)
           + vec3( 0.956 * nc.x + 0.621 * nc.y,
                  -0.272 * nc.x - 0.647 * nc.y,
                  -1.106 * nc.x + 1.703 * nc.y);

    return n;
}


void main()
{
    // Only the lines are blended by evenLine: between two texels of a line the filter of the texture is enough
    float v    = evenLine(tex_coord.y * u_frame_size.y) / u_frame_size.y;
    vec4 final = vec4(textureLod(u_frame, vec2(tex_coord.x, v), 0.0).rgb, 1.0);

    // RF noise: added to the signal before the scanline mask so the gaps darken it too
    final.rgb += rfNoise(tex_coord) * rfNoiseAmount;

    // Scanlines (skipped entirely when the output isn't taller than the input)
    float lineFade = clamp(u_viewport_size.y / u_frame_size.y - 1.0, 0.0, 1.0);
    if (u_scanlines && lineFade > 0.0)
    {
        float line = tex_coord.y * u_frame_size.y;
        float scan = 0.5 + 0.5 * cos(6.2831853 * fract(line - 0.5));
        scan = pow(scan, scanlineSharpness);
        float mask = mix(1.0 - scanlineStrength, 1.0, scan) * scanlineBoost;
        final.rgb *= mix(1.0, mask, lineFade);
    }

    frag_color = final;
}
