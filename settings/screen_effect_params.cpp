#include "screen_effect_params.h"

#include <cmath>

static float fraction(float value)
{
    return value - std::floor(value);
}

bool screen_effect_params_at_rest(const ScreenEffectParams* params)
{
    return params->zoom <= 1.0f && params->desaturate <= 0.0f && params->flash <= 0.0f && params->bars <= 0.0f
        && params->noise <= 0.0f && fraction(params->roll) == 0.0f && params->tracking_height <= 0.0f;
}

void screen_effect_params_shader_values(const ScreenEffectParams* params, bool capture,
                                        ScreenEffectShaderValues* values)
{
    ScreenEffectParams rest = {};
    const ScreenEffectParams* used = capture ? &rest : params;
    values->knobs[0] = used->zoom < 1.0f ? 1.0f : used->zoom;
    values->knobs[1] = used->desaturate;
    values->knobs[2] = used->flash;
    values->knobs[3] = used->bars;
    values->flash_color[0] = used->flash_red;
    values->flash_color[1] = used->flash_green;
    values->flash_color[2] = used->flash_blue;
    values->flash_color[3] = 1.0f;
    // Small numbers only: GLES's mediump floats lose the noise on big ones.
    values->signal[0] = used->noise;
    values->signal[1] = fraction(used->roll);
    values->signal[2] = 256.0f * fraction(used->seed / 256.0f);
    values->signal[3] = 0.0f;
    values->tracking[0] = used->tracking_y;
    values->tracking[1] = used->tracking_height;
    values->tracking[2] = used->tracking_fill;
    values->tracking[3] = 0.0f;
}
