// Text to the system clipboard through SDL (clipboard.h).

#include "clipboard.h"

#include <SDL3/SDL.h>

bool clipboard_available()
{
    // SDL keeps the text inside the program where the video driver has no
    // clipboard and still says it's copied: these drivers have none (KMSDRM
    // on a console or a VM with no desktop, Andrés 2026-12-17).
    const char* driver = SDL_GetCurrentVideoDriver();
    if (driver == nullptr)
    {
        return false;
    }
    const char* none[] = {"kmsdrm", "offscreen", "dummy", "evdev", "vivante", "openvr"};
    for (size_t i = 0; i < sizeof(none) / sizeof(none[0]); i++)
    {
        if (SDL_strcasecmp(driver, none[i]) == 0)
        {
            return false;
        }
    }
    return true;
}

bool clipboard_set_text(const char* text)
{
    if (!SDL_SetClipboardText(text))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Clipboard: %s", SDL_GetError());
        return false;
    }
    if (!clipboard_available())
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "Clipboard: none with the %s video driver (kept inside the program only)",
                    SDL_GetCurrentVideoDriver());
        return false;
    }
    return true;
}
