// Checks the automatic frame delay (frame_delay.h) and the Vsync missed-
// refresh measurement with catch-up (frame_timing_measure_at), on simulated
// loop times. Exit code 0 = all checks passed. Each failure is printed.

#include <cstdio>

#include "frame_delay.h"
#include "frame_timing.h"

static int g_failures = 0;

static void check(bool condition, const char* what)
{
    if (!condition)
    {
        std::printf("FAIL %s\n", what);
        g_failures++;
    }
}

constexpr double PERIOD = 1.0 / 60.0;

constexpr uint32_t MAX_MS = 12;
constexpr uint32_t MARGIN_MS = 1;
constexpr uint32_t MOST_USED_MS = MAX_MS - MARGIN_MS;

// Plays on a machine that misses every refresh while the delay is above
// `budget_ms`. Returns the seconds until it locked (-1: it didn't).
static double play_auto_delay(AutoFrameDelay* delay, uint32_t budget_ms, double seconds)
{
    for (int frame = 0; frame < static_cast<int>(seconds / PERIOD); frame++)
    {
        auto_frame_delay_update(delay, delay->delay_ms > budget_ms, PERIOD, MAX_MS, MARGIN_MS);
        if (delay->locked)
        {
            return frame * PERIOD;
        }
    }
    return -1.0;
}

static void test_auto_delay_climbs_and_locks()
{
    check(auto_frame_delay_max_ms(60.0) == 12, "60 Hz goes up to 12 ms");
    check(auto_frame_delay_max_ms(120.0) == 6, "120 Hz goes up to 6 ms");
    check(auto_frame_delay_max_ms(0.0) == 0, "unknown refresh rate stays at 0");
    check(auto_frame_delay_max_ms(1.0) == 31, "and a very slow one has an end");

    AutoFrameDelay delay = {};
    double locked_at = play_auto_delay(&delay, 8, 300.0);
    std::printf("auto delay, budget 8 ms from 0: locked at %u ms after %.1f s\n", delay.delay_ms, locked_at);
    check(delay.locked && delay.delay_ms == 7, "it locks 1 ms under the longest that works");
    check(locked_at > 30.0 && locked_at < 70.0, "in about a minute");
    auto_frame_delay_interrupt(&delay);
    check(delay.locked && delay.delay_ms == 7, "locked: an interruption changes nothing");

    auto_frame_delay_reset(&delay);
    play_auto_delay(&delay, 100, 300.0);
    check(delay.locked && delay.delay_ms == MOST_USED_MS, "a fast machine gets the most the display allows, less the margin");
    auto_frame_delay_reset(&delay);
    play_auto_delay(&delay, 0, 300.0);
    check(delay.locked && delay.delay_ms == 0, "one that sustains none gets 0");
}

static void test_auto_delay_hiccups()
{
    // A miss now and then, and the game's own start, say nothing about the delay.
    AutoFrameDelay delay = {};
    for (int frame = 0; frame < 60 * 4; frame++)
    {
        auto_frame_delay_update(&delay, true, PERIOD, MAX_MS, MARGIN_MS);
    }
    check(delay.delay_ms == 0 && delay.failed == 0, "misses during the warm-up are ignored");
    for (int frame = 0; frame < 60 * 120 && !delay.locked; frame++)
    {
        auto_frame_delay_update(&delay, frame % 90 == 0 || delay.delay_ms > 8, PERIOD, MAX_MS, MARGIN_MS);
    }
    check(delay.locked && delay.delay_ms == 7, "misses now and then don't change what it finds");

    // One bad moment on the way up: 0 until it passes, then the same delay again.
    auto_frame_delay_reset(&delay);
    while (delay.delay_ms < 4)
    {
        auto_frame_delay_update(&delay, false, PERIOD, MAX_MS, MARGIN_MS);
    }
    for (int frame = 0; frame < 60 * 2 && delay.delay_ms == 4; frame++)
    {
        auto_frame_delay_update(&delay, true, PERIOD, MAX_MS, MARGIN_MS);
    }
    check(delay.delay_ms == 0 && delay.recovering && delay.resume_ms == 4, "a bad moment puts it at 0");
    for (int frame = 0; frame < 60 * 10; frame++)
    {
        auto_frame_delay_update(&delay, true, PERIOD, MAX_MS, MARGIN_MS);
    }
    check(delay.delay_ms == 0 && delay.resume_ms == 4, "for as long as it lasts");
    play_auto_delay(&delay, 8, 300.0);
    check(delay.locked && delay.delay_ms == 7, "and the search goes on past it");
}

