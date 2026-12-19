#pragma once

// The knobs of the screen effect pass (vk_screen_effect.h on Vulkan,
// gl_screen_effect.h on OpenGL ES): what a frontend sets each frame to play an
// effect on the game picture. All at rest (the defaults): no pass at all.
// A new effect adds a knob here and to both shaders. A lost signal and a worn
// tape are another pass, under the shader preset: vhs_params.h.

#include <cstdint>

#include "video_capture.h"   // the GPU screenshots the pass makes

// What a pass draws: these effects at the picture's size on screen, or the VHS
// look at the game's resolution (vhs_params.h).
enum class ScreenEffectShader
{
    effects,
    vhs,
};

struct ScreenEffectParams
{
    float zoom        = 1.0f;   // >= 1: the picture zoomed in around its center
    float desaturate  = 0.0f;   // 0..1: 1 = grey
    float flash       = 0.0f;   // 0..1: how much of flash_* covers the picture
    float flash_red   = 1.0f;
    float flash_green = 1.0f;
    float flash_blue  = 1.0f;
    float bars        = 0.0f;   // 0..0.5: black bars from the top and the bottom, each this much of the height
};

// The knobs as both passes' shaders take them (shaders/screen_effect.frag).
struct ScreenEffectShaderValues
{
    float knobs[4];         // zoom (under 1 counts as 1), desaturate, flash, bars
    float flash_color[4];   // the flash's red, green, blue, and 1
};

// True when the knobs change nothing (the pass can be skipped).
bool screen_effect_params_at_rest(const ScreenEffectParams* params);

// The knobs as both passes' shaders take them. `capture`: the knobs at rest
// instead (a capture shows the picture itself).
void screen_effect_params_shader_values(const ScreenEffectParams* params, bool capture,
                                        ScreenEffectShaderValues* values);
