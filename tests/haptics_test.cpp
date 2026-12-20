// haptics' timing (haptics.h), without a vibrator: a crossing is two ticks
// HAPTICS_TICK_GAP_MS apart, SLIDE GRACE's pulse is one vibration whose
// strength goes round a wave, waits for the ticks, and stops when let go.

#include <cstdio>

#include "haptics.h"

static int g_failures = 0;

static void check(bool ok, const char* what)
{
    if (!ok)
    {
        std::printf("FAILED: %s\n", what);
        g_failures++;
    }
}

static bool near(float a, float b)
{
    float d = a - b;
    return d < 0.001f && d > -0.001f;
}

static void wave()
{
    check(near(haptics_pulse_strength(0), HAPTICS_PULSE_LOW), "the pulse starts low");
    check(near(haptics_pulse_strength(HAPTICS_PULSE_PERIOD_MS / 2), HAPTICS_PULSE_HIGH), "high half a period in");
    check(near(haptics_pulse_strength(HAPTICS_PULSE_PERIOD_MS), HAPTICS_PULSE_LOW), "low again after a period");
    float quarter = haptics_pulse_strength(HAPTICS_PULSE_PERIOD_MS / 4);
    check(quarter > HAPTICS_PULSE_LOW && quarter < HAPTICS_PULSE_HIGH, "in between a quarter in");
}

static void cross()
{
    Haptics haptics;
    HapticsStep first = haptics_cross_step(&haptics, 1000);
    check(first.kind == HapticsStepKind::play && near(first.strength, 1.0f) && first.length_ms == HAPTICS_TICK_MS,
          "the first tick: full strength, short");
    check(haptics_next(&haptics, 1000 + HAPTICS_TICK_GAP_MS - 1).kind == HapticsStepKind::none, "nothing in between");
    HapticsStep second = haptics_next(&haptics, 1000 + HAPTICS_TICK_GAP_MS);
    check(second.kind == HapticsStepKind::play && second.length_ms == HAPTICS_TICK_MS, "the second tick on time");
    check(haptics_next(&haptics, 2000).kind == HapticsStepKind::none, "and no third");
}

static void pulse()
{
    Haptics haptics;
    check(haptics_hold_step(&haptics, true, 0).kind == HapticsStepKind::none, "holding starts quietly");
    HapticsStep step = haptics_next(&haptics, 0);
    check(step.kind == HapticsStepKind::play && near(step.strength, HAPTICS_PULSE_LOW), "the first step, low");
    check(step.length_ms > HAPTICS_PULSE_STEP_MS, "a step lasts past the next one (no gap)");
    check(haptics_next(&haptics, HAPTICS_PULSE_STEP_MS - 1).kind == HapticsStepKind::none, "one step at a time");
    step = haptics_next(&haptics, HAPTICS_PULSE_PERIOD_MS / 2);
    check(step.kind == HapticsStepKind::play && near(step.strength, HAPTICS_PULSE_HIGH), "the wave's top");
    check(haptics_hold_step(&haptics, true, 100).kind == HapticsStepKind::none, "still held: nothing changes");
    check(haptics_hold_step(&haptics, false, 120).kind == HapticsStepKind::stop, "let go: the pulse stops");
    check(haptics_next(&haptics, 500).kind == HapticsStepKind::none, "and plays no more");
    check(haptics_hold_step(&haptics, false, 600).kind == HapticsStepKind::none, "stopped once only");
}

static void cross_then_pulse()
{
    // B onto A: the ticks and the grace start together; the pulse waits.
    Haptics haptics;
    haptics_cross_step(&haptics, 0);
    haptics_hold_step(&haptics, true, 0);
    check(haptics_next(&haptics, 16).kind == HapticsStepKind::none, "the pulse waits for the ticks");
    HapticsStep second = haptics_next(&haptics, HAPTICS_TICK_GAP_MS);
    check(second.kind == HapticsStepKind::play && near(second.strength, 1.0f), "the second tick first");
    uint64_t quiet = HAPTICS_TICK_GAP_MS + HAPTICS_TICK_MS;
    check(haptics_next(&haptics, quiet - 1).kind == HapticsStepKind::none, "quiet while it plays");
    HapticsStep step = haptics_next(&haptics, quiet);
    check(step.kind == HapticsStepKind::play && near(step.strength, HAPTICS_PULSE_LOW), "then the pulse, from low");
    // Let go before any pulse step played: no stop (it would cut a tick).
    Haptics early;
    haptics_cross_step(&early, 0);
    haptics_hold_step(&early, true, 0);
    check(haptics_hold_step(&early, false, 10).kind == HapticsStepKind::none, "no stop over the ticks");
}

// A button held: a light tick every period, from the last press on.
static void keep()
{
    Haptics haptics;
    int32_t ticks = 0;
    for (uint64_t now = 0; now < 4 * HAPTICS_KEEP_PERIOD_MS; now += 10)
    {
        haptics_keep(&haptics, true, now == 0, now);
        HapticsStep step = haptics_next(&haptics, now);
        check(step.kind == HapticsStepKind::none || near(step.strength, HAPTICS_KEEP_STRENGTH), "held: only light ticks");
        ticks += step.kind == HapticsStepKind::play ? 1 : 0;
    }
    check(ticks == 3, "one every period, none with the press");
    uint64_t now = 4 * HAPTICS_KEEP_PERIOD_MS;
    haptics_keep(&haptics, true, true, now);   // another button, or another direction
    check(haptics_next(&haptics, now).kind == HapticsStepKind::none, "a new press: they count from it");
    check(haptics_next(&haptics, now + HAPTICS_KEEP_PERIOD_MS).kind == HapticsStepKind::play, "and go on");
    haptics_keep(&haptics, false, false, now + HAPTICS_KEEP_PERIOD_MS + 10);
    check(haptics_next(&haptics, now + 10000).kind == HapticsStepKind::none, "let go: no more");

    // Another button held by SLIDE GRACE: only the pulse.
    Haptics both;
    haptics_keep(&both, true, true, 0);
    haptics_hold_step(&both, true, 0);
    bool light = false;
    for (uint64_t at = 0; at < 1000; at += 7)
    {
        HapticsStep step = haptics_next(&both, at);
        light = light || (step.kind == HapticsStepKind::play && step.length_ms == HAPTICS_KEEP_MS);
    }
    check(!light, "the grace's pulse has no ticks in it");
}

int main()
{
    keep();
    wave();
    cross();
    pulse();
    cross_then_pulse();
    if (g_failures != 0)
    {
        return 1;
    }
    std::printf("haptics: all checks passed\n");
    return 0;
}
