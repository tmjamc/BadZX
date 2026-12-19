#version 330 core

in  vec2 TEX0;

out vec4 frag_color;

uniform vec2 output_size;
uniform vec2 texture_size;
uniform vec2 input_size;
uniform sampler2D u_texture;

#define scanlineStrength  0.35  // 0.0 = off, 1.0 = fully black gaps between lines
#define scanlineSharpness 1.5   // higher = thinner bright line, wider dark gap
#define scanlineBoost     1.15  // brightness compensation for the darkening

void main()
{
    vec4 final = texture(u_texture, TEX0);

    // Scanlines
    float line = TEX0.y * texture_size.y;
    float scan = 0.5 + 0.5 * cos(6.2831853 * fract(line - 0.5));
    scan = pow(scan, scanlineSharpness);
    float mask = mix(1.0 - scanlineStrength, 1.0, scan) * scanlineBoost;
    float lineFade = clamp(output_size.y / input_size.y - 1.0, 0.0, 1.0);
    final.rgb *= mix(1.0, mask, lineFade);

    frag_color = final;
}