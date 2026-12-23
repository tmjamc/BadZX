#version 330 core

in  vec2 tex_coord;

out vec4 frag_color;

uniform vec2 u_frame_size;        // size of the frame texture, in Spectrum pixels
uniform sampler2D u_frame;        // the frame of the Spectrum

void main()
{
    vec2 SStep = tex_coord * u_frame_size + 0.5;
    vec2 SStepInt = floor(SStep);
    vec2 SStepFra = SStep - SStepInt;

    SStep = ((924.*pow(SStepFra,vec2(13)) - 6006.*pow(SStepFra,vec2(12)) + 16380.*pow(SStepFra,vec2(11)) - 24024.*pow(SStepFra,vec2(10)) + 20020.*pow(SStepFra,vec2(9)) - 9009.*pow(SStepFra,vec2(8)) + 1716.*pow(SStepFra,vec2(7))) + SStepInt - 0.5) / u_frame_size;

    frag_color = texture(u_frame, SStep);
}