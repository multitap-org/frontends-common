#pragma once

// An analog signal's screen effects (Andrés, 2026-12-08): what a link
// console plays when it starts streaming to a device away and when its
// picture comes back, on piccolo's view of it and on the device. Pure CPU,
// no clock: the caller passes the time since the effect started and draws
// the knobs (screen_effect_params.h) with the screen effect pass.
//
//   CONNECTING  white noise over the picture (it still shows) and a VHS
//               tracking bar that fills up from the left, CONNECTING on it,
//               then goes down and off. 2.4 s.
//   TUNING      the picture rolls like an analog TV finding the signal,
//               then settles. 1.8 s.
//
//   CONNECTING, held (Andrés, 2026-12-17): a session that went silent (no
//               word from the other side for a second; multitap-net's
//               NET_SESSION_*) keeps trying for a while. CONNECTING comes in
//               as above and stays: the noise, and the tracking bar in the
//               middle, its fill running down as the wait runs out (the
//               countdown; its seconds are screen_effect_seconds_left, for
//               the caption). When the other side answers again, the bar
//               goes down and off as CONNECTING's own end does
//               (screen_effect_connecting_release_at).

#include <cstdint>

#include "screen_effect_params.h"

constexpr uint64_t SCREEN_EFFECT_CONNECTING_MS = 2400;
constexpr uint64_t SCREEN_EFFECT_TUNING_MS = 1800;
// STATIC: a short burst of white noise over the picture, no bar and no roll
// (a device joined a console that stays on piccolo's screen).
constexpr uint64_t SCREEN_EFFECT_STATIC_MS = 1000;

// CONNECTING's caption, on the tracking bar: its middle (0..1 of the
// picture's height from the top) and its opacity (0 = none).
struct ScreenEffectCaption
{
    float y     = 0.5f;
    float alpha = 0.0f;
};

// Each one `ms` after it started, merged into `params` (the stronger noise
// wins; the bar, roll and seed are set). False once it has finished (the
// knobs and the caption then at rest).
bool screen_effect_connecting_at(uint64_t ms, ScreenEffectParams* params, ScreenEffectCaption* caption);
bool screen_effect_tuning_at(uint64_t ms, ScreenEffectParams* params);
bool screen_effect_static_at(uint64_t ms, ScreenEffectParams* params);

// CONNECTING held, `ms` after it was shown, `limit_ms` the whole wait (the
// bar's fill runs from full at 0 to empty at `limit_ms`). Always on.
void screen_effect_connecting_held_at(uint64_t ms, uint64_t limit_ms, ScreenEffectParams* params,
                                      ScreenEffectCaption* caption);
// Its end once the other side answered, `ms` after that. False once it has
// finished. `fill`: the bar's fill when it was let go.
bool screen_effect_connecting_release_at(uint64_t ms, float fill, ScreenEffectParams* params,
                                         ScreenEffectCaption* caption);
// The countdown's seconds left (rounded up) when `elapsed_ms` of `limit_ms`
// have gone; 0 at the end.
uint32_t screen_effect_seconds_left(uint64_t elapsed_ms, uint64_t limit_ms);