// Too long a delay starts misses that go on at every shorter one until it's 0
// (an Orange Pi, 2026-12-19: it ended at 1 ms).
static void test_auto_delay_misses_that_go_on()
{
    AutoFrameDelay delay = {};
    bool stuck = false;
    for (int frame = 0; frame < 60 * 300 && !delay.locked; frame++)
    {
        stuck = delay.delay_ms > 8 || (stuck && delay.delay_ms > 0);
        auto_frame_delay_update(&delay, stuck, PERIOD, MAX_MS, MARGIN_MS);
    }
    check(delay.locked && delay.delay_ms == 7, "the shorter delays don't get the blame");

    // One at the limit does well for a few seconds at a time.
    auto_frame_delay_reset(&delay);
    for (int frame = 0; frame < 60 * 300 && !delay.locked; frame++)
    {
        bool bad = delay.delay_ms > 10 || (delay.delay_ms > 8 && frame % 480 < 120);
        auto_frame_delay_update(&delay, bad, PERIOD, MAX_MS, MARGIN_MS);
    }
    std::printf("auto delay, 9 and 10 ms failing 2 s in 8: locked at %u ms\n", delay.delay_ms);
    check(delay.locked && delay.delay_ms >= 7 && delay.delay_ms <= 8, "one that only works for a while isn't kept");
}

static void test_auto_delay_interrupted_and_restored()
{
    AutoFrameDelay delay = {};
    play_auto_delay(&delay, 100, 6.0);
    uint32_t before = delay.delay_ms;
    for (int round = 0; round < 60; round++)
    {
        play_auto_delay(&delay, 100, 2.0);      // 2 s of play...
        auto_frame_delay_interrupt(&delay);     // ...then the menu opens
    }
    check(!delay.locked && delay.delay_ms == before, "interrupted steps change nothing");
    for (int frame = 0; frame < 600; frame++)   // another window has focus: interrupted on every loop
    {
        auto_frame_delay_interrupt(&delay);
        auto_frame_delay_update(&delay, true, PERIOD, MAX_MS, MARGIN_MS);
    }
    check(delay.delay_ms == before && delay.failed == 0, "nor do misses while something else has focus");

    auto_frame_delay_restore(&delay, 9);
    auto_frame_delay_update(&delay, true, PERIOD, MAX_MS, MARGIN_MS);
    check(delay.started && delay.locked && delay.delay_ms == 9, "a restored value is locked at once, and stays");
    auto_frame_delay_reset(&delay);
    check(auto_frame_delay_update(&delay, true, 0.0, MAX_MS, MARGIN_MS) == 0 && !delay.locked, "searching again starts from 0");
}

// Locked, then the picture gets heavier (a shader, a scene).
static void test_auto_delay_goes_stale()
{
    AutoFrameDelay delay = {};
    play_auto_delay(&delay, 8, 300.0);
    for (int frame = 0; frame < 60 * 120; frame++)
    {
        auto_frame_delay_update(&delay, frame % 90 == 0 || frame % 1800 < 240, PERIOD, MAX_MS, MARGIN_MS);   // 4 bad seconds every 30
    }
    check(delay.locked && delay.delay_ms == 7, "locked: misses now and then, or a few bad seconds, change nothing");

    double seconds = 0.0;
    double missing = 0.0;
    while (delay.locked && seconds < 300.0)
    {
        bool missed = delay.delay_ms > 4;
        auto_frame_delay_update(&delay, missed, PERIOD, MAX_MS, MARGIN_MS);
        seconds += PERIOD;
        missing += missed ? PERIOD : 0.0;
    }
    std::printf("auto delay, a heavier picture: searches again after %.0f s, %.0f of them missing frames\n", seconds, missing);
    check(!delay.locked && delay.delay_ms == 0 && seconds > 60.0 && seconds < 180.0, "failing every time it goes back: it searches again");
    check(missing < 45.0, "most of the wait is at 0, which works");
    play_auto_delay(&delay, 4, 300.0);
    check(delay.locked && delay.delay_ms == 3, "and it finds what the heavier picture allows");
    check(!auto_frame_delay_worth_keeping(&delay), "not kept yet: the one from before may still be good");
    for (int frame = 0; frame < 60 * 400; frame++)
    {
        auto_frame_delay_update(&delay, delay.delay_ms > 4, PERIOD, MAX_MS, MARGIN_MS);
    }
    check(delay.locked && delay.found_ms == 3 && auto_frame_delay_worth_keeping(&delay), "tried once more, it isn't: kept");

    auto_frame_delay_restore(&delay, 0);
    for (int frame = 0; frame < 60 * 60; frame++)
    {
        auto_frame_delay_update(&delay, true, PERIOD, MAX_MS, MARGIN_MS);
    }
    check(delay.locked && delay.delay_ms == 0, "at 0 the misses aren't the delay's: it stays");
}

