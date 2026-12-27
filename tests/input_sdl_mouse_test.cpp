// The mice from SDL's events: one is listed once it sends input, not when SDL
// announces it. SDL isn't started: the events are made here.

#include <SDL3/SDL.h>

#include <cstdio>

#include "input_sdl.h"
#include "test_check.h"

static void mouse_came_or_went(InputSdl* sdl, InputSystem* system, SDL_MouseID which, bool came)
{
    SDL_Event event = {};
    event.type = came ? SDL_EVENT_MOUSE_ADDED : SDL_EVENT_MOUSE_REMOVED;
    event.mdevice.which = which;
    input_sdl_handle_event(sdl, system, &event);
}

static void move(InputSdl* sdl, InputSystem* system, SDL_MouseID which)
{
    SDL_Event event = {};
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.which = which;
    event.motion.xrel = 1.0f;
    input_sdl_handle_event(sdl, system, &event);
}

static uint32_t mice_connected(const InputSystem* system)
{
    uint32_t count = 0;
    for (size_t i = 0; i < system->devices.devices.size(); i++)
    {
        const InputDevice* device = &system->devices.devices[i];
        count += device->kind == InputDeviceKind::mouse && device->connected ? 1 : 0;
    }
    return count;
}

int main()
{
    InputSdl     sdl;
    InputSystem* system = new InputSystem{};
    for (SDL_MouseID which = 1; which <= 5; which++)
    {
        mouse_came_or_went(&sdl, system, which, true);
    }
    check(mice_connected(system) == 0, "announced: none listed yet");

    // Outside relative mode every mouse moves with the global id, 0.
    move(&sdl, system, 0);
    check(mice_connected(system) == 1, "the first move: one mouse");
    InputFrame out = {};
    input_update(system, 0, &out);
    check(input_controller_port(system, 0) == INPUT_NO_PORT && input_controller_profile_id(system, 0) == "mouse",
          "it is on no port until it clicks on the game");
    move(&sdl, system, 3);
    check(mice_connected(system) == 1 && sdl.mice[0].which == 3, "its own id in relative mode: the same mouse");
    move(&sdl, system, 5);
    check(mice_connected(system) == 2, "another one that moves: a second mouse");
    mouse_came_or_went(&sdl, system, 1, false);
    check(mice_connected(system) == 2, "one that never moved leaves: nothing changes");
    mouse_came_or_went(&sdl, system, 5, false);
    mouse_came_or_went(&sdl, system, 3, false);
    check(mice_connected(system) == 0, "unplugged: gone");

    move(&sdl, system, 0);
    mouse_came_or_went(&sdl, system, 2, false);
    check(mice_connected(system) == 0, "known by the global id alone: gone with the last mouse");
    delete system;
    return test_result("input_sdl_mouse");
}
