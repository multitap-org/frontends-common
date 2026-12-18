// The picture settings every frontend shares (picture_settings.h).

#include "picture_settings.h"

#include <cmath>
#include <cstring>

// Color profiles: a screen's colors as numbers for pass 0. Same order as
// PICTURE_COLOR_PROFILE_KEYS. The handheld ones are hunterk / Pokefan531's
// color shaders in RetroArch's slang-shaders (handheld/shaders/color/<name>.slang,
// public domain; their sRGB profile, "full white" where there's a choice):
// to linear with gamma_in, the matrix times the luminance, back with
// gamma_out. NTSC: NTSC 1953 primaries (illuminant C) to XYZ to sRGB, the
// standard matrices multiplied here, back with the sRGB curve at 2.4 (as
// RetroArch's ntsc-colors). Checked against those shaders with
// librashader-cli: at most 1/255 apart.
struct ColorProfile
{
    float gamma_in;
    float gamma_out;
    bool  srgb_curve;
    float luminance;
    float matrix[3][3];   // [output channel][input channel], R G B
};

static const ColorProfile COLOR_PROFILES[] = {
    {1.0f, 1.0f, false, 1.0f, {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}}},   // NONE: unchanged
    {2.2f, 2.2f, false, 0.91f, {{0.905f, 0.195f, -0.1f}, {0.1f, 0.65f, 0.25f}, {0.1575f, 0.1425f, 0.7f}}},   // gba-color
    {2.2f, 2.2f, false, 0.935f, {{0.96f, 0.11f, -0.07f}, {0.0325f, 0.89f, 0.0775f}, {0.001f, -0.03f, 1.029f}}},   // sp101-color
    {2.2f, 2.2f, false, 1.0f, {{0.865f, 0.1225f, 0.0125f}, {0.0575f, 0.925f, 0.0125f}, {0.0575f, 0.1225f, 0.82f}}},   // NSO-gba-color
    {2.2f, 2.2f, false, 0.91f, {{0.905f, 0.195f, -0.1f}, {0.1f, 0.65f, 0.25f}, {0.1575f, 0.1425f, 0.7f}}},   // gbc-color
    {1.0f, 1.0f, false, 1.0f, {{13.0f / 16.0f, 2.0f / 16.0f, 1.0f / 16.0f}, {0.0f, 12.0f / 16.0f, 4.0f / 16.0f}, {3.0f / 16.0f, 2.0f / 16.0f, 11.0f / 16.0f}}},   // gbc-gambatte-color
    {2.2f, 2.2f, false, 0.9f, {{0.8025f, 0.31f, -0.1125f}, {0.1f, 0.6875f, 0.2125f}, {0.1225f, 0.1125f, 0.765f}}},   // gbMicro-color
    {2.2f, 2.2f, false, 0.905f, {{0.835f, 0.27f, -0.105f}, {0.1f, 0.6375f, 0.2625f}, {0.105f, 0.175f, 0.72f}}},   // nds-color
    {2.2f, 2.2f, false, 0.935f, {{0.93f, 0.14f, -0.07f}, {0.025f, 0.9f, 0.075f}, {0.008f, -0.03f, 1.022f}}},   // dslite-color
    {2.2f, 2.2f, false, 0.87f, {{0.965f, 0.185f, -0.15f}, {0.0425f, 0.79f, 0.1675f}, {0.0175f, 0.01f, 0.9725f}}},   // psp-color
    {2.2f, 2.2f, false, 1.0f, {{1.54f, -0.48f, -0.06f}, {-0.045f, 1.0625f, -0.0175f}, {-0.0225f, -0.075f, 1.1025f}}},   // SwitchOLED-color
    {2.2f, 2.2f, false, 1.0f, {{0.525f, 0.13f, -0.07f}, {0.0525f, 0.545f, 0.1975f}, {0.09f, 0.15f, 0.76f}}},   // palm-color
    {2.45f, 1.45f, false, 1.0f, {{0.73f, 0.27f, 0.0f}, {0.0825f, 0.6775f, 0.24f}, {0.0825f, 0.24f, 0.6775f}}},   // vba-color
    {2.2f, 2.4f, true, 1.0f, {{1.5071f, -0.3724f, -0.0832f}, {-0.0275f, 0.935f, 0.067f}, {-0.0272f, -0.0401f, 1.1679f}}},   // ntsc-colors
};
static_assert(sizeof(COLOR_PROFILES) / sizeof(COLOR_PROFILES[0]) == PICTURE_COLOR_PROFILE_COUNT, "one profile per key");

