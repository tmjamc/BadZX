#version 330 core

in  vec2 TEX0;

out vec4 frag_color;

uniform vec2 texture_size;
uniform sampler2D u_texture;

#define SourceSize vec4(texture_size, 1.0 / texture_size)

void main()
{
    vec2 SStep = TEX0 * SourceSize.xy + 0.5;
    vec2 SStepInt = floor(SStep);
    vec2 SStepFra = SStep - SStepInt;

    SStep = ((924.*pow(SStepFra,vec2(13)) - 6006.*pow(SStepFra,vec2(12)) + 16380.*pow(SStepFra,vec2(11)) - 24024.*pow(SStepFra,vec2(10)) + 20020.*pow(SStepFra,vec2(9)) - 9009.*pow(SStepFra,vec2(8)) + 1716.*pow(SStepFra,vec2(7))) + SStepInt - 0.5) * SourceSize.zw;

    frag_color = texture(u_texture, SStep);
}