// The screen effect pass's knobs as its shaders take them
// (screen_effect_params.h).

#include "screen_effect_params.h"

bool screen_effect_params_at_rest(const ScreenEffectParams* params)
{
    return params->zoom <= 1.0f && params->desaturate <= 0.0f && params->flash <= 0.0f && params->bars <= 0.0f;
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
}
