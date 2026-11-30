#pragma once

// The knobs of the screen effect pass (screen_effect.h on Vulkan,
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
};

// True when the knobs change nothing (the pass can be skipped).
bool screen_effect_params_at_rest(const ScreenEffectParams* params);
