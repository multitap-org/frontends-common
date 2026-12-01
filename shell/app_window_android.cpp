// app_window_rotate on Android: the screen turned to the other side
// (app_window.h). The other platforms' is app_window.cpp; CMake picks one.

#include "app_window.h"

void app_window_rotate(SDL_Window* window)
{
    int width = 0;
    int height = 0;
    if (!SDL_GetWindowSize(window, &width, &height))
    {
        SDL_Log("app_window_rotate: %s", SDL_GetError());
        return;
    }
    // SDL only passes SDL_HINT_ORIENTATIONS on to the activity when the
    // window's resizable flag changes, hence the toggle.
    const char* other = (width > height) ? "Portrait" : "LandscapeLeft LandscapeRight";
    SDL_SetHint(SDL_HINT_ORIENTATIONS, other);
    SDL_SetWindowResizable(window, false);
    SDL_SetWindowResizable(window, true);
}
