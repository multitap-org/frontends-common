#version 450
// screen_effect.h's pass: the picture with the effect's knobs (all at rest:
// the picture as it is). Keep in step with gl_screen_effect.cpp's copy.

layout(push_constant) uniform Knobs
{
    vec4 source_rect;   // the picture in the source: x, y, width, height (texture coordinates)
    vec4 knobs;         // zoom (>= 1), desaturate (0..1), flash (0..1), bars (0..0.5 of the height)
    vec4 flash_color;   // rgb
    vec4 signal;        // noise (0..1), roll (0..1 of the height), seed (0..256)
    vec4 tracking;      // the tracking bar: center y, height (0 = none), fill (0..1 of the width)
} u;

layout(set = 0, binding = 0) uniform sampler2D u_source;

layout(location = 0) in vec2 v_coord;
layout(location = 0) out vec4 out_color;

// 0..1 from a cell and the seed (no sin(): it loses everything on GLES's mediump).
// The seed is a third coordinate, never added to the cell: added, each frame
// is the last one slid a cell along the diagonal, not new noise.
float hash(vec2 cell, float seed)
{
    vec3 p = fract(vec3(cell, seed) * 0.1031);
    p += dot(p, p.zyx + 31.32);
    return fract((p.x + p.y) * p.z);
}

void main()
{
    // Zoom around the picture's center (never out: it would sample outside it).
    vec2 coord = (v_coord - 0.5) / u.knobs.x + 0.5;
    // The vertical roll: the picture slides up and wraps, a black blanking band between the copies.
    coord.y = fract(coord.y + u.signal.y);
    bool blank = u.signal.y > 0.0 && coord.y > 0.96;
    // The tracking bar: its lines slip sideways, more at its middle.
    float bar = 0.0;
    if (u.tracking.y > 0.0)
    {
        float off_center = abs(v_coord.y - u.tracking.x) / (0.5 * u.tracking.y);
        if (off_center < 1.0)
        {
            bar = 1.0 - off_center * off_center;
            coord.x += (hash(vec2(floor(v_coord.y * 240.0), 0.0), u.signal.z) - 0.5) * 0.05 * bar;
        }
    }
    coord = clamp(coord, 0.0, 1.0);
    vec3 color = texture(u_source, u.source_rect.xy + coord * u.source_rect.zw).rgb;
    float luma = dot(color, vec3(0.299, 0.587, 0.114));
    color = mix(color, vec3(luma), u.knobs.y);
    color = mix(color, u.flash_color.rgb, u.knobs.z);
    // White noise over it (the picture still shows), heavier in the bar.
    float noise = clamp(u.signal.x + 0.6 * bar, 0.0, 1.0);
    if (noise > 0.0)
    {
        color = mix(color, vec3(hash(floor(gl_FragCoord.xy * 0.5), u.signal.z)), noise);
    }
    // The bar fills up from the left.
    if (bar > 0.0 && v_coord.x < u.tracking.z)
    {
        color = mix(color, vec3(1.0), 0.3 * bar);
    }
    // Bars closing from the top and the bottom (a shutter).
    float edge = min(v_coord.y, 1.0 - v_coord.y);
    if (edge < u.knobs.w || blank)
    {
        color = vec3(0.0);
    }
    out_color = vec4(color, 1.0);
}
