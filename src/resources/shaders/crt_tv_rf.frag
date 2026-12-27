#version 330 core

in  vec2 tex_coord;

out vec4 frag_color;

uniform vec2 u_viewport_size;     // size of the viewport, in screen pixels
uniform vec2 u_frame_size;        // size of the frame texture, in Spectrum pixels
uniform sampler2D u_frame;        // the frame of the Spectrum
uniform bool u_scanlines;         // draw the dark gaps between the lines
uniform float u_time;            // seconds, drives the RF noise animation

#define sharpness         0.3    // of the edge between two lines, as in the RGB monitor: lines of even height at any size

#define scanlineStrength  0.35  // 0.0 = off, 1.0 = fully black gaps between lines
#define scanlineSharpness 1.5   // higher = thinner bright line, wider dark gap
#define scanlineBoost     1.15  // brightness compensation for the darkening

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

#define LUMA_TAPS         2      // taps on each side of the centre
#define CHROMA_TAPS       4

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
        // explicit LOD 0: no derivative / LOD computation per fetch
        acc     += w * textureLod(u_frame, vec2((x + o) / u_frame_size.x, v), 0.0).rgb;
        weights += w;
    }
    return acc / weights;
}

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

// The picture as the TV decodes it from the RF signal, before the noise
vec3 rfPicture(vec2 uv)
{
    float x    = uv.x * u_frame_size.x;
    float line = evenLine(uv.y * u_frame_size.y);
    float v    = line / u_frame_size.y;
    float vUp  = (line - 1.0) / u_frame_size.y;    // the texture repeats its first line above it

    // chroma: narrow band and late. Its wide low-pass also gives the base of the luma peaking.
    vec3 wide    = RGB_TO_YUV * lowPass(x - rfChromaDelay, v,   rfChromaSigma, CHROMA_TAPS);
    vec2 uvAbove = (RGB_TO_YUV * lowPass(x - rfChromaDelay, vUp, rfChromaSigma, CHROMA_TAPS)).yz;
    vec2 chroma  = mix(wide.yz, uvAbove, rfPalAverage) * rfSaturation;   // the PAL delay line averages two lines

    // luma: soft, sharpened again by the TV, plus the ghost (only its edges: the AGC keeps the flat areas)
    float y      = (RGB_TO_YUV * lowPass(x, v, rfLumaSigma, LUMA_TAPS)).x;
    float yGhost = (RGB_TO_YUV * lowPass(x - rfGhostDelay, v, rfLumaSigma, LUMA_TAPS)).x;
    y += rfPeaking * (y - wide.x) + rfGhostLevel * (yGhost - y);

    return YUV_TO_RGB * vec3(y, chroma);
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
    vec4 final = vec4(rfPicture(tex_coord.xy), 1.0);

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
