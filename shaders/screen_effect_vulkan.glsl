#version 450
// What goes before shaders/screen_effect.frag on Vulkan: its inputs, as
// vk_screen_effect.cpp's ScreenEffectPush.

layout(push_constant) uniform Knobs
{
    vec4 source_rect;   // the picture in the source: x, y, width, height (texture coordinates)
    vec4 knobs;         // zoom (>= 1), desaturate (0..1), flash (0..1), bars (0..0.5 of the height)
    vec4 flash_color;   // rgb
} u;

layout(set = 0, binding = 0) uniform sampler2D u_source;

layout(location = 0) in vec2 v_coord;
layout(location = 0) out vec4 out_color;

// The body's names (it is written in GLSL ES 1.00's words).
#define texture2D texture
#define gl_FragColor out_color
#define u_source_rect u.source_rect
#define u_knobs u.knobs
#define u_flash_color u.flash_color
