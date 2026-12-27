#pragma once

// The VHS look of CONNECTING, SIGNAL BACK, RECONNECTING, REWIND, FAST FORWARD
// and SLOW MOTION (Andrés, 2026-12-18; piccolo-agents docs/mockups/vhs-tracking).
// Pure CPU, no clock: the caller passes the time, draws the knobs
// (vhs_params.h) on the picture and the words over everything
// (retroui's vhs_osd.h).
//
//   CONNECTING    a device starts playing a console: white noise, a bright
//                 band drifting down at a random speed, a TV's color bars now
//                 and then, the color running a little. 5 s.
//   SIGNAL BACK   the same, when the picture comes back to piccolo.
//   RECONNECTING  the same, for as long as the other side is silent.
//   REWIND        a worn tape: the color runs, lines shake, parts slip.
//   FAST FORWARD  the same tape, softer (it may stay on for long).
//   SLOW MOTION   as FAST FORWARD, its torn line crossing slowly.
//   PLAY          the same as SLOW MOTION: a recording being watched (piccolo's DVR).

#include <cstdint>

#include "vhs_params.h"

constexpr uint64_t VHS_CONNECTING_MS = 5000;   // CONNECTING and SIGNAL BACK, all of it
constexpr uint64_t VHS_IN_MS = 300;
constexpr uint64_t VHS_OUT_MS = 500;

enum class VhsMode
{
    none,
    connecting,
    signal_back,
    reconnecting,
    rewind,
    fast_forward,
    slow_motion,
    play,
};

struct VhsEffect
{
    VhsMode  mode       = VhsMode::none;
    uint64_t start_ms   = 0;
    uint64_t last_ms    = 0;       // the last update
    bool     releasing  = false;   // a held one was let go: fading out
    uint64_t release_ms = 0;
    float    release_level = 0.0f; // how much of it there was then

    float level  = 0.0f;   // 0..1: how much of it shows now (the words' opacity too)
    // The tracking bar's marker, 0..1. CONNECTING and SIGNAL BACK move it
    // (looking for the signal, then the middle); for the others the caller
    // sets what it measures.
    float marker = 0.5f;

    // Its random life (all in ms since start_ms, parts of the picture).
    uint32_t random       = 1;
    float    marker_to    = 0.5f;
    uint64_t hop_ms       = 0;
    float    beam_y       = 0.0f;
    float    beam_speed   = 0.0f;   // heights a second; negative = back up
    float    beam_wanted  = 0.0f;
    uint64_t beam_turn_ms = 0;
    uint64_t bars_next_ms = 0;
    uint64_t bars_until_ms = 0;
    float    bars_seed    = 0.0f;
    float    strip_y[VHS_STRIPS]      = {};
    float    strip_height[VHS_STRIPS] = {};
    uint64_t fault_next_ms  = 0;
    uint64_t fault_until_ms = 0;
    float    fault_y      = 0.0f;
    float    fault_height = 0.0f;
    float    fault_push   = 0.0f;
    bool     fault_hue    = false;
};

// Starts `mode` from its beginning, whatever was playing.
void vhs_effect_start(VhsEffect* effect, VhsMode mode, uint64_t now_ms);

// Every frame, for the modes that last while something does (RECONNECTING,
// REWIND, FAST FORWARD, SLOW MOTION, PLAY): comes in when `held` starts, goes when it ends.
// Another mode playing is left alone when `held` is false.
void vhs_effect_hold(VhsEffect* effect, VhsMode mode, bool held, uint64_t now_ms);

// Ends it now, with no way out.
void vhs_effect_stop(VhsEffect* effect);

// This frame's knobs. False when nothing plays (the knobs at rest).
bool vhs_effect_update(VhsEffect* effect, uint64_t now_ms, VhsParams* params);

// A countdown's seconds left (rounded up) when `elapsed_ms` of `limit_ms`
// have gone; 0 at the end.
uint32_t vhs_seconds_left(uint64_t elapsed_ms, uint64_t limit_ms);
