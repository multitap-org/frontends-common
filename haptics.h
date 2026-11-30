#pragma once

// VIBRATE ON PRESS (the touch pads of piccoletto and piccolo): a short buzz
// from the phone's vibrator (SDL lists it as a haptic device on Android; in a
// browser, the Vibration API). On the desktop there's none: nothing happens.

#include <cstdint>

struct SDL_Haptic;

struct Haptics
{
    SDL_Haptic* device = nullptr;
};

// Opens the vibrator if there is one (logs and carries on without it).
void haptics_open(Haptics* haptics);
void haptics_close(Haptics* haptics);

// How long one buzz lasts (web/multitap-pad.js has the same number for its own touch pad).
constexpr uint32_t HAPTICS_BUZZ_MS = 20;

// One short buzz.
void haptics_buzz(const Haptics* haptics);