uint32_t picture_key_index(const char* const* keys, uint32_t count, const char* key, uint32_t fallback)
{
    if (key == nullptr)
    {
        return fallback;
    }
    for (uint32_t i = 0; i < count; i++)
    {
        if (std::strcmp(keys[i], key) == 0)
        {
            return i;
        }
    }
    return fallback;
}

ViewportScaling picture_scaling(uint32_t index)
{
    static const ViewportScaling SCALINGS[PICTURE_SCALING_COUNT] = {ViewportScaling::full, ViewportScaling::integer_under,
                                                                    ViewportScaling::integer_over, ViewportScaling::automatic};
    return SCALINGS[index < PICTURE_SCALING_COUNT ? index : PICTURE_SCALING_DEFAULT];
}

ViewportFilter picture_filter(uint32_t index)
{
    static const ViewportFilter FILTERS[PICTURE_FILTER_COUNT] = {ViewportFilter::nearest, ViewportFilter::bilinear,
                                                                 ViewportFilter::sharp_bilinear};
    return FILTERS[index < PICTURE_FILTER_COUNT ? index : PICTURE_FILTER_DEFAULT];
}

double picture_max_offscreen_step(double percent, int32_t steps)
{
    // On the steps (a value from a file may be between two), then moved.
    double value = std::round(percent / PICTURE_MAX_OFFSCREEN_STEP) * PICTURE_MAX_OFFSCREEN_STEP;
    value += static_cast<double>(steps) * PICTURE_MAX_OFFSCREEN_STEP;
    if (!(value >= PICTURE_MAX_OFFSCREEN_MIN))   // (NaN too)
    {
        return PICTURE_MAX_OFFSCREEN_MIN;
    }
    return value > PICTURE_MAX_OFFSCREEN_MAX ? PICTURE_MAX_OFFSCREEN_MAX : value;
}

void picture_color_profile_params(uint32_t profile, float strength, float values[PICTURE_PROFILE_PARAM_COUNT])
{
    const ColorProfile* chosen = &COLOR_PROFILES[profile < PICTURE_COLOR_PROFILE_COUNT ? profile : PICTURE_COLOR_PROFILE_NONE];
    values[0] = chosen->gamma_in;
    values[1] = chosen->gamma_out;
    values[2] = chosen->srgb_curve ? 1.0f : 0.0f;
    values[3] = strength;
    for (uint32_t row = 0; row < 3; row++)
    {
        for (uint32_t column = 0; column < 3; column++)
        {
            values[4 + row * 3 + column] = chosen->matrix[row][column] * chosen->luminance;
        }
    }
}

const char* picture_pass0_preset(bool gl)
{
    return gl ? "pass0.glpreset" : "pass0.slangp";
}

const char* picture_scale_preset(ViewportFilter filter, bool gl)
{
    switch (filter)
    {
    case ViewportFilter::nearest:
        return gl ? "scale-nearest.glpreset" : "scale-nearest.slangp";
    case ViewportFilter::bilinear:
        return gl ? "scale-bilinear.glpreset" : "scale-bilinear.slangp";
    case ViewportFilter::sharp_bilinear:
        break;
    }
    return gl ? "scale-sharp-bilinear.glpreset" : "scale-sharp-bilinear.slangp";
}
