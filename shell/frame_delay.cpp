#include "frame_delay.h"

constexpr uint32_t DELAY_BITS = 32;   // AutoFrameDelay::failed: longer delays aren't searched

void auto_frame_delay_reset(AutoFrameDelay* delay)
{
    *delay = AutoFrameDelay{};
}

void auto_frame_delay_restore(AutoFrameDelay* delay, uint32_t delay_ms)
{
    *delay = AutoFrameDelay{};
    delay->started = true;
    delay->locked = true;
    delay->delay_ms = delay_ms;
}

uint32_t auto_frame_delay_max_ms(double display_hz)
{
    if (display_hz <= 0.0)
    {
        return 0;
    }
    uint32_t ms = static_cast<uint32_t>(1000.0 / display_hz * FRAME_DELAY_MAX_FRACTION);
    return ms < DELAY_BITS ? ms : DELAY_BITS - 1;
}

static void start_step(AutoFrameDelay* delay)
{
    delay->step_seconds = 0.0;
    delay->step_misses = 0;
}

void auto_frame_delay_interrupt(AutoFrameDelay* delay)
{
    start_step(delay);
}

static void step_failed(AutoFrameDelay* delay)
{
    delay->hold_seconds = 0.0;
    start_step(delay);
    if (delay->delay_ms == 0)
    {
        return;   // not the delay's: wait for it to pass
    }
    uint32_t bit = 1u << delay->delay_ms;
    uint32_t lower = 0;   // the first time: the same one again
    if (delay->holding)
    {
        lower = 1;
    }
    else if ((delay->failed & bit) != 0)
    {
        // Twice: the one under it worked, and 1 ms less is the margin.
        delay->holding = true;
        lower = 2;
    }
    delay->failed |= bit;
    delay->resume_ms = delay->delay_ms > lower ? delay->delay_ms - lower : 0;
    delay->recovering = true;
    delay->delay_ms = 0;
}

static void step_went_well(AutoFrameDelay* delay, uint32_t max_ms)
{
    if (delay->recovering)
    {
        delay->recovering = false;
        delay->delay_ms = delay->resume_ms < max_ms ? delay->resume_ms : max_ms;
    }
    else if (delay->holding)
    {
        delay->hold_seconds += delay->step_seconds;
        delay->locked = delay->hold_seconds >= FRAME_DELAY_HOLD_SECONDS;
    }
    else if (delay->delay_ms < max_ms)
    {
        delay->delay_ms++;
    }
    else
    {
        delay->holding = true;
    }
    start_step(delay);
}

static double step_length(const AutoFrameDelay* delay)
{
    bool retry = !delay->recovering && !delay->holding && delay->delay_ms > 0 && (delay->failed & (1u << delay->delay_ms)) != 0;
    return retry ? FRAME_DELAY_RETRY_SECONDS : FRAME_DELAY_STEP_SECONDS;
}

// Whole steps, so a hiccup of a second or two can't start the search again.
static void watch_locked(AutoFrameDelay* delay)
{
    if (delay->step_seconds < FRAME_DELAY_STEP_SECONDS)
    {
        return;
    }
    bool bad = delay->delay_ms > 0 && delay->step_misses >= FRAME_DELAY_BAD_MISSES;
    delay->stale_steps = bad ? delay->stale_steps + 1 : 0;
    start_step(delay);
    if (delay->stale_steps >= FRAME_DELAY_STALE_STEPS)
    {
        *delay = AutoFrameDelay{};
        delay->started = true;
        delay->warmup_seconds = FRAME_DELAY_WARMUP_SECONDS;   // the game is long running
    }
}

uint32_t auto_frame_delay_update(AutoFrameDelay* delay, bool missed, double elapsed_seconds, uint32_t max_ms)
{
    if (!delay->started)
    {
        delay->started = true;
        return delay->delay_ms;   // this loop's miss (if any) came before the search
    }
    max_ms = max_ms < DELAY_BITS ? max_ms : DELAY_BITS - 1;
    if (!delay->locked && delay->delay_ms > max_ms)
    {
        delay->delay_ms = max_ms;   // moved to a faster display
        start_step(delay);
    }
    elapsed_seconds = elapsed_seconds < 0.0 ? 0.0 : (elapsed_seconds > 1.0 ? 1.0 : elapsed_seconds);
    if (delay->warmup_seconds < FRAME_DELAY_WARMUP_SECONDS)
    {
        delay->warmup_seconds += elapsed_seconds;
        return delay->delay_ms;
    }
    delay->step_seconds += elapsed_seconds;
    if (missed && delay->step_seconds > FRAME_DELAY_SETTLE_SECONDS)
    {
        delay->step_misses++;
    }
    if (delay->locked)
    {
        watch_locked(delay);
    }
    else if (delay->step_misses >= FRAME_DELAY_BAD_MISSES)
    {
        step_failed(delay);
    }
    else if (delay->step_seconds >= step_length(delay))
    {
        step_went_well(delay, max_ms);
    }
    return delay->delay_ms;
}
