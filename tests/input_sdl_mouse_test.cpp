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

static void left_button(InputSdl* sdl, InputSystem* system, SDL_MouseID which, bool down)
{
    SDL_Event event = {};
    event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    event.button.which = which;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.down = down;
    input_sdl_handle_event(sdl, system, &event);
}

// Whether the mouse at `index` in sdl->mice holds its left button.
static bool left_held(const InputSdl* sdl, const InputSystem* system, size_t index)
{
    const InputDevice* device = input_devices_find_const(&system->devices, sdl->mice[index].device);
    return device != nullptr && device->held[static_cast<uint32_t>(InputMouseButton::left)] != 0;
}

// Two mice and the grab turning on or off with a button held: SDL names the
// mouse in relative mode and says 0 outside it, which is the first one here.
static void test_grab_changes_while_held()
{
    InputSdl     sdl;
    InputSystem* system = new InputSystem{};
    move(&sdl, system, 3);
    move(&sdl, system, 5);
    check(sdl.mice.size() == 2, "grab: two mice");

    left_button(&sdl, system, 5, true);
    check(!left_held(&sdl, system, 0) && left_held(&sdl, system, 1), "grab: the second one's button is down");
    left_button(&sdl, system, 0, false);
    check(!left_held(&sdl, system, 1), "grab off while held: the release lets go of the second one's");

    left_button(&sdl, system, 0, true);
    check(left_held(&sdl, system, 0), "no grab: the first one's button is down");
    left_button(&sdl, system, 5, false);
    check(!left_held(&sdl, system, 0), "grab on while held: the release lets go of the first one's");

    left_button(&sdl, system, 3, true);
    left_button(&sdl, system, 5, true);
    left_button(&sdl, system, 5, false);
    check(left_held(&sdl, system, 0) && !left_held(&sdl, system, 1), "both held: each release is its own mouse's");
    left_button(&sdl, system, SDL_TOUCH_MOUSEID, false);
    check(left_held(&sdl, system, 0), "a finger let go isn't the mouse's button");
    left_button(&sdl, system, 3, false);
    check(!left_held(&sdl, system, 0), "...and the first one's lets go too");
    delete system;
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

    test_grab_changes_while_held();
    return test_result("input_sdl_mouse");
}
