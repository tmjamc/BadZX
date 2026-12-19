#version 330 core

in  vec2 TEX0;

out vec4 frag_color;

uniform vec2 output_size;
uniform vec2 texture_size;
uniform vec2 input_size;
uniform sampler2D u_texture;
uniform float u_time;   // seconds, drives the RF noise animation

#define scanlineStrength  0.35  // 0.0 = off, 1.0 = fully black gaps between lines
#define scanlineSharpness 1.5   // higher = thinner bright line, wider dark gap
#define scanlineBoost     1.15  // brightness compensation for the darkening

#define smear 0.75

// ---------------------------------------------------------------------------
// Blur quality / speed
// The luma/chroma smear is a horizontal box filter. The original used 15 taps
// per channel (45 fetches). Here the tap count follows the filter width instead:
// about one tap per source texel it covers, never more than 15.
// ---------------------------------------------------------------------------
#define blurTexelsPerTap 1.0    // 1.0 = fastest (~13-17 fetches), 0.5 = ~same look as the original (~25), 0.25 = ~original density
#define blurMinTaps      3
#define blurMaxTaps      15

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

// YIQ <-> RGB conversion
vec3 rgb2yiq(vec3 c)
{
    return vec3(
        (0.2989*c.x + 0.5959*c.y + 0.2115*c.z),
        (0.5870*c.x - 0.2744*c.y - 0.5229*c.z),
        (0.1140*c.x - 0.3216*c.y + 0.3114*c.z)
    );
}

vec3 yiq2rgb(vec3 c)
{
    return vec3(
        (    1.0*c.x +    1.0*c.y +     1.0*c.z),
        ( 0.956*c.x - 0.2720*c.y - 1.1060*c.z),
        (0.6210*c.x - 0.6474*c.y + 1.7046*c.z)
    );
}

// These are all compile-time constants now (they used to be per-pixel globals)
const float s  = -0.00095;
const float d  = .051 + abs(sin(s/4.0));
const float c0 = max(0.0001, .002*d) * smear;

// ---------------------------------------------------------------------------
// Horizontal box blur. The original 15 taps (Circle() * Scale) all lay on one
// row (the y part was multiplied by 0) and were evenly spaced, so the kernel is
// a box of width BOX_W*d, trailing to the left of the pixel. n taps are placed
// at the centres of n equal slices of that box.
// ---------------------------------------------------------------------------
#define BOX_W  35.545
#define BOX_HI 1.632

vec3 Blur(vec2 uv, float d, int n)
{
    float stp = BOX_W * d / float(n);
    float o   = BOX_HI * d - 0.5 * stp;
    vec3 acc  = vec3(0.0);
    for (int j = 0; j < n; ++j)
    {
        // explicit LOD 0: no derivative / LOD computation per fetch
        acc += textureLod(u_texture, vec2(uv.x + o, uv.y), 0.0).rgb;
        o -= stp;
    }
    return acc / float(n);
}

// taps needed for a box of width BOX_W*dmax (uv units): ~1 per source texel covered
int blurTaps(float dmax)
{
    float texels = BOX_W * dmax * texture_size.x;
    return clamp(int(floor(texels / blurTexelsPerTap + 0.5)), blurMinTaps, blurMaxTaps);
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
    vec2 px   = tc * texture_size;                              // source pixel coordinates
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
    vec2 uv = TEX0.xy;

    // vertical lift near the top of the picture. pow(x, 3.0) written as x*x*x:
    // same result for x >= 0, and pow() of a negative base is undefined in GLSL.
    float t = max(0.0, cos(uv.y*4.0+.3)-.75)*(s+0.5);
    float e = min(.30, t*t*t)*25.0;
    float k = s + e*2.0;

    // number of taps per channel: depends only on uniforms, so it is the same for every pixel
    int nY = blurTaps(2.0  * c0);       // d <= 2*c0 across the screen
    int nI = blurTaps(6.0  * c0);
    int nQ = blurTaps(15.0 * c0);

    float y = rgb2yiq(Blur(uv, c0 + c0*uv.x, nY)).r;

    uv.x += .01*d;
    float i = rgb2yiq(Blur(uv, 6.0*c0, nI)).g;

    uv.x += .005*d;
    float q = rgb2yiq(Blur(uv, 15.0*c0, nQ)).b;

    vec4 final = vec4(yiq2rgb(vec3(y,i,q)) - k*k*k, 1.0);

    // RF noise: added to the signal before the scanline mask so the gaps darken it too
    final.rgb += rfNoise(TEX0) * rfNoiseAmount;

    // Scanlines (skipped entirely when the output isn't taller than the input)
    float lineFade = clamp(output_size.y / input_size.y - 1.0, 0.0, 1.0);
    if (lineFade > 0.0)
    {
        float line = TEX0.y * texture_size.y;
        float scan = 0.5 + 0.5 * cos(6.2831853 * fract(line - 0.5));
        scan = pow(scan, scanlineSharpness);
        float mask = mix(1.0 - scanlineStrength, 1.0, scan) * scanlineBoost;
        final.rgb *= mix(1.0, mask, lineFade);
    }

    frag_color = final;
}
