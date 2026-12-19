#version 450
// The VHS pass (settings/vhs_params.h): a worn tape or a lost signal on the
// game picture, at its own resolution. Keep in step with
// gl_screen_effect.cpp's copy.

layout(push_constant) uniform Vhs
{
    vec4 source_rect;   // the picture in the source: x, y, width, height (texture coordinates)
    vec4 grid;          // columns, lines, seed (0..256), level (0..1)
    vec4 tape;          // noise, smear, jitter, dropouts
    vec4 beam;          // the bright band: y, white, its dark trail; the color bars' opacity
    vec4 fault;         // y, half its height (0 = none), push (of the width), 1 = its hue turns
    vec4 tear;          // two y, opacity, half their height
    vec4 strip_y;       // the color bars' strips: three tops, and their seed
    vec4 strip_height;  // three heights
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

// The picture `dots` to the left of `coord`, as brightness and two colors (B - Y, R - Y).
vec3 picture(vec2 coord, float dots)
{
    vec2 place = vec2(clamp(coord.x - dots / u.grid.x, 0.0, 1.0), coord.y);
    vec3 color = texture(u_source, u.source_rect.xy + place * u.source_rect.zw).rgb;
    float luma = dot(color, vec3(0.299, 0.587, 0.114));
    return vec3(luma, color.b - luma, color.r - luma);
}

// One strip of a TV's color bars over `color`.
vec3 bars(vec3 color, float y, float top, float height, float strip)
{
    if (y < top || y >= top + height)
    {
        return color;
    }
    float x = v_coord.x;
    if (height < 1.0)
    {
        // A torn strip starts anywhere, and shakes.
        x = fract(x + hash(vec2(strip, 1.0), u.strip_y.w) + (hash(vec2(strip, 2.0), u.grid.z) - 0.5) * 0.016);
    }
    float bar = min(floor(x * 7.0), 6.0);
    vec3 shown = vec3(mod(floor(bar * 0.5), 2.0) < 0.5 ? 0.75 : 0.0, bar < 3.5 ? 0.75 : 0.0, mod(bar, 2.0) < 0.5 ? 0.75 : 0.0);
    return mix(color, shown, u.beam.w);
}

void main()
{
    vec2 cell = floor(v_coord * u.grid.xy);
    float y = (cell.y + 0.5) / u.grid.y;
    float seed = u.grid.z;

    // Each line's place: a little jitter, the slipped part, the bottom ones bent.
    float near = u.fault.y > 0.0 ? clamp(1.0 - abs(y - u.fault.x) / u.fault.y, 0.0, 1.0) : 0.0;
    float foot = max(0.0, y - 0.953) * 192.0;
    float move = u.tape.z * ((hash(vec2(cell.y, 3.0), seed) - 0.5) * 0.006 + foot * (0.0086 + 0.0059 * hash(vec2(cell.y, 5.0), seed))) +
                 near * near * u.fault.z;
    vec2 coord = vec2(v_coord.x - move, v_coord.y);

    // The color runs to the right of its edges and the brightness is a little
    // soft: what each dot keeps of the ones at its left.
    vec3 here = picture(coord, 0.0);
    float soft = here.x * 0.62 + picture(coord, 1.0).x * 0.24 + picture(coord, 2.0).x * 0.14;
    float luma = mix(soft, here.x, 0.35);
    vec2 tint = here.yz;
    float weight = 1.0;
    float total = 1.0;
    for (int i = 1; i < 8; i++)
    {
        weight *= 0.7;
        tint += picture(coord, float(i) * 3.0 * u.tape.y).yz * weight;
        total += weight;
    }
    tint *= (1.0 + 0.25 * u.tape.y) / total;
    if (near > 0.3 && u.fault.w > 0.5)
    {
        tint = vec2(-tint.y, tint.x);
    }
    vec3 color = vec3(luma + tint.y, luma - 0.194 * tint.x - 0.509 * tint.y, luma + tint.x);
    vec3 plain = vec3(here.x + here.z, here.x - 0.194 * here.y - 0.509 * here.z, here.x + here.y);
    color = clamp(mix(plain, color, u.grid.w), 0.0, 1.0);

    // The signal drops.
    if (u.beam.w > 0.0)
    {
        color = bars(color, y, u.strip_y.x, u.strip_height.x, 0.0);
        color = bars(color, y, u.strip_y.y, u.strip_height.y, 1.0);
        color = bars(color, y, u.strip_y.z, u.strip_height.z, 2.0);
    }

    // Noise (the picture still shows), heavier on the torn lines.
    float noise = u.tape.x;
    if (min(abs(y - u.tear.x), abs(y - u.tear.y)) < u.tear.w)
    {
        noise = max(noise, u.tear.z);
    }
    color = mix(color, vec3(hash(cell, seed)), noise);

    // The bright band and the dark trail above it (in 1/192 of the height).
    float behind = (u.beam.x - y) * 192.0;
    if (behind > 12.0 && behind < 90.0)
    {
        color *= 1.0 - u.beam.z * (90.0 - behind) / 78.0;
    }
    if (behind > 0.0 && behind < 16.0)
    {
        color = mix(color, vec3(1.0), u.beam.y * min(1.0, min(behind / 3.0, (16.0 - behind) / 5.0)));
    }

    // Dropouts: a white scratch with a tail, more of them where the tape slips.
    if (hash(vec2(cell.y, 7.0), seed) < u.tape.w * (near > 0.0 ? 0.09 : 0.008))
    {
        float start = hash(vec2(cell.y, 11.0), seed);
        float along = (v_coord.x - start) / (0.02 + 0.16 * hash(vec2(cell.y, 13.0), seed));
        if (along >= 0.0 && along < 1.0)
        {
            color = mix(color, vec3(1.0), (1.0 - along) * 0.85 * u.grid.w);
        }
    }
    out_color = vec4(color, 1.0);
}
