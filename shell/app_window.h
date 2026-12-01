#pragma once

// The window as a whole, for what every frontend does the same way.

#include <SDL3/SDL.h>

// The phone UI's ROTATE. Android turns the screen to the other side
// (portrait <-> landscape) and keeps it there, whatever the sensor and the
// system's rotation lock say, until the next call. Elsewhere (the desktop's
// phone window, the browser) the window's width and height are swapped.
// app_window_android.cpp is Android's; CMake picks one.
void app_window_rotate(SDL_Window* window);
