#pragma once

// The knobs of the VHS pass (the screen effect passes with their `vhs`
// shader: vk_screen_effect.h, gl_screen_effect.h): a worn tape or a lost
// signal, drawn on the game picture at its own resolution, after the
// frontend's color pass and before the shader preset, so a CRT preset shows
// it as a TV would (Andrés, 2026-12-18). At level 0: no pass at all.
//
// Places and sizes are parts of the picture (0..1), so every console's
// looks the same.

#include <cstdint>

constexpr uint32_t VHS_STRIPS = 3;

struct VhsParams
{
    float level = 0.0f;       // 0..1: all of it (its coming and going; a soft tape stays under 1)
    float seed  = 0.0f;       // the noise's pattern: change it every frame
    float noise = 0.0f;       // 0..1: white noise over the picture, which still shows under it
    float smear = 0.0f;       // 0..1: how far the color runs to the right of its edges
    float jitter = 0.0f;      // 0..1: lines out of place, the bottom ones bent (the heads switching)
    float dropouts = 0.0f;    // 0..1: white scratches

    // A bright band with a dark trail above it.
    float beam_y     = 0.0f;  // its lower edge (may be past 1: only the trail shows)
    float beam_white = 0.0f;  // 0..1
    float beam_dark  = 0.0f;  // 0..1: the trail

    // A part of the tape that slips sideways.
    float fault_y      = 0.0f;
    float fault_height = 0.0f;   // each way from fault_y; 0 = none
    float fault_push   = 0.0f;   // of the width, either way
    bool  fault_hue    = false;  // its colors turn

    // Torn lines of noise.
    float tear        = 0.0f;    // 0..1; 0 = none
    float tear_y[2]   = {-1.0f, -1.0f};
    float tear_height = 0.0f;    // each way

    // A TV's color bars, on strips of the picture (a whole one: 0, height 1).
    float bars = 0.0f;           // 0..1; 0 = none
    float bars_seed = 0.0f;      // where each torn strip's bars start
    float strip_y[VHS_STRIPS]      = {};
    float strip_height[VHS_STRIPS] = {};
};

// The knobs as the shaders take them (shaders/vhs.frag, after source_rect).
constexpr uint32_t VHS_SHADER_VECTORS = 7;

struct VhsShaderValues
{
    float vectors[VHS_SHADER_VECTORS][4];
};

// True when there's nothing to draw (the pass can be skipped).
bool vhs_params_at_rest(const VhsParams* params);

// `width` x `height`: the picture the pass draws. A game drawn at several
// times its resolution keeps dots and lines of a console's size.
void vhs_params_shader_values(const VhsParams* params, uint32_t width, uint32_t height, VhsShaderValues* values);
