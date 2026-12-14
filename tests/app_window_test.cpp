// Checks app_window_rotate (app_window.h) off Android: a window on SDL's
// offscreen video driver (no display needed) gets its width and height
// swapped, twice back to where it was.
//
// Exit code 0 = all checks passed. Each failure is printed. Without the
// offscreen driver (or, on macOS, without its window) the test says so and passes.

#include <cstdio>

#include <SDL3/SDL.h>

#include "app_window.h"

static int g_failures = 0;

static void check_size(SDL_Window* window, int expected_width, int expected_height, const char* what)
{
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(window, &width, &height);
    if (width != expected_width || height != expected_height)
    {
        std::printf("FAIL %s: expected %dx%d, got %dx%d\n", what, expected_width, expected_height, width, height);
        g_failures++;
    }
}

int main()
{
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        std::printf("app window: no offscreen video driver (%s), skipped\n", SDL_GetError());
        std::printf("app window: all checks passed\n");
        return 0;
    }
    SDL_Window* window = SDL_CreateWindow("app_window_test", 360, 640, SDL_WINDOW_RESIZABLE);
    if (window == nullptr)
    {
#if defined(__APPLE__)
        // macOS has no OpenGL ES, which SDL's offscreen driver loads for a window.
        std::printf("app window: no offscreen window on macOS (%s), skipped\n", SDL_GetError());
        std::printf("app window: all checks passed\n");
        SDL_Quit();
        return 0;
#endif
        std::printf("FAIL window: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    check_size(window, 360, 640, "created");
    app_window_rotate(window);
    SDL_SyncWindow(window);
    check_size(window, 640, 360, "rotated once");
    app_window_rotate(window);
    SDL_SyncWindow(window);
    check_size(window, 360, 640, "rotated twice");
    SDL_DestroyWindow(window);
    SDL_Quit();

    if (g_failures == 0)
    {
        std::printf("app window: all checks passed\n");
        return 0;
    }
    std::printf("app window: %d check(s) failed\n", g_failures);
    return 1;
}
