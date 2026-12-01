// app_window_rotate off Android: swap the window's width and height
// (app_window.h). Android's is app_window_android.cpp; CMake picks one.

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
    SDL_SetWindowSize(window, height, width);
}
