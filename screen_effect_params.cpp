#include "screen_effect_params.h"

bool screen_effect_params_at_rest(const ScreenEffectParams* params)
{
    return params->zoom <= 1.0f && params->desaturate <= 0.0f && params->flash <= 0.0f && params->bars <= 0.0f;
}

void screen_effect_params_shader_values(const ScreenEffectParams* params, bool capture, float knobs[4],
                                        float flash_color[4])
{
    ScreenEffectParams rest = {};
    const ScreenEffectParams* used = capture ? &rest : params;
    knobs[0] = used->zoom < 1.0f ? 1.0f : used->zoom;
    knobs[1] = used->desaturate;
    knobs[2] = used->flash;
    knobs[3] = used->bars;
    flash_color[0] = used->flash_red;
    flash_color[1] = used->flash_green;
    flash_color[2] = used->flash_blue;
    flash_color[3] = 1.0f;
}
