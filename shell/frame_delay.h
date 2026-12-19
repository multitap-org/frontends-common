#pragma once

// Automatic frame delay (Andrés, 2026-12-19; it replaces the search from the
// top of 2026-11-14). Frame delay = wait this long after presenting before
// running the core, so input is read later; too long and the loop misses
// refreshes. AUTO finds, per game, the longest delay this machine sustains,
// then locks it:
//
//   1. a game starts at 0, and its first FRAME_DELAY_WARMUP_SECONDS of play
//      don't count: they stall on their own (the core starting, textures,
//      GameMode switching the governor);
//   2. each step that goes well raises it 1 ms, up to the most the display
//      allows (FRAME_DELAY_MAX_FRACTION of a refresh: 12 ms at 60 Hz);
//   3. FRAME_DELAY_BAD_MISSES missed refreshes (frame_timing.h) within a step
//      are a failure. Fewer are a hiccup of the system's (a window opening, a
//      screenshot) and count for nothing;
//   4. after any failure it plays at 0 until a step goes well. Frames can keep
//      going missing for long after the delay that started it: going down 1 ms
//      at a time, every delay on the way got the blame (12 to 1 on an Orange
//      Pi that had held 9 a moment before);
//   5. a delay that failed is tried once more, since a longer hiccup looks
//      the same, and for FRAME_DELAY_RETRY_SECONDS: one at the very limit
//      does well for a few. When it fails again the search ends, 1 ms under
//      the last delay that worked;
//   6. FRAME_DELAY_HOLD_SECONDS there without a failure lock it. A failure
//      lowers it 1 ms more;
//   7. once locked it's still watched: FRAME_DELAY_STALE_STEPS failed steps in
//      a row (a heavier shader or scene, a bigger window) start the search
//      again from 0. Not when it's 0: those misses aren't the delay's.
//
// It searched from the top before, and every single miss lowered it: it went
// past delays that worked and ended at 0, with no way up (an Orange Pi that
// holds 8 ms by hand).
//
// After each change FRAME_DELAY_SETTLE_SECONDS aren't judged: the misses in
// them belong to the delay before. A pause, the menu or another window having
// focus start the step over (auto_frame_delay_interrupt).
//
// Only missed refreshes are looked at, which every machine can measure, not
// when frames reach the screen (needs present wait, not on every GPU or
// surface). Each game searches again.
//
// The frontend keeps the locked value per game and starts there next time
// (auto_frame_delay_restore), with a way to search again. It also starts the
// search over when what draws the picture changes (shader, renderer): a
// lighter one misses nothing, so nothing here would notice.
//
// Pure math: the frontend feeds it once per loop where the delay applies.

#include <cstdint>

constexpr double   FRAME_DELAY_MAX_FRACTION   = 0.75;
constexpr double   FRAME_DELAY_WARMUP_SECONDS = 5.0;
constexpr double   FRAME_DELAY_SETTLE_SECONDS = 1.0;
constexpr double   FRAME_DELAY_STEP_SECONDS   = 3.0;    // with the settling
constexpr double   FRAME_DELAY_RETRY_SECONDS  = 10.0;
constexpr double   FRAME_DELAY_HOLD_SECONDS   = 15.0;
constexpr uint32_t FRAME_DELAY_BAD_MISSES     = 3;
constexpr uint32_t FRAME_DELAY_STALE_STEPS    = 3;

struct AutoFrameDelay
{
    bool     started        = false;   // the first update of a game was made
    uint32_t delay_ms       = 0;       // the delay to use now
    double   warmup_seconds = 0.0;     // play since the start, up to FRAME_DELAY_WARMUP_SECONDS
    double   step_seconds   = 0.0;     // uninterrupted play in this step
    uint32_t step_misses    = 0;       // in it, after settling
    uint32_t failed         = 0;       // bit n: a delay of n ms failed once
    bool     recovering     = false;   // at 0 after a failure, until a step goes well
    uint32_t resume_ms      = 0;       // the delay to go on with then
    bool     holding        = false;   // the search ended: making sure of this delay
    double   hold_seconds   = 0.0;     // of steps that went well since
    bool     locked         = false;   // found: kept while it goes well
    uint32_t stale_steps    = 0;       // failed steps in a row since it locked
};

// A new game: the next update starts from 0 again.
void auto_frame_delay_reset(AutoFrameDelay* delay);

// A value found before (kept by the frontend for this game): locked at once.
void auto_frame_delay_restore(AutoFrameDelay* delay, uint32_t delay_ms);

// The display's refresh rate -> the longest delay tried (ms, rounded down).
uint32_t auto_frame_delay_max_ms(double display_hz);

// Paused, menu open, window without focus, timing not Vsync...: the step
// starts over (the delay stays).
void auto_frame_delay_interrupt(AutoFrameDelay* delay);

// Once per loop where the delay applies. missed: this loop missed a refresh;
// elapsed_seconds: since the previous call (0 on the first); max_ms: from
// auto_frame_delay_max_ms. Returns the delay to use (ms). `locked` going back
// to false: the delay found before is no good any more, and it searches again.
uint32_t auto_frame_delay_update(AutoFrameDelay* delay, bool missed, double elapsed_seconds, uint32_t max_ms);
