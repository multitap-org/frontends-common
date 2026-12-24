#version 450
// What goes before shaders/vhs.frag on Vulkan: its inputs, as
// vk_screen_effect.cpp's VhsPush.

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

// The body's names (it is written in GLSL ES 1.00's words).
#define texture2D texture
#define gl_FragColor out_color
#define u_source_rect u.source_rect
#define u_grid u.grid
#define u_tape u.tape
#define u_beam u.beam
#define u_fault u.fault
#define u_tear u.tear
#define u_strip_y u.strip_y
#define u_strip_height u.strip_height