// The machine does something else for a while (Andrés's PC, 2026-12-20).
static void test_auto_delay_passing_load()
{
    // `load` seconds that miss frames at any delay: the same one after, with no search.
    const double LOADS[] = {5.0, 12.0, 40.0, 300.0};
    for (double load : LOADS)
    {
        AutoFrameDelay delay = {};
        auto_frame_delay_restore(&delay, MOST_USED_MS);
        bool searched = false;
        double back = 0.0;
        for (double seconds = 0.0; seconds < load + 120.0; seconds += PERIOD)
        {
            auto_frame_delay_update(&delay, seconds < load, PERIOD, MAX_MS, MARGIN_MS);
            searched = searched || !delay.locked;
            back = delay.delay_ms == MOST_USED_MS ? back : seconds;
        }
        std::printf("auto delay, %.0f s of load: the same delay again %.0f s after it\n", load, back > load ? back - load : 0.0);
        check(!searched && delay.delay_ms == MOST_USED_MS && back < load + 15.0, "a load that passes: no search, the same delay");
    }

    // One that leaves room for no delay, for longer than it waits: it searches
    // and ends low, and gets the old one back by itself.
    AutoFrameDelay delay = {};
    auto_frame_delay_restore(&delay, MOST_USED_MS);
    bool kept_low = false;
    uint32_t lowest = MOST_USED_MS;
    for (double seconds = 0.0; seconds < 900.0; seconds += PERIOD)
    {
        auto_frame_delay_update(&delay, seconds < 240.0 && delay.delay_ms > 0, PERIOD, MAX_MS, MARGIN_MS);
        lowest = delay.locked && delay.found_ms < lowest ? delay.found_ms : lowest;
        kept_low = kept_low || (auto_frame_delay_worth_keeping(&delay) && delay.found_ms < MOST_USED_MS);
    }
    check(lowest == 0 && delay.locked && delay.delay_ms == MOST_USED_MS, "a long load: low, then the old delay again");
    check(!kept_low, "and the low one was never kept for the next time");
}

// Busy while the game starts, so it finds 0 (Andrés, 2026-12-20).
// The margin (FRAME DELAY MARGIN): under what works, wherever the limit is.
static void test_auto_delay_margin()
{
    struct MarginCase
    {
        uint32_t budget_ms;
        uint32_t margin_ms;
        uint32_t used_ms;
    };
    static const MarginCase CASES[] = {
        {100, 2, 10}, {100, 0, 12}, {8, 2, 6}, {8, 0, 8}, {2, 4, 1}, {0, 2, 0},
    };
    for (const MarginCase& one : CASES)
    {
        AutoFrameDelay delay = {};
        uint32_t tried = 0;
        for (int frame = 0; frame < 60 * 300 && !delay.locked; frame++)
        {
            auto_frame_delay_update(&delay, delay.delay_ms > one.budget_ms, PERIOD, MAX_MS, one.margin_ms);
            tried = delay.delay_ms > tried ? delay.delay_ms : tried;
        }
        std::printf("auto delay, limit %u ms, margin %u: %u ms\n", one.budget_ms, one.margin_ms, delay.delay_ms);
        check(delay.locked && delay.delay_ms == one.used_ms, "the margin under the longest that works");
        check(one.budget_ms < MAX_MS || tried == MAX_MS, "the most the display allows is tried all the same");
    }
}

static void test_auto_delay_zero_is_not_final()
{
    AutoFrameDelay delay = {};
    double seconds = 0.0;
    while (!delay.locked && seconds < 120.0)
    {
        auto_frame_delay_update(&delay, delay.delay_ms > 0, PERIOD, MAX_MS, MARGIN_MS);
        seconds += PERIOD;
    }
    check(delay.locked && delay.found_ms == 0 && !auto_frame_delay_worth_keeping(&delay), "busy: 0, not kept for the next time");
    double quiet = 0.0;
    while (!(delay.locked && delay.found_ms > 0) && quiet < 600.0)
    {
        auto_frame_delay_update(&delay, delay.delay_ms > 8, PERIOD, MAX_MS, MARGIN_MS);
        quiet += PERIOD;
    }
    std::printf("auto delay, 0 found while busy: %u ms after %.0f s of quiet\n", delay.found_ms, quiet);
    check(delay.found_ms == 7 && quiet < 180.0, "it looks again by itself and finds the real one");

    // A machine that really sustains none looks less and less often.
    auto_frame_delay_reset(&delay);
    uint32_t searches = 0;
    double missing = 0.0;
    for (seconds = 0.0; seconds < 3600.0; seconds += PERIOD)
    {
        bool was_locked = delay.locked;
        bool missed = delay.delay_ms > 0;
        auto_frame_delay_update(&delay, missed, PERIOD, MAX_MS, MARGIN_MS);
        searches += was_locked && !delay.locked ? 1u : 0u;
        missing += missed ? PERIOD : 0.0;
    }
    std::printf("auto delay, no delay possible: %u searches and %.0f s missing frames in an hour\n", searches, missing);
    check(searches <= 6 && missing < 30.0, "0 for real: hardly noticed");
}

