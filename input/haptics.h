#pragma once

// VIBRATE ON PRESS (the touch pads of piccoletto and piccolo): the phone's
// vibrator (SDL lists it as a haptic device on Android; in a browser, the
// Vibration API). On the desktop there's none: nothing happens.
//
// Four feels (Andrés, 2026-12-06 / 12-15 / 12-20), so the thumb knows what the pad
// did without looking:
//   - a press: one short buzz (haptics_buzz);
//   - a button that stays held, the d-pad above all: a light tick every so
//     often, so it's felt that it's still pressed (haptics_keep);
//   - a slide onto another button: two sharp ticks (haptics_cross);
//   - a button held by SLIDE GRACE (retroui's pad_grace.h): a continuous
//     vibration that swells and fades, like a pulse, while it lasts
//     (haptics_hold). Not a tick every so often: one vibration, its strength
//     going round a wave (haptics_pulse_strength).
// The ticks' second half, the held ticks and the pulse are played by haptics_update, every
// frame. Their timing is haptics_next's (no device: testable); the
// platform's file only plays a strength for a time, or stops.

#include <cstdint>

struct SDL_Haptic;

struct Haptics
{
    SDL_Haptic* device = nullptr;
    // haptics_next's state.
    bool     holding = false;            // haptics_hold on: the pulse plays
    bool     pulse_playing = false;      // a pulse step was played and not stopped yet
    uint64_t hold_start_ms = 0;          // the wave's start
    uint64_t next_pulse_ms = 0;          // the next step
    bool     second_tick = false;        // haptics_cross's second tick is due
    uint64_t second_tick_ms = 0;
    bool     keeping = false;            // haptics_keep on: a finger holds a button
    uint64_t next_keep_ms = 0;           // its next tick
    uint64_t quiet_until_ms = 0;         // the ticks play: the pulse waits until then
};

// Opens the vibrator if there is one (logs and carries on without it).
void haptics_open(Haptics* haptics);
void haptics_close(Haptics* haptics);

// How long one buzz lasts (web/multitap-pad.js has the same number for its own touch pad).
constexpr uint32_t HAPTICS_BUZZ_MS = 20;

// A crossing's two ticks: full strength, this long each, this far apart
// (start to start). Shorter and stronger than a buzz, and two of them, so
// they feel different even on a vibrator without strength control.
constexpr uint32_t HAPTICS_TICK_MS = 12;
constexpr uint32_t HAPTICS_TICK_GAP_MS = 50;

// The pulse: its strength goes from LOW up to HIGH and back once a PERIOD
// (a cosine wave), set anew every STEP, each step playing for twice that so a
// late frame leaves no gap (the next step replaces it). LOW isn't 0: it's
// one continuous vibration. On a vibrator without strength control it is
// one steady vibration.
constexpr float    HAPTICS_PULSE_LOW = 0.2f;
constexpr float    HAPTICS_PULSE_HIGH = 0.9f;
constexpr uint32_t HAPTICS_PULSE_PERIOD_MS = 160;
constexpr uint32_t HAPTICS_PULSE_STEP_MS = 40;

// A held button's ticks: this far apart, the first one this long after the
// last press. Weaker than the press's buzz, since they go on for as long as
// the button is held; as long, or a small motor wouldn't get going.
constexpr float    HAPTICS_KEEP_STRENGTH = 0.4f;
constexpr uint32_t HAPTICS_KEEP_MS = 20;
constexpr uint32_t HAPTICS_KEEP_PERIOD_MS = 300;

// One short buzz.
void haptics_buzz(const Haptics* haptics);

// A slide onto another button: the first tick now, the second from
// haptics_update. A pulse waits until both are played.
void haptics_cross(Haptics* haptics, uint64_t now_ms);

// Whether a button is held by SLIDE GRACE: the pulse starts when this turns
// true and stops when it turns false. Call it every frame.
void haptics_hold(Haptics* haptics, bool held, uint64_t now_ms);

// Whether a finger holds a button: its ticks go on while this is true.
// `pressed`: one was pressed (or slid onto) this frame, so they count from now.
// Call it every frame. They give way to haptics_hold's pulse.
void haptics_keep(Haptics* haptics, bool held, bool pressed, uint64_t now_ms);

// Every frame, after haptics_cross / haptics_hold / haptics_keep: plays what is due.
void haptics_update(Haptics* haptics, uint64_t now_ms);

// --- The timing (haptics.cpp, no device) -------------------------------------

enum class HapticsStepKind
{
    none,
    play,   // `strength` (0..1) for `length_ms`, replacing what plays
    stop,
};

struct HapticsStep
{
    HapticsStepKind kind = HapticsStepKind::none;
    float           strength = 0.0f;
    uint32_t        length_ms = 0;
};

// The pulse's strength `elapsed_ms` after it started: LOW at the start, HIGH
// half a period later.
float haptics_pulse_strength(uint64_t elapsed_ms);

// haptics_cross's first tick (and its second scheduled).
HapticsStep haptics_cross_step(Haptics* haptics, uint64_t now_ms);

// haptics_hold's change: a stop when the pulse ends, else none.
HapticsStep haptics_hold_step(Haptics* haptics, bool held, uint64_t now_ms);

// What is due at `now_ms`: the second tick, a pulse step, a held button's tick, or nothing.
HapticsStep haptics_next(Haptics* haptics, uint64_t now_ms);

// --- The platform's file -------------------------------------------------------

// Plays a step on the vibrator (nothing without one).
void haptics_play(const Haptics* haptics, const HapticsStep* step);
