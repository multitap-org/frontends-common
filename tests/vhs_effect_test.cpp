// Checks the VHS look's timing and random life (video/vhs_effect.h) with no
// window: when each one comes and goes, and that nothing leaves its range.
//
// Exit code 0 = all checks passed. Each failure is printed.

#include "vhs_effect.h"
#include "test_check.h"

static void test_connecting()
{
    VhsEffect effect = {};
    VhsParams params = {};
    check(!vhs_effect_update(&effect, 10, &params) && vhs_params_at_rest(&params), "nothing started: at rest");
    // Many of them, as random as they come: each 5 s, at 60 frames a second.
    for (uint64_t start = 1000; start < 60000; start += 1237)
    {
        vhs_effect_start(&effect, VhsMode::connecting, start);
        uint64_t flashes = 0;
        bool bars = false;
        bool ranges = true;
        for (uint64_t ms = 0; ms < VHS_CONNECTING_MS; ms += 16)
        {
            check(vhs_effect_update(&effect, start + ms, &params), "CONNECTING plays for 5 s");
            ranges = ranges && effect.marker >= 0.0f && effect.marker <= 1.0f && params.beam_y >= -0.11f && params.beam_y < 1.5f &&
                     params.level >= 0.0f && params.level <= 1.0f;
            flashes += params.bars > 0.0f && !bars ? 1 : 0;
            bars = params.bars > 0.0f;
        }
        check(ranges, "CONNECTING: the marker, the band and the level stay in range");
        check(flashes >= 2 && flashes <= 8, "CONNECTING: the color bars come a few times, never a fast flash");
        check(effect.marker > 0.45f && effect.marker < 0.55f, "CONNECTING: the marker ends in the middle");
        check(!vhs_effect_update(&effect, start + VHS_CONNECTING_MS, &params) && vhs_params_at_rest(&params) &&
                  effect.mode == VhsMode::none,
              "CONNECTING: over at 5 s");
    }
}

static void test_held()
{
    VhsEffect effect = {};
    VhsParams params = {};
    vhs_effect_hold(&effect, VhsMode::rewind, true, 1000);
    vhs_effect_update(&effect, 1000, &params);
    check(params.level <= 0.0f, "REWIND: starts from nothing");
    vhs_effect_hold(&effect, VhsMode::rewind, true, 600000);
    check(vhs_effect_update(&effect, 600000, &params) && params.level >= 1.0f && params.noise <= 0.0f && params.smear > 0.0f,
          "REWIND: the tape, no white noise, for as long as it's held");
    vhs_effect_hold(&effect, VhsMode::rewind, false, 600100);
    check(vhs_effect_update(&effect, 600350, &params) && params.level > 0.4f && params.level < 0.6f, "REWIND let go: half gone");
    vhs_effect_hold(&effect, VhsMode::rewind, true, 600350);
    vhs_effect_update(&effect, 600350, &params);
    check(params.level > 0.4f && params.level < 0.6f, "held again: from where it was");
    vhs_effect_hold(&effect, VhsMode::rewind, false, 601000);
    check(!vhs_effect_update(&effect, 601500, &params) && effect.mode == VhsMode::none, "REWIND let go: over in half a second");

    vhs_effect_start(&effect, VhsMode::connecting, 700000);
    vhs_effect_hold(&effect, VhsMode::fast_forward, false, 700100);
    check(effect.mode == VhsMode::connecting && !effect.releasing, "a mode not held leaves another alone");
    vhs_effect_hold(&effect, VhsMode::fast_forward, true, 700100);
    vhs_effect_update(&effect, 701000, &params);
    check(effect.mode == VhsMode::fast_forward && params.level > 0.4f && params.level < 0.5f, "FAST FORWARD: the tape, softer");
    vhs_effect_hold(&effect, VhsMode::slow_motion, true, 701000);
    vhs_effect_update(&effect, 702000, &params);
    check(effect.mode == VhsMode::slow_motion && params.level > 0.4f && params.level < 0.5f && params.noise <= 0.0f,
          "SLOW MOTION: the same tape");
    vhs_effect_hold(&effect, VhsMode::play, true, 703000);
    vhs_effect_update(&effect, 704000, &params);
    check(effect.mode == VhsMode::play && params.level > 0.4f && params.level < 0.5f && params.noise <= 0.0f, "PLAY: the same tape");
    check(vhs_seconds_left(1000, 60000) == 59 && vhs_seconds_left(59001, 60000) == 1 && vhs_seconds_left(60000, 60000) == 0,
          "the countdown's seconds, rounded up");
}

static void test_grid()
{
    VhsParams params = {};
    params.level = 1.0f;
    VhsShaderValues values = {};
    vhs_params_shader_values(&params, 160, 144, &values);
    check(values.vectors[0][0] == 160.0f && values.vectors[0][1] == 144.0f, "a small picture: a dot is its pixel");
    vhs_params_shader_values(&params, 640, 480, &values);
    check(values.vectors[0][0] == 320.0f && values.vectors[0][1] == 240.0f, "480 lines: dots of two");
    vhs_params_shader_values(&params, 1280, 960, &values);
    check(values.vectors[0][0] == 320.0f && values.vectors[0][1] == 240.0f, "a game drawn at x4: still a TV's lines");
}

int main()
{
    test_connecting();
    test_held();
    test_grid();
    return test_result("vhs effect");
}
