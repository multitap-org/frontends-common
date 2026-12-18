// Checks the shared picture settings (picture_settings.h): the keys frontends
// save, what SCALING and FILTER mean for the viewport, MAX OFFSCREEN's steps,
// the color profiles' pass 0 numbers, and that the shaders in
// shaders/picture have the files and parameters the header names.
//
// Usage: frontend_picture_settings_test <shaders/picture folder>
// Exit code 0 = all checks passed. Each failure is printed.

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "picture_settings.h"

static int g_failures = 0;

static void check(bool condition, const char* what)
{
    if (!condition)
    {
        std::printf("FAIL %s\n", what);
        g_failures++;
    }
}

static bool near(float a, float b)
{
    return std::fabs(a - b) < 1e-5f;
}

// The whole file, "" when it can't be read.
static std::string read_file(const std::string& path)
{
    std::string text;
    FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr)
    {
        return text;
    }
    char buffer[4096];
    size_t got = 0;
    while ((got = std::fread(buffer, 1, sizeof(buffer), file)) > 0)
    {
        text.append(buffer, got);
    }
    std::fclose(file);
    return text;
}

static void check_keys()
{
    // The values piccolo.cfg already keeps: they must never change.
    check(std::strcmp(PICTURE_SCALING_KEYS[0], "full") == 0 && std::strcmp(PICTURE_SCALING_KEYS[3], "auto") == 0,
          "scaling keys");
    check(std::strcmp(PICTURE_FILTER_KEYS[PICTURE_FILTER_DEFAULT], "sharp_bilinear") == 0, "filter default");
    check(std::strcmp(PICTURE_SCALING_KEYS[PICTURE_SCALING_DEFAULT], "full") == 0, "scaling default");
    check(std::strcmp(PICTURE_COLOR_PROFILE_KEYS[PICTURE_COLOR_PROFILE_NONE], "none") == 0, "profile none");
    check(std::strcmp(PICTURE_COLOR_PROFILE_KEYS[13], "ntsc") == 0 && std::strcmp(PICTURE_COLOR_PROFILE_KEYS[1], "gba") == 0,
          "profile keys");

    check(picture_key_index(PICTURE_SCALING_KEYS, PICTURE_SCALING_COUNT, "integer_over", 0) == 2, "key found");
    check(picture_key_index(PICTURE_SCALING_KEYS, PICTURE_SCALING_COUNT, "bogus", 1) == 1, "unknown key: fallback");
    check(picture_key_index(PICTURE_SCALING_KEYS, PICTURE_SCALING_COUNT, nullptr, 3) == 3, "no key: fallback");
    check(picture_key_index(PICTURE_COLOR_PROFILE_KEYS, PICTURE_COLOR_PROFILE_COUNT, "switch_oled", 0) == 10, "profile key");
}

static void check_viewport()
{
    check(picture_scaling(0) == ViewportScaling::full, "FULL");
    check(picture_scaling(1) == ViewportScaling::integer_under, "INTEGER (UNDER)");
    check(picture_scaling(2) == ViewportScaling::integer_over, "INTEGER (OVER)");
    check(picture_scaling(3) == ViewportScaling::automatic, "INTEGER (AUTO)");
    check(picture_scaling(99) == ViewportScaling::full, "scaling past the list: the default");
    check(picture_filter(0) == ViewportFilter::nearest, "NEAREST");
    check(picture_filter(1) == ViewportFilter::bilinear, "BILINEAR");
    check(picture_filter(2) == ViewportFilter::sharp_bilinear, "SHARP BILINEAR");
    check(picture_filter(7) == ViewportFilter::sharp_bilinear, "filter past the list: the default");

    // What a choice does, end to end: a GBA (240x160) in a 1080 x 720 rectangle
    // (4.5x): INTEGER (UNDER) 4x, (OVER) 5x, (AUTO) 4x at 5% (5x goes 11% past).
    ViewportInput input;
    input.frame_width = 240;
    input.frame_height = 160;
    input.window_width = 1080;
    input.window_height = 720;
    input.aspect = ViewportAspect::stretch;
    input.max_offscreen_percent = PICTURE_MAX_OFFSCREEN_DEFAULT;
    ViewportResult result;
    input.scaling = picture_scaling(1);
    check(viewport_compute(&input, &result) && result.integer_scale == 4 && result.height == 640, "UNDER at 4.5x");
    input.scaling = picture_scaling(2);
    check(viewport_compute(&input, &result) && result.integer_scale == 5 && result.height == 800, "OVER at 4.5x");
    input.scaling = picture_scaling(3);
    check(viewport_compute(&input, &result) && result.integer_scale == 4, "AUTO at 4.5x, 5%");
    input.max_offscreen_percent = 12.0;
    check(viewport_compute(&input, &result) && result.integer_scale == 5, "AUTO at 4.5x, 12%");
}

static void check_offscreen()
{
    check(picture_max_offscreen_step(5.0, 1) == 5.5, "+ a step");
    check(picture_max_offscreen_step(5.0, -1) == 4.5, "- a step");
    check(picture_max_offscreen_step(0.0, -1) == 0.0, "not below 0");
    check(picture_max_offscreen_step(50.0, 1) == 50.0, "not above 50");
    check(picture_max_offscreen_step(7.3, 0) == 7.5, "back on a step");
    check(picture_max_offscreen_step(400.0, 0) == 50.0, "a file's value out of range");
    check(picture_max_offscreen_step(NAN, 0) == 0.0, "NaN");
}

