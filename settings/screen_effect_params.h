#pragma once

// The knobs of the screen effect pass (vk_screen_effect.h on Vulkan,
// gl_screen_effect.h on OpenGL ES): what a frontend sets each frame to play an
// effect on the game picture. All at rest (the defaults): no pass at all.
// A new effect adds a knob here and to both shaders.

#include <cstdint>

#include "video_capture.h"   // the GPU screenshots the pass makes

struct ScreenEffectParams
{
    float zoom        = 1.0f;   // >= 1: the picture zoomed in around its center
    float desaturate  = 0.0f;   // 0..1: 1 = grey
    float flash       = 0.0f;   // 0..1: how much of flash_* covers the picture
    float flash_red   = 1.0f;
    float flash_green = 1.0f;
    float flash_blue  = 1.0f;
    float bars        = 0.0f;   // 0..0.5: black bars from the top and the bottom, each this much of the height
    // An analog signal (a link console beaming to another device, and back):
    float noise       = 0.0f;   // 0..1: white noise over the picture, which still shows under it
    float roll        = 0.0f;   // the picture rolled up by this many heights (an analog TV's vertical roll); whole numbers = still
    float seed        = 0.0f;   // the noise's pattern: change it every frame so the noise moves
    float tracking_y      = 0.0f;   // 0..1: the center of a VHS tracking bar, from the top
    float tracking_height = 0.0f;   // 0..1 of the picture's height; 0 = no bar
    float tracking_fill   = 0.0f;   // 0..1: how much of the bar has filled up, from the left
};

// The knobs as both passes' shaders take them (shaders/screen_effect.frag).
struct ScreenEffectShaderValues
{
    float knobs[4];         // zoom (under 1 counts as 1), desaturate, flash, bars
    float flash_color[4];   // the flash's red, green, blue, and 1
    float signal[4];        // noise, roll (its fraction), seed (wrapped to 0..256), 0
    float tracking[4];      // tracking_y, tracking_height, tracking_fill, 0
};

// True when the knobs change nothing (the pass can be skipped).
bool screen_effect_params_at_rest(const ScreenEffectParams* params);

// The knobs as both passes' shaders take them. `capture`: the knobs at rest
// instead (a capture shows the picture itself).
void screen_effect_params_shader_values(const ScreenEffectParams* params, bool capture,
                                        ScreenEffectShaderValues* values);
