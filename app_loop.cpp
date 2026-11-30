// Desktop and Android: the frontend's own loop (see app_loop.h). The
// browser's side is app_loop_web.cpp.

#include "app_loop.h"

#include <SDL3/SDL.h>

void app_loop_prepare_window(SDL_Window* window)
{
    (void)window;
}

void app_loop_run(AppLoopFrame frame, void* data)
{
    while (frame(data))
    {
    }
}

void app_loop_on_leave(AppLoopSave save, void* data)
{
    (void)save;
    (void)data;
}

void app_loop_on_open(AppLoopOpen open, void* data)
{
    (void)open;
    (void)data;
}

bool app_loop_window_follows_page()
{
    return false;
}

bool app_loop_can_wait()
{
    return true;
}

double app_loop_display_hz(SDL_Window* window)
{
    const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
    if (mode == nullptr)
    {
        return 0.0;
    }
    // The exact ratio when the driver gives one (59.94 = 60000/1001); else the rounded float.
    if (mode->refresh_rate_numerator > 0 && mode->refresh_rate_denominator > 0)
    {
        return static_cast<double>(mode->refresh_rate_numerator) / static_cast<double>(mode->refresh_rate_denominator);
    }
    return static_cast<double>(mode->refresh_rate);
}
