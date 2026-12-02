#pragma once

// Holding a button for a while as its own action (piccoletto: hold START for
// the quick menu, hold BACK for HOME; piccolo's HOLD START TO REMAP card and
// its pairing window). Plain timing on a held / not held signal, no devices: the frontend
// says each frame whether the button is down.

#include <cstdint>

// A long press of a button that means something in the UI, the ones with a
// fixed time (1 s, Andrés, 2026-12-02): piccolo's hold START to remap, hold to
// pair and hold A to save into a slot; piccoletto's hold BACK for HOME and START
// for the quick menu. Not the times that are the user's: a control held to be
// taken as a binding (InputSettings::hold_ms), piccolo's hold to close a window.
constexpr uint64_t INPUT_LONG_PRESS_MS = 1000;

struct InputHold
{
    uint64_t since_ms = 0;       // held since (0: not held)
    bool     fired    = false;   // it fired: nothing more until it's let go
};

// Every frame: true once, on the frame the button has been held `hold_ms`;
// then false until it's let go (and held again).
bool input_hold_update(InputHold* hold, bool held, uint64_t now_ms, uint64_t hold_ms);

// It fired and hasn't been let go since: a press seen now is still that hold
// (e.g. the BACK that just left a screen), not a new one.
bool input_hold_fired(const InputHold* hold);

// Forget it (the frontend stopped watching this button).
void input_hold_reset(InputHold* hold);
