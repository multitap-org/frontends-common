// haptics' timing, the same on every platform: the crossing's two ticks, a
// held button's ticks and SLIDE GRACE's pulse (haptics.h). The platform's file plays the steps.

#include "haptics.h"

#include <cmath>

float haptics_pulse_strength(uint64_t elapsed_ms)
{
    uint64_t into = elapsed_ms % HAPTICS_PULSE_PERIOD_MS;
    double phase = static_cast<double>(into) / static_cast<double>(HAPTICS_PULSE_PERIOD_MS);
    double wave = 0.5 - 0.5 * std::cos(phase * 2.0 * 3.14159265358979323846);   // 0 at the start, 1 half way
    return HAPTICS_PULSE_LOW + (HAPTICS_PULSE_HIGH - HAPTICS_PULSE_LOW) * static_cast<float>(wave);
}

HapticsStep haptics_cross_step(Haptics* haptics, uint64_t now_ms)
{
    haptics->second_tick = true;
    haptics->second_tick_ms = now_ms + HAPTICS_TICK_GAP_MS;
    haptics->quiet_until_ms = haptics->second_tick_ms + HAPTICS_TICK_MS;
    HapticsStep step;
    step.kind = HapticsStepKind::play;
    step.strength = 1.0f;
    step.length_ms = HAPTICS_TICK_MS;
    return step;
}

HapticsStep haptics_hold_step(Haptics* haptics, bool held, uint64_t now_ms)
{
    HapticsStep step;
    if (held && !haptics->holding)
    {
        haptics->holding = true;
        haptics->hold_start_ms = now_ms;
        haptics->next_pulse_ms = now_ms;
    }
    else if (!held && haptics->holding)
    {
        haptics->holding = false;
        // Stopped only if a pulse step plays: a stop would cut a tick short.
        if (haptics->pulse_playing)
        {
            haptics->pulse_playing = false;
            step.kind = HapticsStepKind::stop;
        }
    }
    return step;
}

void haptics_keep(Haptics* haptics, bool held, bool pressed, uint64_t now_ms)
{
    if (held && (pressed || !haptics->keeping))
    {
        haptics->next_keep_ms = now_ms + HAPTICS_KEEP_PERIOD_MS;
    }
    haptics->keeping = held;
}

HapticsStep haptics_next(Haptics* haptics, uint64_t now_ms)
{
    HapticsStep step;
    if (haptics->second_tick && now_ms >= haptics->second_tick_ms)
    {
        haptics->second_tick = false;
        step.kind = HapticsStepKind::play;
        step.strength = 1.0f;
        step.length_ms = HAPTICS_TICK_MS;
        return step;
    }
    if (haptics->holding && now_ms >= haptics->quiet_until_ms && now_ms >= haptics->next_pulse_ms)
    {
        // The wave counts from when the ticks let it start.
        uint64_t start = haptics->hold_start_ms > haptics->quiet_until_ms ? haptics->hold_start_ms : haptics->quiet_until_ms;
        haptics->next_pulse_ms = now_ms + HAPTICS_PULSE_STEP_MS;
        haptics->pulse_playing = true;
        step.kind = HapticsStepKind::play;
        step.strength = haptics_pulse_strength(now_ms - start);
        step.length_ms = 2 * HAPTICS_PULSE_STEP_MS;
    }
    else if (haptics->keeping && now_ms >= haptics->next_keep_ms)
    {
        haptics->next_keep_ms = now_ms + HAPTICS_KEEP_PERIOD_MS;
        if (!haptics->holding)   // the pulse plays: this one is left out
        {
            step.kind = HapticsStepKind::play;
            step.strength = HAPTICS_KEEP_STRENGTH;
            step.length_ms = HAPTICS_KEEP_MS;
        }
    }
    return step;
}

void haptics_cross(Haptics* haptics, uint64_t now_ms)
{
    HapticsStep step = haptics_cross_step(haptics, now_ms);
    haptics_play(haptics, &step);
}

void haptics_hold(Haptics* haptics, bool held, uint64_t now_ms)
{
    HapticsStep step = haptics_hold_step(haptics, held, now_ms);
    haptics_play(haptics, &step);
}

void haptics_update(Haptics* haptics, uint64_t now_ms)
{
    HapticsStep step = haptics_next(haptics, now_ms);
    haptics_play(haptics, &step);
}
