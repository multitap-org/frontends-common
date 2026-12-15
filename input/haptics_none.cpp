// haptics on the desktop: a rumbling gamepad isn't the phone in the hand, so
// there is no vibrator and nothing happens. (Android: haptics_android.cpp;
// a browser: haptics_web.cpp.)

#include "haptics.h"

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
}

void haptics_play(const Haptics* haptics, const HapticsStep* step)
{
    static_cast<void>(haptics);
    static_cast<void>(step);
}