// Feeds loop intervals (in periods) to frame_timing_measure_at and returns
// the extra frames asked for in total.
static uint32_t run_loops(FrameTiming* timing, const double* intervals, int count, uint64_t* now)
{
    uint32_t extra = 0;
    for (int i = 0; i < count; i++)
    {
        *now += static_cast<uint64_t>(intervals[i] * PERIOD * 1e9);
        frame_timing_measure_at(timing, true, *now);
        extra += timing->catch_up_frames;
    }
    return extra;
}

static FrameTiming vsync_timing(bool catch_up)
{
    FrameTiming timing = {};
    timing.effective = TimingMode::vsync;
    timing.display_hz = 60.0;
    timing.catch_up = catch_up;
    return timing;
}

// Exact timing in a loop slower than the core (the browser's, at a phone's
// 48 Hz): every frame due runs, so the core keeps its own rate; a faster
// loop (120 Hz) runs no extra ones.
static uint32_t exact_frames_in(double loop_hz, double seconds, uint32_t* extras)
{
    FrameTiming timing = {};
    frame_timing_update(&timing, true, 59.73, 0.0, false);   // no display rate: Exact
    uint64_t now = 1000000000ull;
    timing.next_frame_ns = now;
    uint32_t frames = 0;
    *extras = 0;
    uint64_t loop_ns = static_cast<uint64_t>(1e9 / loop_hz);
    for (uint64_t t = 0; t < static_cast<uint64_t>(seconds * 1e9); t += loop_ns)
    {
        frame_timing_measure_at(&timing, true, now + t);
        if (frame_timing_frame_due_at(&timing, now + t))
        {
            frames += 1 + timing.catch_up_frames;
            *extras += timing.catch_up_frames;
        }
    }
    return frames;
}

static void test_exact_slow_loop()
{
    uint32_t extras = 0;
    uint32_t slow = exact_frames_in(48.0, 10.0, &extras);
    check(slow >= 595 && slow <= 599, "Exact in a 48 Hz loop: the core still runs at 59.73");
    check(extras > 0, "...with extra frames in some loops");
    uint32_t fast = exact_frames_in(120.0, 10.0, &extras);
    check(fast >= 595 && fast <= 599, "Exact in a 120 Hz loop: 59.73 too");
    check(extras == 0, "...and never an extra frame");
}

