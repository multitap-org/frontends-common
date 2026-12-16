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

#include <cstdint>

#include "screen_effect_params.h"

constexpr uint64_t SCREEN_EFFECT_CONNECTING_MS = 2400;
constexpr uint64_t SCREEN_EFFECT_TUNING_MS = 1800;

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
