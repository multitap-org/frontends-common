// AUTO frame delay: the search for the longest delay this machine sustains
// (frame_delay.h).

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
    delay->found_ms = delay_ms;
    delay->wanted_ms = delay_ms;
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

// `longest_ms` works: the delay to use.
static uint32_t with_margin(uint32_t longest_ms, uint32_t margin_ms)
{
    if (longest_ms > margin_ms)
    {
        return longest_ms - margin_ms;
    }
    return longest_ms > 0 ? 1 : 0;
}

static void step_failed(AutoFrameDelay* delay, uint32_t margin_ms)
{
    delay->hold_seconds = 0.0;
    start_step(delay);
    if (delay->delay_ms == 0)
    {
        return;   // not the delay's: wait for it to pass
    }
    uint32_t bit = 1u << delay->delay_ms;
    uint32_t resume_ms = delay->delay_ms;   // the first time: the same one again
    if (delay->holding)
    {
        resume_ms = delay->delay_ms - 1;
    }
    else if ((delay->failed & bit) != 0)
    {
        delay->holding = true;   // twice: the one under it is the longest
        resume_ms = with_margin(delay->delay_ms - 1, margin_ms);
    }
    delay->failed |= bit;
    delay->resume_ms = resume_ms;
    delay->recovering = true;
    delay->delay_ms = 0;
}

static void lock(AutoFrameDelay* delay)
{
    delay->locked = true;
    delay->found_ms = delay->delay_ms;
    delay->wanted_ms = delay->wanted_ms > delay->found_ms ? delay->wanted_ms : delay->found_ms;
    delay->well_seconds = 0.0;
}

static void step_went_well(AutoFrameDelay* delay, uint32_t max_ms, uint32_t margin_ms)
{
    if (delay->recovering)
    {
        delay->recovering = false;
        delay->delay_ms = delay->resume_ms < max_ms ? delay->resume_ms : max_ms;
    }
    else if (delay->holding)
    {
        delay->hold_seconds += delay->step_seconds;
        if (delay->hold_seconds >= FRAME_DELAY_HOLD_SECONDS)
        {
            lock(delay);
        }
    }
    else if (delay->delay_ms < max_ms)
    {
        delay->delay_ms++;
    }
    else
    {
        delay->holding = true;
        delay->delay_ms = with_margin(max_ms, margin_ms);
    }
    start_step(delay);
}

static double step_length(const AutoFrameDelay* delay)
{
    bool retry = !delay->recovering && !delay->holding && delay->delay_ms > 0 && (delay->failed & (1u << delay->delay_ms)) != 0;
    return retry ? FRAME_DELAY_RETRY_SECONDS : FRAME_DELAY_STEP_SECONDS;
}

// Locked, but at 0 for now.
static void step_aside(AutoFrameDelay* delay)
{
    delay->aside = true;
    delay->trying = false;
    delay->delay_ms = 0;
    delay->stale_steps = 0;
    delay->well_seconds = 0.0;
}

static double twice(double seconds)
{
    return seconds * 2.0 < FRAME_DELAY_TRY_MOST ? seconds * 2.0 : FRAME_DELAY_TRY_MOST;
}

static void search_again(AutoFrameDelay* delay)
{
    uint32_t wanted_ms = delay->wanted_ms;
    double zero_seconds = delay->zero_seconds;
    *delay = AutoFrameDelay{};
    delay->started = true;
    delay->warmup_seconds = FRAME_DELAY_WARMUP_SECONDS;   // the game is long running
    delay->wanted_ms = wanted_ms;
    delay->zero_seconds = zero_seconds;
}

static void step_while_aside(AutoFrameDelay* delay)
{
    uint32_t wait = delay->asides > 0 ? delay->asides - 1 : 0;
    if (delay->well_seconds >= FRAME_DELAY_ASIDE_SECONDS[wait])
    {
        delay->aside = false;
        delay->delay_ms = delay->found_ms;
        delay->well_seconds = 0.0;
    }
}

// At the longer delay from before: one failed step is enough to leave it.
static void step_while_trying(AutoFrameDelay* delay, bool bad)
{
    if (bad)
    {
        delay->try_seconds = twice(delay->try_seconds);
        delay->try_failed = true;
        step_aside(delay);
    }
    else if (delay->well_seconds >= FRAME_DELAY_HOLD_SECONDS)
    {
        delay->trying = false;
        lock(delay);
    }
}

static void step_at_found(AutoFrameDelay* delay, bool bad, uint32_t max_ms)
{
    delay->stale_steps = bad && delay->delay_ms > 0 ? delay->stale_steps + 1 : 0;
    if (delay->stale_steps >= FRAME_DELAY_STALE_STEPS)
    {
        if (delay->asides >= FRAME_DELAY_ASIDES)
        {
            search_again(delay);
            return;
        }
        delay->asides++;
        step_aside(delay);
        return;
    }
    if (delay->well_seconds >= FRAME_DELAY_TRUST_SECONDS)
    {
        delay->asides = 0;
    }
    if (delay->found_ms == 0)
    {
        if (max_ms > 0 && delay->well_seconds >= delay->zero_seconds)
        {
            delay->zero_seconds = twice(delay->zero_seconds);
            search_again(delay);
        }
        return;
    }
    uint32_t wanted_ms = delay->wanted_ms < max_ms ? delay->wanted_ms : max_ms;
    if (wanted_ms > delay->found_ms && delay->well_seconds >= delay->try_seconds)
    {
        delay->trying = true;
        delay->delay_ms = wanted_ms;
        delay->well_seconds = 0.0;
    }
}

// Whole steps, so a hiccup of a second or two changes nothing.
static void watch_locked(AutoFrameDelay* delay, uint32_t max_ms)
{
    if (delay->step_seconds < FRAME_DELAY_STEP_SECONDS)
    {
        return;
    }
    bool bad = delay->step_misses >= FRAME_DELAY_BAD_MISSES;
    delay->well_seconds = bad ? 0.0 : delay->well_seconds + delay->step_seconds;
    start_step(delay);
    if (delay->aside)
    {
        step_while_aside(delay);
    }
    else if (delay->trying)
    {
        step_while_trying(delay, bad);
    }
    else
    {
        step_at_found(delay, bad, max_ms);
    }
}

bool auto_frame_delay_worth_keeping(const AutoFrameDelay* delay)
{
    return delay->locked && delay->found_ms > 0 && (delay->found_ms >= delay->wanted_ms || delay->try_failed);
}

uint32_t auto_frame_delay_update(AutoFrameDelay* delay, bool missed, double elapsed_seconds, uint32_t max_ms,
                                 uint32_t margin_ms)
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
        watch_locked(delay, with_margin(max_ms, margin_ms));
    }
    else if (delay->step_misses >= FRAME_DELAY_BAD_MISSES)
    {
        step_failed(delay, margin_ms);
    }
    else if (delay->step_seconds >= step_length(delay))
    {
        step_went_well(delay, max_ms, margin_ms);
    }
    return delay->delay_ms;
}
