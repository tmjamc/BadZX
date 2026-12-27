#version 330 core

in  vec2 tex_coord;

out vec4 frag_color;

uniform vec2 u_viewport_size;     // size of the viewport, in screen pixels
uniform vec2 u_frame_size;        // size of the frame texture, in Spectrum pixels
uniform sampler2D u_frame;        // the frame of the Spectrum
uniform bool u_scanlines;         // draw the dark gaps between the lines

#define sharpness 0.3

#define scanlineStrength  0.35  // 0.0 = off, 1.0 = fully black gaps between lines
#define scanlineSharpness 1.5   // higher = thinner bright line, wider dark gap
#define scanlineBoost     1.15  // brightness compensation for the darkening

vec2 f(vec2 x, float n)
{
    float c = 2.0 / (1.0-sharpness) - 1.0;
    return pow(x,vec2(c)) / pow(n,c-1.0);
}

void main()
{
    vec2 SStep = tex_coord * u_frame_size + 0.5;
    vec2 SStepInt = floor(SStep);
    vec2 SStepFra = SStep - SStepInt;

    vec2 f0 = f(SStepFra,0.5);
    vec2 f2 = 1-f(1-SStepFra,0.5);

    SStep = ((mix(f0,f2,greaterThanEqual(SStepFra,vec2(0.5)))) + SStepInt - 0.5) / u_frame_size;

    vec4 final = texture(u_frame, SStep);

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