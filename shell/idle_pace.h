#pragma once

// A loop with no game frame to make never runs faster than the display:
// piccolo's with no game, paused or minimized (its main.cpp: idle_pace),
// and every one of piccoletto's (it runs no game). Vsync's present should
// already hold it there, but a present that doesn't wait (MAILBOX or
// IMMEDIATE under TIMING EXACT, or a driver panel forcing vsync off) would
// spin the GPU: on Windows piccolo's start screen ran at 2000 FPS with coil
// whine (Andrés, 2026-12-16), and piccoletto maximized whined too
// (2026-12-18). So a timer, whatever the timing mode or present mode.

#include <cstdint>

// The display's refresh to pace at: `display_hz` when it is believable, else 60.
inline double idle_pace_hz(double display_hz)
{
    return display_hz >= 24.0 && display_hz <= 500.0 ? display_hz : 60.0;
}

// The shortest loop allowed: a tenth short of the refresh, so a present that
// does wait for vsync is never pushed past its refresh by this sleep.
inline uint64_t idle_pace_period_ns(double display_hz)
{
    return static_cast<uint64_t>(0.9e9 / idle_pace_hz(display_hz));
}

// How long to sleep at `now_ns` after an idle loop that ended at
// `last_end_ns` (0: none before, no sleep).
inline uint64_t idle_pace_sleep_ns(uint64_t last_end_ns, uint64_t now_ns, double display_hz)
{
    if (last_end_ns == 0)
    {
        return 0;
    }
    uint64_t due = last_end_ns + idle_pace_period_ns(display_hz);
    return now_ns < due ? due - now_ns : 0;
}
