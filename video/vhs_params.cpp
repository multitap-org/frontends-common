// The VHS pass's knobs as its shaders take them (vhs_params.h).

#include "vhs_params.h"

#include <cmath>

// A TV's picture: about this many dots and lines.
constexpr uint32_t GRID_COLUMNS = 320;
constexpr uint32_t GRID_LINES = 240;

// `size` divided by the whole number that brings it nearest to `wanted`
// (never bigger than it is: 160 stays 160, 960 over 240 is 240).
static float grid_size(uint32_t size, uint32_t wanted)
{
    uint32_t divisor = (size + wanted / 2) / wanted;
    divisor = divisor > 0 ? divisor : 1;
    return static_cast<float>(size) / static_cast<float>(divisor);
}

bool vhs_params_at_rest(const VhsParams* params)
{
    return params->level <= 0.0f;
}

void vhs_params_shader_values(const VhsParams* params, uint32_t width, uint32_t height, VhsShaderValues* values)
{
    *values = VhsShaderValues{};
    float level = params->level;
    float* grid = values->vectors[0];
    grid[0] = grid_size(width, GRID_COLUMNS);
    grid[1] = grid_size(height, GRID_LINES);
    // Small numbers only: GLES's mediump floats lose the noise on big ones.
    grid[2] = params->seed - 256.0f * std::floor(params->seed / 256.0f);
    grid[3] = level;
    float* tape = values->vectors[1];
    tape[0] = params->noise * level;
    tape[1] = params->smear;
    tape[2] = params->jitter * level;
    tape[3] = params->dropouts;
    float* beam = values->vectors[2];
    beam[0] = params->beam_y;
    beam[1] = params->beam_white * level;
    beam[2] = params->beam_dark * level;
    beam[3] = params->bars * level;
    float* fault = values->vectors[3];
    fault[0] = params->fault_y;
    fault[1] = params->fault_height;
    fault[2] = params->fault_push * level;
    fault[3] = params->fault_hue ? 1.0f : 0.0f;
    float* tear = values->vectors[4];
    tear[0] = params->tear_y[0];
    tear[1] = params->tear_y[1];
    tear[2] = params->tear * level;
    tear[3] = params->tear_height;
    for (uint32_t i = 0; i < VHS_STRIPS; i++)
    {
        values->vectors[5][i] = params->strip_y[i];
        values->vectors[6][i] = params->strip_height[i];
    }
    values->vectors[5][3] = params->bars_seed;
}
