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
