// haptics in a browser: the Vibration API (Chrome on Android; elsewhere
// nothing). Nothing to open or close. (Android: haptics_android.cpp.)

#include "haptics.h"

#include <emscripten/html5.h>   // emscripten_vibrate: the browser's Vibration API

void haptics_open(Haptics* haptics)
{
    static_cast<void>(haptics);
}

void haptics_close(Haptics* haptics)
{
    static_cast<void>(haptics);
}

void haptics_buzz(const Haptics* haptics)
{
    static_cast<void>(haptics);
    emscripten_vibrate(static_cast<int>(HAPTICS_BUZZ_MS));
}

// The Vibration API only turns the vibrator on and off. A strength below
// full is played as on / off in slots this long (the on part the strength's
// share of it), which a vibrator's motor smooths into a weaker feel: the
// pulse's wave becomes slots that are more on, then less.
constexpr uint32_t WEB_SLOT_MS = 20;
constexpr int32_t WEB_MAX_SLOTS = 16;

void haptics_play(const Haptics* haptics, const HapticsStep* step)
{
    static_cast<void>(haptics);
    if (step->kind == HapticsStepKind::none)
    {
        return;
    }
    if (step->kind == HapticsStepKind::stop)
    {
        emscripten_vibrate(0);
        return;
    }
    if (step->strength >= 0.99f || step->length_ms < WEB_SLOT_MS)
    {
        emscripten_vibrate(static_cast<int>(step->length_ms));
        return;
    }
    uint32_t on = static_cast<uint32_t>(step->strength * static_cast<float>(WEB_SLOT_MS) + 0.5f);
    on = on < 1 ? 1 : on;
    int pattern[2 * WEB_MAX_SLOTS] = {};
    int32_t count = 0;
    for (uint32_t played = 0; played + WEB_SLOT_MS <= step->length_ms && count + 2 <= 2 * WEB_MAX_SLOTS;
         played += WEB_SLOT_MS)
    {
        pattern[count] = static_cast<int>(on);
        pattern[count + 1] = static_cast<int>(WEB_SLOT_MS - on);
        count += 2;
    }
    emscripten_vibrate_pattern(pattern, static_cast<int>(count));
}