static void test_catch_up()
{
    uint64_t now = 1000000000ull;
    FrameTiming timing = vsync_timing(true);
    double steady[600];
    for (int i = 0; i < 600; i++)
    {
        steady[i] = (i % 2 == 0) ? 0.6 : 1.4;   // jitter, steady on average
    }
    uint32_t extra = run_loops(&timing, steady, 600, &now);
    check(extra == 0, "jitter alone asks for no extra frames");
    check(timing.missed_total == 0, "jitter alone misses no refresh");

    double stall[] = {1.0, 3.0, 1.0, 1.0};   // one loop of 3 periods: 2 refreshes lost
    extra = run_loops(&timing, stall, 4, &now);
    std::printf("catch-up: a 3-period loop -> %u extra frames, missed %llu\n", extra,
                static_cast<unsigned long long>(timing.missed_total));
    check(extra == 2, "a loop of 3 periods asks for the 2 frames it lost");
    check(timing.missed_total == 1, "and counts one missed loop");

    // A refresh lost spread over loops (1.0, 1.4, 1.0, 1.4...: no loop reaches
    // 1.5 periods, but the core frames fall 0.2 periods behind per loop):
    // counted as missed, and caught up.
    uint64_t missed_before = timing.missed_total;
    double spread[100];
    for (int i = 0; i < 100; i++)
    {
        spread[i] = (i % 2 == 0) ? 1.0 : 1.4;
    }
    extra = run_loops(&timing, spread, 100, &now);
    uint64_t spread_missed = timing.missed_total - missed_before;
    std::printf("catch-up: loops of 1.0 / 1.4 periods for 100 loops -> %llu missed, %u extra frames\n",
                static_cast<unsigned long long>(spread_missed), extra);
    check(spread_missed >= 15 && spread_missed <= 21, "a refresh lost over several loops is counted as missed");
    check(extra == spread_missed, "and each one is caught up");

    double long_stall[] = {10.0, 1.0, 1.0, 1.0, 1.0};
    extra = run_loops(&timing, long_stall, 5, &now);
    check(extra <= FRAME_TIMING_MAX_CATCH_UP + 1, "a long stall isn't replayed");

    // A display a little faster than measured (0.1%) for 10 minutes: no
    // extra frames from the error adding up.
    static double drift[36000];
    for (int i = 0; i < 36000; i++)
    {
        drift[i] = 1.001;
    }
    extra = run_loops(&timing, drift, 36000, &now);
    check(extra == 0, "a small steady error doesn't add up into extra frames");

    FrameTiming off = vsync_timing(false);
    extra = run_loops(&off, stall, 4, &now);
    check(extra == 0 && off.missed_total == 1, "catch-up off: misses counted, no extra frames");

    frame_timing_measure_at(&timing, false, now + 1000000000ull);
    check(timing.last_loop_ns == 0 && timing.behind_ns == 0.0, "no frames running restarts the measurement");
}

// Vsync that doesn't pace (a driver override presenting without waiting):
// many short loops in a row switch Vsync to Exact; jitter and the swapchain's
// queue filling up at the start don't.
static void test_vsync_unpaced()
{
    uint64_t now = 1000000000ull;
    FrameTiming timing = vsync_timing(true);
    frame_timing_measure_at(&timing, true, now);   // first loop: starts the measurement

    double start[8] = {0.05, 0.05, 0.05, 1.0, 1.0, 1.0, 1.0, 1.0};   // queue filling, then paced
    run_loops(&timing, start, 8, &now);
    double jitter[600];
    for (int i = 0; i < 600; i++)
    {
        jitter[i] = i % 2 == 0 ? 0.45 : 1.55;   // short loops, but never two in a row
    }
    run_loops(&timing, jitter, 600, &now);
    check(!timing.vsync_unpaced, "paced vsync with jitter isn't taken for unpaced");

    double almost[FRAME_TIMING_UNPACED_LOOPS];
    for (uint32_t i = 0; i < FRAME_TIMING_UNPACED_LOOPS; i++)
    {
        almost[i] = i + 1 == FRAME_TIMING_UNPACED_LOOPS ? 1.0 : 0.06;
    }
    run_loops(&timing, almost, static_cast<int>(FRAME_TIMING_UNPACED_LOOPS), &now);
    check(!timing.vsync_unpaced, "short loops broken by a paced one don't count");

    double fast[FRAME_TIMING_UNPACED_LOOPS];
    for (uint32_t i = 0; i < FRAME_TIMING_UNPACED_LOOPS; i++)
    {
        fast[i] = 0.06;   // ~1000 loops a second on 60 Hz
    }
    run_loops(&timing, fast, static_cast<int>(FRAME_TIMING_UNPACED_LOOPS), &now);
    check(timing.vsync_unpaced, "unpaced vsync is detected");

    frame_timing_update(&timing, true, 60.0, 60.0, false);
    check(timing.effective == TimingMode::exact && timing.fell_back, "unpaced vsync falls back to Exact");
    frame_timing_update(&timing, false, 0.0, 60.0, false);
    check(timing.effective == TimingMode::vsync, "no core running: vsync (nothing to pace)");
    frame_timing_update(&timing, true, 60.0, 60.0, false);
    check(timing.effective == TimingMode::exact, "the next core stays on Exact");
}

int main()
{
    test_auto_delay_climbs_and_locks();
    test_auto_delay_hiccups();
    test_auto_delay_misses_that_go_on();
    test_auto_delay_interrupted_and_restored();
    test_auto_delay_goes_stale();
    test_auto_delay_passing_load();
    test_auto_delay_zero_is_not_final();
    test_auto_delay_margin();
    test_catch_up();
    test_exact_slow_loop();
    test_vsync_unpaced();
    if (g_failures == 0)
    {
        std::printf("frame delay: all checks passed\n");
        return 0;
    }
    std::printf("frame delay: %d check(s) failed\n", g_failures);
    return 1;
}
