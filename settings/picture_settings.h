#pragma once

// The picture settings every frontend shares (piccolo, piccoletto): SCALING,
// INTEGER (AUTO): MAX OFFSCREEN, FILTER (viewport.h's choices) and COLOR
// PROFILE (the color pass, shaders/picture/pass0.*). What is here: the values
// a settings file keeps (piccolo's video_scaling, video_max_offscreen,
// video_filter, image_color_profile), what each one means for the viewport and
// for pass 0, and the shader files. What is not: the words, which each
// frontend has in its own strings, in the order of the keys below.
//
// The shaders (shaders/picture in this library; CMake's
// FRONTENDS_COMMON_PICTURE_SHADERS) are pass 0 and the final scale for each
// filter, as .slangp (librashader, Vulkan) and in gl/ as .glpreset
// (gl_shader_chain, OpenGL ES). A frontend ships the folder with its program
// and loads them as VideoOutput's stages (video_output.h): stage 0 = pass 0,
// stage 1 = the chosen preset or, with none, the final scale for the filter
// (pass 0 alone would leave the picture at the core's size).

#include <cstdint>

#include "viewport.h"

// SCALING, in the order frontends list it.
constexpr uint32_t PICTURE_SCALING_COUNT = 4;
constexpr const char* const PICTURE_SCALING_KEYS[PICTURE_SCALING_COUNT] = {"full", "integer_under", "integer_over", "auto"};
// FULL with SHARP BILINEAR (the filter below): the picture fills the screen
// and stays crisp, by default on every platform (Andrés, 2026-11-25).
constexpr uint32_t PICTURE_SCALING_DEFAULT = 0;

// INTEGER (AUTO): MAX OFFSCREEN, percent (viewport.h's max_offscreen_percent).
constexpr double PICTURE_MAX_OFFSCREEN_DEFAULT = 5.0;
constexpr double PICTURE_MAX_OFFSCREEN_MIN = 0.0;
constexpr double PICTURE_MAX_OFFSCREEN_MAX = 50.0;
constexpr double PICTURE_MAX_OFFSCREEN_STEP = 0.5;

// FILTER, in the order frontends list it.
constexpr uint32_t PICTURE_FILTER_COUNT = 3;
constexpr const char* const PICTURE_FILTER_KEYS[PICTURE_FILTER_COUNT] = {"nearest", "bilinear", "sharp_bilinear"};
constexpr uint32_t PICTURE_FILTER_DEFAULT = 2;   // SHARP BILINEAR

// COLOR PROFILE: a screen's colors, in the order frontends list them. NONE
// leaves the colors as they are.
constexpr uint32_t PICTURE_COLOR_PROFILE_COUNT = 14;
constexpr const char* const PICTURE_COLOR_PROFILE_KEYS[PICTURE_COLOR_PROFILE_COUNT] = {
    "none", "gba", "gba_sp101", "gba_nso", "gbc", "gbc_gambatte", "gb_micro",
    "nds", "nds_lite", "psp", "switch_oled", "palm", "vba", "ntsc",
};
constexpr uint32_t PICTURE_COLOR_PROFILE_NONE = 0;

// The color profile's pass 0 parameters (#pragma parameter / uniform names),
// in the order picture_color_profile_params fills them.
constexpr uint32_t PICTURE_PROFILE_PARAM_COUNT = 13;
constexpr const char* const PICTURE_PROFILE_PARAM_NAMES[PICTURE_PROFILE_PARAM_COUNT] = {
    "PROFILE_GAMMA_IN", "PROFILE_GAMMA_OUT", "PROFILE_CURVE", "PROFILE_STRENGTH",
    "M00", "M01", "M02", "M10", "M11", "M12", "M20", "M21", "M22",
};

// Pass 0's other parameters, the picture controls (piccolo's IMAGE
// SETTINGS), with the value that leaves the picture as it is. A frontend
// without those controls sets these (OpenGL ES has no defaults).
struct PicturePass0Control
{
    const char* param;     // its #pragma parameter / uniform in pass0
    float       neutral;   // the value that changes nothing
};
constexpr uint32_t PICTURE_PASS0_CONTROL_COUNT = 10;
constexpr PicturePass0Control PICTURE_PASS0_CONTROLS[PICTURE_PASS0_CONTROL_COUNT] = {
    {"BRIGHTNESS", 0.0f}, {"CONTRAST", 1.0f}, {"SATURATION", 1.0f}, {"HUE", 0.0f},    {"GAMMA", 1.0f},
    {"BLACK_LEVEL", 0.0f}, {"TEMPERATURE", 0.0f}, {"GAIN_R", 1.0f}, {"GAIN_G", 1.0f}, {"GAIN_B", 1.0f},
};

// The index of `key` in `keys` (`count` of them); `fallback` when it isn't
// one of them or is nullptr (a file without it, or from a newer version).
uint32_t picture_key_index(const char* const* keys, uint32_t count, const char* key, uint32_t fallback);

// What SCALING / FILTER choice `index` means for the viewport. An index past
// the list gives the default.
ViewportScaling picture_scaling(uint32_t index);
ViewportFilter picture_filter(uint32_t index);

// MAX OFFSCREEN moved by `steps` steps (- / +), kept in its range and on its
// steps.
double picture_max_offscreen_step(double percent, int32_t steps);

// Color profile `profile`'s pass 0 parameters, in PICTURE_PROFILE_PARAM_NAMES'
// order: gamma in, gamma out, curve (0 = power, 1 = sRGB), `strength` (0..1,
// mixed with the colors unchanged), then the 3x3 matrix with the profile's
// luminance folded in. An index past the list gives NONE's.
void picture_color_profile_params(uint32_t profile, float strength, float values[PICTURE_PROFILE_PARAM_COUNT]);

// The shader presets' file names: pass 0, and the final scale for `filter`
// (stage 1 when no preset is chosen). `gl`: OpenGL ES's (.glpreset, in the
// folder's gl/), else librashader's (.slangp, in the folder itself).
const char* picture_pass0_preset(bool gl);
const char* picture_scale_preset(ViewportFilter filter, bool gl);
