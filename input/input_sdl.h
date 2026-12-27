#pragma once

// The SDL side of the input router: the keyboard (all keyboards as one
// device; its controllers come from its profiles, a split keyboard, else one
// with the default keys), each mouse once it sends input and every gamepad SDL sees (each with a
// controller from its profile, else the default layout, by position), fed
// into an InputSystem from SDL events. Rumble and raw-joystick presses (for
// controllers SDL doesn't know as gamepads) live here too.

#include <cstdint>
#include <string>
#include <vector>

#include "input_bindings.h"

struct SDL_Gamepad;
struct SDL_Joystick;
union SDL_Event;

// SDL's rumble lasts this long per send; one held longer is sent again
// after INPUT_RUMBLE_RESEND_MS, before it runs out.
constexpr uint32_t INPUT_RUMBLE_DURATION_MS = 5000;
constexpr uint32_t INPUT_RUMBLE_RESEND_MS = 4000;

struct InputSdlGamepad
{
    uint32_t     joystick_id = 0;   // SDL_JoystickID
    SDL_Gamepad* gamepad = nullptr;
    uint32_t     device = 0;        // InputDevice id
    uint16_t     rumble[2] = {};    // what it plays now: strong, weak
    uint64_t     rumble_sent_ms = 0;   // when it was last sent to SDL (SDL_GetTicks)
};

// A mouse SDL tells apart (by its id; 0 = the system's, when it doesn't).
struct InputSdlMouse
{
    uint32_t which = 0;    // SDL_MouseID
    uint32_t device = 0;   // InputDevices id
};

// SDL's scancodes (SDL_SCANCODE_COUNT).
constexpr uint32_t INPUT_SDL_SCANCODE_COUNT = 512;

struct InputSdl
{
    uint32_t                     keyboard_device = 0;
    // The key code each held scancode went down as: its release lets go of
    // the same one, even if the layout changed meanwhile.
    uint16_t                     key_codes[INPUT_SDL_SCANCODE_COUNT] = {};
    // The other character it types with the modifiers held then ('[' with
    // AltGr), let go with it; 0: none.
    uint16_t                     typed_codes[INPUT_SDL_SCANCODE_COUNT] = {};
    std::vector<InputSdlMouse>   mice;                      // each its own device (several: one cursor each)
    std::vector<InputSdlGamepad> gamepads;
    std::vector<uint32_t>        unmapped;                  // joysticks SDL doesn't know as gamepads (to be mapped)
};

// Adds the keyboard (device and controller) and the gamepads already
// connected. Needs SDL_INIT_GAMEPAD. Call after the profiles are read: their
// SDL mappings (MAP CONTROLLER's) are given to SDL first. `database_path`: a
// gamecontrollerdb.txt the user may drop in (SDL's format, read only; may be
// missing; nullptr = none); the profiles' mappings win over it.
void input_sdl_init(InputSdl* sdl, InputSystem* system, const char* database_path);
void input_sdl_shutdown(InputSdl* sdl);

// Keys, gamepad buttons and axes, gamepads coming and going, focus lost
// (everything released: the key-ups go to another window).
void input_sdl_handle_event(InputSdl* sdl, InputSystem* system, const SDL_Event* event);

// The router's code for a key (input_devices.h, Keys): the character the
// layout types on it with no modifier (SDL's keycode options apply: Latin
// letters on a non-Latin layout, AZERTY's top row as digits), else its HID
// usage (F1, the arrows, Shift...). 0 for a scancode SDL doesn't know.
uint16_t input_sdl_key_code(uint32_t scancode);

// SDL_GetKeyboardState by the router's key codes (`keys` is `count` long,
// INPUT_KEY_COUNT for all of them), for input_keyboard_pad_buttons.
void input_sdl_keyboard_codes(bool* keys, uint32_t count);

// Whether an opened SDL gamepad has face buttons (A and B). SDL also lists
// devices that aren't gamepads (a TV remote's keys, keyboard receivers): the
// router ignores those unless the user says otherwise (SETTINGS > INPUT > DEVICES).
bool input_sdl_has_face_buttons(SDL_Gamepad* gamepad);
// Whether a stick axis rests at an extreme right now (INPUT_PINNED_AXIS): a
// keyboard's thumbstick receiver reads all the way up-left from the start.
bool input_sdl_axes_pinned(SDL_Gamepad* gamepad);

// For a frontend without the router (piccoletto): opens the gamepad SDL
// lists as `joystick_id` and keeps it only if it is a real one, by the
// router's tests (input_sdl_has_face_buttons, input_sdl_axes_pinned).
// nullptr (logged) if it can't be opened or isn't a gamepad; the caller
// closes the one returned (SDL_CloseGamepad). The router itself keeps such
// devices, ignored, so the user can take them back (SETTINGS > INPUT > DEVICES).
SDL_Gamepad* input_sdl_open_real_gamepad(uint32_t joystick_id);

// A joystick's name and GUID (for one in `unmapped`), "" if it's gone.
std::string input_sdl_joystick_name(uint32_t joystick_id);
std::string input_sdl_joystick_guid(uint32_t joystick_id);

// Any button (or hat) of a raw joystick pressed: for a controller SDL
// doesn't know as a gamepad, which can't drive the interface.
struct InputSdlPress
{
    SDL_Joystick* joystick = nullptr;
    uint32_t      joystick_id = 0;
    bool          held = true;   // down at the last look (starts true: a press needs a release first)
};

// True once per press, when something goes down after everything was up.
// Opens the joystick on first use (or another id).
bool input_sdl_press_poll(InputSdlPress* press, uint32_t joystick_id);

// The next press must start from everything let go.
void input_sdl_press_wait_release(InputSdlPress* press);

void input_sdl_press_close(InputSdlPress* press);

// The SDL joystick behind a gamepad device (to map it again), or 0.
uint32_t input_sdl_joystick_of(const InputSdl* sdl, uint32_t device_id);

// The SDL gamepad behind a device (for its button labels), or nullptr.
SDL_Gamepad* input_sdl_gamepad(const InputSdl* sdl, uint32_t device_id);

// Plays the rumble of each port on its controller's gamepad (strong and weak
// motor, 0..0xffff), if it changed. `rumble` is [port][strong, weak].
void input_sdl_rumble(InputSdl* sdl, const InputSystem* system, const uint16_t rumble[][2], uint32_t port_count);

// Whether a gamepad's rumble (strong, weak) must be sent to SDL at `now_ms`:
// it changed, or a level that isn't off was sent INPUT_RUMBLE_RESEND_MS ago
// or more. Libretro's rumble is a state ("this strong until changed"), SDL's
// has a duration (INPUT_RUMBLE_DURATION_MS), so a level held longer is sent
// again before it runs out.
bool input_sdl_rumble_due(const InputSdlGamepad* gamepad, uint16_t strong, uint16_t weak, uint64_t now_ms);
