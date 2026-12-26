#version 330 core

in vec2       frag_coord;                     // Interpolated pixel-space position from vertex shader

out vec4      frag_color;

uniform vec2  u_rect_pos;                     // Top-left position of rectangle (x, y) in pixels
uniform vec2  u_rect_size;                    // Width and height of rectangle in pixels
uniform float u_corner_radius;                // Corner radius in pixels
uniform float u_title_bar_height;
uniform float u_border_width;
uniform vec4  u_background_rgba;              // Rectangle color (RGBA)
uniform vec4  u_title_bar_background_rgba;
uniform vec4  u_border_rgba;
uniform vec4  u_shadow_rgba;                  // Drop shadow color (RGBA)
uniform float u_scale;                        // Pixels of each unit of the UI, only for the shadow: the rest is already in pixels

vec2          shadow_offset = vec2(3.0, 3.0); // Offset in pixels at 100 % (+x right, +y down)
float         shadow_blur = 25.0;             // Blur radius in pixels at 100 % (CSS box-shadow style)
float         shadow_spread = 0.0;            // Grow (+) or shrink (-) the shadow shape in pixels

float rounded_box_sdf(vec2 p, vec2 b, float r)
{
    vec2 q = abs(p) - b + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

void main()
{
    vec2 center = u_rect_pos + u_rect_size * 0.5;
    vec2 p = frag_coord - center;
    vec2 half_size = u_rect_size * 0.5;

    float radius = min(u_corner_radius, min(half_size.x, half_size.y));

    float dist = rounded_box_sdf(p, half_size, radius);
    float alpha = 1.0 - smoothstep(0.0, 1.0, dist);

    // Drop shadow: the same rounded box, shifted/grown, with a soft falloff.
    // Masked by (1 - alpha) so it is only visible outside the rectangle and
    // never bleeds through a translucent fill.
    float shadow_alpha = 0.0;
    if (u_shadow_rgba.a > 0.0)
    {
        vec2 sh_half = max(half_size + shadow_spread, 0.0);
        float sh_radius = clamp(radius + shadow_spread, 0.0, min(sh_half.x, sh_half.y));
        float sh_dist = rounded_box_sdf(p - shadow_offset * u_scale, sh_half, sh_radius);

        float blur = max(shadow_blur * u_scale, 0.5); // avoid a degenerate smoothstep
        shadow_alpha = (1.0 - smoothstep(-blur, blur, sh_dist)) * u_shadow_rgba.a;
        shadow_alpha *= 1.0 - alpha;
    }

    if (alpha <= 0.0 && shadow_alpha <= 0.0)
    {
        discard;
    }

    // Fill: title bar color at the top, body color elsewhere
    vec4 fill = (u_title_bar_height > 0.0 && frag_coord.y - u_rect_pos.y < u_title_bar_height) ? u_title_bar_background_rgba : u_background_rgba;

    // Border: band of u_border_width pixels just inside the rect edge,
    // anti-aliased on its inner side. Follows the rounded corners.
    float border_mask = 0.0;
    if (u_border_width > 0.0)
    {
        border_mask = smoothstep(-u_border_width - 0.5, -u_border_width + 0.5, dist);
    }

    float b = border_mask * u_border_rgba.a;

    // Composite the border over the fill ("over" operator)
    float out_alpha = b + fill.a * (1.0 - b);
    vec3 out_rgb = (u_border_rgba.rgb * b + fill.rgb * fill.a * (1.0 - b)) / max(out_alpha, 1e-5);

    // Composite the rectangle over the shadow
    float rect_alpha = out_alpha * alpha;
    float final_alpha = rect_alpha + shadow_alpha * (1.0 - rect_alpha);
    vec3 final_rgb = (out_rgb * rect_alpha + u_shadow_rgba.rgb * shadow_alpha * (1.0 - rect_alpha)) / max(final_alpha, 1e-5);

    frag_color = vec4(final_rgb, final_alpha);
}
