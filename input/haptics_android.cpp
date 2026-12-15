// haptics on Android: the phone's vibrator, which SDL lists as a haptic
// device. (The browser's is in haptics_web.cpp; elsewhere haptics_none.cpp.)

#include "haptics.h"

#include <SDL3/SDL.h>

constexpr float BUZZ_STRENGTH = 0.6f;

void haptics_open(Haptics* haptics)
{
    if (!SDL_InitSubSystem(SDL_INIT_HAPTIC))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "No haptics: %s", SDL_GetError());
        return;
    }
    int count = 0;
    SDL_HapticID* ids = SDL_GetHaptics(&count);
    if (ids != nullptr && count > 0)
    {
        haptics->device = SDL_OpenHaptic(ids[0]);
    }
    SDL_free(ids);
    if (haptics->device == nullptr || !SDL_InitHapticRumble(haptics->device))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "No vibrator: VIBRATE ON PRESS does nothing (%s)", SDL_GetError());
        haptics_close(haptics);
        return;
    }
    SDL_Log("Vibrator: %s", SDL_GetHapticName(haptics->device));
}

void haptics_close(Haptics* haptics)
{
    if (haptics->device != nullptr)
    {
        SDL_CloseHaptic(haptics->device);
        haptics->device = nullptr;
    }
}

void haptics_buzz(const Haptics* haptics)
{
    if (haptics->device != nullptr)
    {
        SDL_PlayHapticRumble(haptics->device, BUZZ_STRENGTH, HAPTICS_BUZZ_MS);
    }
}

void haptics_play(const Haptics* haptics, const HapticsStep* step)
{
    if (haptics->device == nullptr || step->kind == HapticsStepKind::none)
    {
        return;
    }
    if (step->kind == HapticsStepKind::stop)
    {
        SDL_StopHapticRumble(haptics->device);
        return;
    }
    // SDL's Android rumble is VibrationEffect.createOneShot(length, strength
    // * 255) from Android 8: each call replaces the one playing, so the
    // pulse's steps join into one vibration whose strength changes. Before
    // Android 8, or a vibrator without strength control, it plays at the
    // vibrator's one strength.
    SDL_PlayHapticRumble(haptics->device, step->strength, step->length_ms);
}