static void check_profiles()
{
    float values[PICTURE_PROFILE_PARAM_COUNT] = {};
    picture_color_profile_params(PICTURE_COLOR_PROFILE_NONE, 1.0f, values);
    check(near(values[0], 1.0f) && near(values[1], 1.0f) && near(values[2], 0.0f) && near(values[3], 1.0f), "NONE's curve");
    check(near(values[4], 1.0f) && near(values[5], 0.0f) && near(values[8], 1.0f) && near(values[12], 1.0f) &&
              near(values[9], 0.0f),
          "NONE's matrix is the identity");

    // GAME BOY ADVANCE: gamma 2.2, the matrix times its luminance (0.91).
    picture_color_profile_params(1, 0.5f, values);
    check(near(values[0], 2.2f) && near(values[1], 2.2f) && near(values[3], 0.5f), "GBA's gammas and the strength");
    check(near(values[4], 0.905f * 0.91f) && near(values[6], -0.1f * 0.91f) && near(values[12], 0.7f * 0.91f), "GBA's matrix");

    // NTSC: the sRGB curve.
    picture_color_profile_params(13, 1.0f, values);
    check(near(values[2], 1.0f) && near(values[1], 2.4f) && near(values[4], 1.5071f), "NTSC");

    // Past the list: NONE's.
    picture_color_profile_params(PICTURE_COLOR_PROFILE_COUNT, 1.0f, values);
    check(near(values[0], 1.0f) && near(values[4], 1.0f) && near(values[5], 0.0f), "a profile past the list is NONE");
}

// Every preset the header names exists, and pass 0 declares every parameter.
static void check_shaders(const std::string& folder)
{
    const ViewportFilter FILTERS[3] = {ViewportFilter::nearest, ViewportFilter::bilinear, ViewportFilter::sharp_bilinear};
    for (uint32_t gl = 0; gl < 2; gl++)
    {
        std::string base = gl != 0 ? folder + "/gl/" : folder + "/";
        char what[160];
        std::snprintf(what, sizeof(what), "%s exists", picture_pass0_preset(gl != 0));
        check(!read_file(base + picture_pass0_preset(gl != 0)).empty(), what);
        for (uint32_t i = 0; i < 3; i++)
        {
            std::snprintf(what, sizeof(what), "%s exists", picture_scale_preset(FILTERS[i], gl != 0));
            check(!read_file(base + picture_scale_preset(FILTERS[i], gl != 0)).empty(), what);
        }
    }

    std::string slang = read_file(folder + "/pass0.slang");
    std::string glsl = read_file(folder + "/gl/pass0.glsl");
    check(!slang.empty() && !glsl.empty(), "pass0.slang and gl/pass0.glsl read");
    const char* names[PICTURE_PROFILE_PARAM_COUNT + PICTURE_PASS0_CONTROL_COUNT] = {};
    uint32_t count = 0;
    for (uint32_t i = 0; i < PICTURE_PROFILE_PARAM_COUNT; i++)
    {
        names[count++] = PICTURE_PROFILE_PARAM_NAMES[i];
    }
    for (uint32_t i = 0; i < PICTURE_PASS0_CONTROL_COUNT; i++)
    {
        names[count++] = PICTURE_PASS0_CONTROLS[i].param;
    }
    for (uint32_t i = 0; i < count; i++)
    {
        std::string pragma = std::string("#pragma parameter ") + names[i] + " ";
        std::string uniform = std::string("uniform float ") + names[i] + ";";
        char what[160];
        std::snprintf(what, sizeof(what), "pass0.slang declares %s", names[i]);
        check(slang.find(pragma) != std::string::npos, what);
        std::snprintf(what, sizeof(what), "gl/pass0.glsl declares %s", names[i]);
        check(glsl.find(uniform) != std::string::npos, what);
    }
    // The neutral values are the slang defaults (pragma: name "label" default ...).
    for (uint32_t i = 0; i < PICTURE_PASS0_CONTROL_COUNT; i++)
    {
        std::string pragma = std::string("#pragma parameter ") + PICTURE_PASS0_CONTROLS[i].param + " ";
        size_t at = slang.find(pragma);
        if (at == std::string::npos)
        {
            continue;
        }
        size_t label_end = slang.find('"', slang.find('"', at) + 1);
        float value = std::strtof(slang.c_str() + label_end + 1, nullptr);
        char what[160];
        std::snprintf(what, sizeof(what), "%s's neutral value is its default", PICTURE_PASS0_CONTROLS[i].param);
        check(near(value, PICTURE_PASS0_CONTROLS[i].neutral), what);
    }
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf("FAIL usage: frontend_picture_settings_test <shaders/picture folder>\n");
        return 1;
    }
    check_keys();
    check_viewport();
    check_offscreen();
    check_profiles();
    check_shaders(argv[1]);
    if (g_failures != 0)
    {
        std::printf("picture settings: %d failed\n", g_failures);
        return 1;
    }
    std::printf("picture settings: all checks passed\n");
    return 0;
}
