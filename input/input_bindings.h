#pragma once

// The input router, from raw device state (input_devices.h) to what it
// means: the RetroPad of each port, the interface controls and the hotkeys.
// No libretro and no SDL: the libretro side reads InputFrame::pad_* and
// builds what the core sees.
//
// A *controller* is one set of bindings on one device. A gamepad is one
// controller; the keyboard can be split into several (each with its own
// keys and its own START), for any number of players.
//
// Rules:
//   - Ports are N:N: each port has a list of members (controllers), and a
//     controller can be on several ports. A port's RetroPad is all its
//     members together: a button is down if any member holds it, each stick
//     is the member's that pushes it furthest.
//   - A controller does nothing until it is on a port: START (its pad_start
//     binding) while it is on none puts it on the first free port (none
//     free: it stays out), in the UI or in a game. The press that joins is
//     not passed on. The frontend can add and remove members by hand
//     (input_port_add / input_port_remove), on any port.
//   - Nobody is on a port without pressing something (Andrés, 2026-12-27),
//     the keyboard and the touch pad included. The keyboard's START joins it
//     only while the game has the input: in the menus Enter picks things. Its
//     interface and hotkey keys always work.
//   - With keyboard_shares_port1 (the default) the keyboard's first player and
//     the first gamepad are one player's (Andrés, 2026-12-27): its START joins
//     it to port 1, beside whoever plays there, and a port with only it still
//     counts as free, so a gamepad's START joins it there. Without it, it takes
//     a port of its own, as the others.
//   - A mouse has no START: a click on the game's picture joins it to port 1
//     (its device's join_from: another mouse, another port), beside whoever
//     plays there (it's the pointer of the same player), and it doesn't take
//     the port: START still joins there. That click isn't the
//     game's either. With the mice grabbed (mouse_grabbed) any click joins it,
//     over the menus too.
//   - GUI (Andrés, 2026-12-15): the gamepads that drive the UI (interface
//     actions) and fire hotkeys, apart from the ports: which port a pad
//     plays never decides it. By default the first gamepad used (any
//     action pressed while no connected gamepad is in GUI) joins it; several
//     may be in it; it is never left without one while a GUI gamepad is
//     connected (input_gui_set refuses the last). The keyboard and
//     the touch pad (screen_pad) always drive the UI; a
//     remote (game_only) pad never does. Kept for the session only (by
//     controller: two pads of one model share a profile id, so input.cfg
//     couldn't tell which one was in GUI).
//   - A disconnected device leaves its ports (reported in the frame); when
//     it comes back it is put on all of them again.
//   - Layers (inspired by Steam Input and reWASD): each controller is in one
//     layer at a time and only that layer's bindings do anything:
//       HOTKEY     its modifier (hotkey_enable) is active: hotkeys only;
//       INTERFACE  the UI is up (settings.ui_active): interface actions, for
//                  the keyboard and the GUI's gamepads;
//       GAME       otherwise, once joined: the RetroPad of its port;
//       NONE       nothing (not joined, not in GUI while the UI is up,
//                  binding by pressing, mapping).
//     Entering the GAME or INTERFACE layer from another one, what was already
//     held is ignored, each until let go (the button that closed the menu,
//     the START that opened it); joining, only the START that joined.
//   - A gamepad's modifier has the controller's mode: HOLD = the HOTKEY
//     layer while it is held (after a short delay, so a quick tap of it
//     still reaches the game; at once if a hotkey is pressed with it);
//     ONE HOTKEY = a double tap turns it on until one hotkey fires (or a few
//     seconds pass); STAYS ON = a double tap turns it on, another turns it off.
//   - The keyboard has no HOTKEY MODE (Andrés, 2026-12-04, B8): in the game
//     its hotkeys fire by themselves (F2...F4, Escape), except one whose key
//     is also one of its game keys (PAUSE on Enter, START): that one still
//     takes the modifier, held (Shift + Enter). So does an undo bound to
//     its action's key: F2 saves, Shift + F2 undoes that save (F4, a load;
//     Andrés, 2026-12-25). GAME FOCUS
//     (settings.keyboard_game_focus, the frontend's) turns its hotkeys off,
//     the modifier's too: every key is the game's.
//   - Any binding can share a source with others: one key on two RetroPad
//     buttons is a combo (L as A + B on a GBA core).
// Turbo (a source's `turbo`, TURBO BUTTON), combos and macros are per core /
// game, in remaps (InputCoreProfile).

#include <cstdint>
#include <string>
#include <vector>

#include "input_devices.h"

enum class InputAction
{
    // RetroPad buttons, in RETRO_DEVICE_ID_JOYPAD order (the action's number is the bit).
    pad_b,
    pad_y,
    pad_select,
    pad_start,
    pad_up,
    pad_down,
    pad_left,
    pad_right,
    pad_a,
    pad_x,
    pad_l,
    pad_r,
    pad_l2,
    pad_r2,
    pad_l3,
    pad_r3,
    // RetroPad sticks, one direction each.
    pad_left_x_plus,
    pad_left_x_minus,
    pad_left_y_plus,
    pad_left_y_minus,
    pad_right_x_plus,
    pad_right_x_minus,
    pad_right_y_plus,
    pad_right_y_minus,
    // TURBO BUTTON (per core / game, in the remap): held, a button pressed
    // turns that button's turbo on or off for the session (not passed on).
    pad_turbo,
    // The port's cursor (mouse, pointer, lightgun: whatever the core asks
    // for): moved by a mouse or by these (a stick), and its buttons.
    cursor_right,
    cursor_left,
    cursor_down,
    cursor_up,
    mouse_left,         // also the pointer's touch and the lightgun's trigger
    mouse_right,
    mouse_middle,
    mouse_wheel_up,
    mouse_wheel_down,
    gun_reload,         // the lightgun aimed off the screen and fired
    gun_aux_a,          // the lightgun's other buttons (the core names them: the Super Scope's CURSOR, TURBO, PAUSE)
    gun_aux_b,
    gun_aux_c,
    gun_start,
    gun_select,
    // Interface.
    ui_up,
    ui_down,
    ui_left,
    ui_right,
    // The four UI actions (Andrés, 2026-12-04), each with its own binding;
    // no screen reads a raw pad button for them. Defaults: south, east, west,
    // north (RetroPad B, A, Y, X).
    ui_accept,
    ui_back,        // CANCEL: a tap goes up a page, a hold closes
    ui_page_left,
    ui_page_right,
    ui_alternate,   // the screen's secondary action (desktop: the menu bar); was ui_open_menu
    ui_reset,       // a tap resets the focused row at the scope edited; held, at every scope
    // Hotkeys.
    hotkey_enable,
    hotkey_menu,         // the one menu key: the menu that fits (QUICK MENU in a game, MAIN MENU otherwise;
                         // Andrés, 2026-12-21; it took QUICK MENU's own hotkey and its keys)
    hotkey_save_state,
    hotkey_load_state,
    hotkey_fast_forward,
    hotkey_grab_mouse,   // lets go of a grabbed mouse, or grabs it (F6)
    hotkey_game_focus,   // settings.keyboard_game_focus on or off (Scroll Lock). The frontend takes its key before the
                         // router: with it on, the keyboard fires no hotkey
    hotkey_ports,        // the frontend's ports board: who plays on which port, pads moved between them
    hotkey_pause,        // pause / resume the game (the frontend's USER pause; Shift + Enter, HOTKEY ENABLE + START)
    hotkey_rewind,       // held: the game rewinds (Backspace; HOTKEY ENABLE + the left stick to the left)
    hotkey_dvr,          // the rewind DVR (nothing bound by default)
    // Listed with the hotkeys (INPUT > HOTKEYS) but never fired by the router:
    // the frontend watches it held, on each controller, in the GAME layer too
    // (piccolo's HOLD START TO REMAP card; the game sees the button as well).
    hotkey_remap,        // START on gamepads, nothing on the keyboard
    hotkey_screenshot,   // take a screenshot (F8; no gamepad button by default)
    hotkey_reset,        // the core's own reset (nothing bound by default)
    hotkey_undo_save_state,   // the selected slot back as before its last save (Shift + F2; no gamepad button by default)
    hotkey_undo_load_state,   // the game back as before the last state load (Shift + F4; no gamepad button by default)
    hotkey_slots,        // SAVE SLOTS, the slot SAVE STATE and LOAD STATE use (F3)
    hotkey_slot_previous,   // the slot before or after that one, without opening them (HOTKEY ENABLE + the
    hotkey_slot_next,       // d-pad's left / right; no key by default)
    hotkey_volume_up,    // the frontend's own volume a step up and a step down (the keypad's +
    hotkey_volume_down,  // and -; no gamepad button; on Android the hardware
                         // volume keys stay the system's)
    hotkey_zoom_in,      // the interface's size a step up, a step down, back to AUTO (the keyboard's
    hotkey_zoom_out,     // ] and [ by default, Andrés 2026-12-21; AUTO has no key)
    hotkey_zoom_auto,
    hotkey_screen_manager,          // SCREEN MANAGER, the views' layouts (F7: the switch-screens Fn key on most laptops)
    hotkey_quick_switch_previous,   // QUICK SWITCH: the primary view back and on (Page Up / Page Down,
    hotkey_quick_switch_next,       // Andrés 2026-12-13); with two views either one swaps them
    hotkey_statistics,   // the HUD card's next level, OFF among them (F10; no gamepad button by default)
    hotkey_session,      // SHOW PLAYERS: who plays, for a moment (F12; no gamepad button by default)
    hotkey_slow_motion,  // held: the game at half its speed (HOTKEY ENABLE + the left stick down; no key by default)
    hotkey_touch_controls,   // the on-screen gamepad shown or hidden, for this game (nothing bound by default: the menus have it)
    hotkey_fullscreen,   // full screen or the window (F11; no gamepad button by default)
    hotkey_next_theme,   // the next of the frontend's themes (nothing bound by default)
    hotkey_help,         // the frontend's help (F1; no gamepad button by default)
    count,
};

constexpr uint32_t INPUT_ACTION_COUNT = static_cast<uint32_t>(InputAction::count);

// An action's place in the frame's and the bindings' arrays.
constexpr uint32_t input_action_index(InputAction action)
{
    return static_cast<uint32_t>(action);
}

constexpr uint32_t INPUT_PAD_BUTTON_COUNT = 16;
// Eight ports: the PlayStation's two multitaps (Andrés, 2026-12-15; was 4).
constexpr uint32_t INPUT_PORT_COUNT = 8;
constexpr uint32_t INPUT_SOURCES_PER_ACTION = 4;
constexpr int32_t  INPUT_NO_PORT = -1;

struct InputBindingSet
{
    InputSource sources[INPUT_ACTION_COUNT][INPUT_SOURCES_PER_ACTION] = {};
};

// Two actions bound to one control that would fire together (Andrés,
// 2026-11-21: "a system to detect conflicts"). Only in the same layer:
//   - two hotkeys (pressing the control fires both);
//   - HOTKEY ENABLE and a hotkey, REMAP included (the control would be the
//     modifier and the hotkey at once; REMAP held would also shift the pad
//     into the HOTKEY layer, and the game wouldn't see it);
//   - two interface actions (ACCEPT and BACK on one button).
// Not conflicts: RetroPad buttons sharing a control (a combo, on purpose), a
// hotkey and a RetroPad button (the modifier keeps them apart), and REMAP on
// a RetroPad button (it's watched in the game, START by default).
struct InputConflict
{
    InputAction first = InputAction::count;    // the earlier one in InputAction order
    InputAction second = InputAction::count;
    InputSource source = {};                    // the control both use
};

enum class InputHotkeyMode
{
    hold,
    one_hotkey,
    stays_on,
};

enum class InputLayer
{
    none,
    interface,
    hotkey,
    game,
};

// A part of the image, -1..1 across it: all of it by default.
struct InputCursorArea
{
    float left = -1.0f;
    float top = -1.0f;
    float right = 1.0f;
    float bottom = 1.0f;
};

struct InputSettings
{
    bool keyboard_shares_port1 = true;
    bool ui_active = false;   // the frontend's UI is up (a menu or a dialog): the INTERFACE layer
    // With ui_active: the keyboard's hotkeys fire without the modifier too
    // (piccolo's MAIN MENU), except a key that is also one of its interface
    // keys (Escape, Enter...): the interface keeps it. Gamepads still need it.
    // FULLSCREEN is always free: it is the window's, whatever is up in it.
    bool keyboard_hotkeys_free = false;
    // GAME FOCUS (the frontend's, keyboard only): the game has every key, the
    // keyboard fires no hotkey (with or without the modifier). Set it only
    // while the game has the keyboard.
    bool keyboard_game_focus = false;
    // The frontend has the mouse grabbed: only then the system tells several
    // mice apart, and none has a place on the window: each moves its own
    // port's cursor from where it is.
    bool mouse_grabbed = false;
    uint64_t hold_ms = 500;     // binding: how long a gamepad's control must be held to be taken
};

// Turbo: the frame steps (pressed / let go for this many frames each; 2 =
// 15 a second at 60 fps), the default, and how close taps count as a double
// (faster) or triple (slower) tap on a button with turbo.
constexpr uint8_t  INPUT_TURBO_STEPS[] = {1, 2, 3, 4, 6};
constexpr uint8_t  INPUT_TURBO_DEFAULT = 2;
constexpr uint64_t INPUT_TURBO_TAP_MS = 300;

// A key or button with turbo, held or tapped on a port (kept per controller).
struct InputTurboState
{
    uint32_t    port = 0;
    InputSource source;
    bool        held = false;
    uint32_t    held_frames = 0;    // since it went down (the turbo's phase)
    uint32_t    taps = 0;           // presses close together
    uint64_t    last_press_ms = 0;
};

// A macro being played on a port (kept per controller).
struct InputMacroPlay
{
    uint32_t    port = 0;
    std::string core;                // the core and game it plays in: macro ids
    std::string game;                // ("m1") repeat in every core
    std::string macro;
    bool        held_last = false;   // its input, last frame
    bool        playing = false;
    uint32_t    frame = 0;           // into the macro
};

struct InputController
{
    uint32_t        device_id = 0;
    std::string     name;               // shown in the UI, editable
    InputBindingSet bindings;
    float           deadzone = 0.15f;   // sticks, 0..1
    InputHotkeyMode hotkey_mode = InputHotkeyMode::hold;

    // Kept between frames by input_update().
    bool       gui = false;             // in GUI: drives the UI (a local gamepad's; input_gui_*)
    bool       last_ports[INPUT_PORT_COUNT] = {};    // the ports it was on when its device went away
    bool       own_ports[INPUT_PORT_COUNT] = {};     // ...and before input_ports_only (away or not), to go back to
    // Set to DISABLED by hand (PORT MANAGER, input_controller_disable): START
    // doesn't join it to a port, until something puts it on one again
    // (input_port_add). Andrés, 2026-12-17: Enter, the keyboard's START and
    // the menus' accept, joined a keyboard he had just disabled.
    bool       disabled = false;
    bool       held_last[INPUT_ACTION_COUNT] = {};
    InputLayer layer = InputLayer::none;
    bool       held_at_switch[INPUT_ACTION_COUNT] = {};   // held when it entered `layer`: ignored until let go
    bool       paused = false;   // was in no layer for binding or mapping: what's held as it comes back is ignored too
    uint64_t   modifier_down_ms = 0;
    uint64_t   modifier_tap_ms = 0;                  // the modifier's last tap (double taps)
    bool       modifier_on = false;                  // ONE HOTKEY / STAYS ON: turned on
    uint64_t   modifier_on_ms = 0;
    bool       modifier_used = false;                // a hotkey fired since the modifier went down
    std::vector<InputMacroPlay> macro_plays;         // its macros' inputs, per port (one frame = one update)
    std::vector<InputSource>    turbo_session;       // turned on with TURBO BUTTON (until another game or core runs); .turbo = its frames
    std::vector<InputTurboState> turbo_states;
    std::vector<InputSource>    turbo_toggled;       // pressed with TURBO BUTTON held: out of the game until let go
};

// What is kept of a controller between runs (settings/input.cfg), by id: a
// gamepad's GUID (same model = same profile), "keyboard" for the keyboard's
// first controller, "keyboard.2"... for the next parts of a split keyboard.
// Bindings are kept as changes to the defaults for the device's kind, so
// better defaults reach every controller that wasn't changed.
struct InputBindingOverride
{
    InputAction action = InputAction::pad_b;
    InputSource sources[INPUT_SOURCES_PER_ACTION] = {};   // all none = unbound
};

struct InputProfile
{
    std::string                       id;
    std::string                       name;               // "" = the device's own name
    int32_t                           deadzone_percent = -1;   // -1 = default
    InputIgnore                       ignore = InputIgnore::automatic;   // gamepads
    std::string                       appearance;   // gamepads: how it looks ("xbox", "sony"...); "none" = declined; "" = never asked
    InputHotkeyMode                   hotkey_mode = InputHotkeyMode::hold;
    std::string                       sdl_mapping;  // gamepads: our SDL mapping line (MAP CONTROLLER); "" = SDL's own
    std::string                       button_labels[INPUT_BUTTON_COUNT];   // gamepads: names given to buttons ("" = their own)
    std::vector<InputBindingOverride> overrides;
};

// A combo: RetroPad buttons pressed together by one input (THREE PUNCHES =
// X + Y + L). Defined per core, so every game of that core can bind it.
struct InputCombo
{
    std::string core;
    std::string id;            // "c1", "c2"... (unique per core; what bindings name)
    std::string name;          // the user's label ("GRAB"); "" = shown by its buttons
    uint16_t    buttons = 0;   // bit N = RETRO_DEVICE_ID_JOYPAD_N
};

// A macro: RetroPad buttons in sequence (a special move), per core like
// combos. Each step holds its buttons (directions too) for some frames; a
// step with none is a pause. Played when its input is pressed: once, or
// over and over while it's held (`repeat`, each time to the end).
struct InputMacroStep
{
    uint16_t buttons = 0;   // bit N = RETRO_DEVICE_ID_JOYPAD_N; 0 = a pause
    uint16_t frames = 1;
};

struct InputMacro
{
    std::string                 core;
    std::string                 id;     // "m1", "m2"... (unique per core)
    std::string                 name;   // "" = shown by its steps
    std::vector<InputMacroStep> steps;
    bool                        repeat = false;
};

// An input bound to a combo or a macro (in a remap), by its id: "c..." a
// combo, "m..." a macro.
struct InputComboBinding
{
    std::string combo;   // its id
    InputSource sources[INPUT_SOURCES_PER_ACTION] = {};
};

// A controller's bindings for one core and one emulated device (step 5 of
// milestone 3): what it does when that core asks for that device on its
// port. `custom` = changes to its RetroPad bindings (the overrides apply);
// otherwise the RetroPad bindings are used as they are, and `decided` says
// the user was asked and chose that (so they aren't asked again).
// A remap is the core's (`game` "") unless a game has its own: then, in
// that game, the game's is used instead (a whole copy, combos included).
struct InputCoreProfile
{
    std::string                       core;          // the core's short name
    std::string                       game;          // "" = every game of the core; else only this one's
    uint32_t                          device = 0;    // the emulated device's id (the core's own numbers)
    std::string                       profile_id;    // the controller's (input_controller_profile_id)
    bool                              decided = false;
    bool                              custom = false;
    std::vector<InputBindingOverride> overrides;     // RetroPad actions only
    std::vector<InputComboBinding>    combos;        // the core's combos and macros bound (whether custom or not)
};

// Waiting for the next control pressed on one device, to bind it
// (input_capture_*). While active, input_update reports no actions and no
// RetroPad: the press belongs to the binding.
struct InputCapture
{
    bool     active = false;
    uint32_t device_id = 0;
    uint8_t  held_at_start[INPUT_KEY_COUNT] = {};
    // Axis halves already pushed past half when it started (they count
    // only once let go and pushed again; going back to the center isn't a push).
    bool     plus_at_start[INPUT_AXIS_COUNT] = {};
    bool     minus_at_start[INPUT_AXIS_COUNT] = {};
    // A gamepad's control, or a modifier key alone, is taken once held
    // settings.hold_ms (the frontend shows which one meanwhile, to confirm it;
    // let go sooner and it isn't).
    InputSource candidate = {};
    uint64_t    candidate_since_ms = 0;
};

struct InputSystem
{
    InputDevices                 devices;
    std::vector<InputController> controllers;
    std::vector<InputProfile>    profiles;   // loaded, plus what input_config_write took from the controllers
    std::vector<InputCoreProfile> core_profiles;
    std::vector<InputCombo>       combos;    // every core's, in the order they were made
    std::vector<InputMacro>       macros;    // the same

    // What runs now (set by the frontend): the core and the emulated device
    // on each port. The RetroPad of a port comes from the controller's
    // InputCoreProfile for them, when it is custom.
    std::string core_name;
    std::string game_name;    // "" = no game (the core's remaps only)
    std::string turbo_core;   // the ones TURBO BUTTON's turbos were turned on in: others forget them
    std::string turbo_game;
    uint32_t    port_devices[INPUT_PORT_COUNT] = {1, 1, 1, 1, 1, 1, 1, 1};   // 1 = the libretro joypad
    std::vector<uint32_t>        ports[INPUT_PORT_COUNT];   // each port's members (controller indexes), in the order they came
    int32_t                      only_port = INPUT_NO_PORT;   // the one this device plays on (input_ports_only)
    // Where the game's image is in the window (pixels; width 0 = not shown):
    // a mouse's position maps onto it, and a stick moves the cursor across it.
    float                        view_x = 0.0f;
    float                        view_y = 0.0f;
    float                        view_width = 0.0f;
    float                        view_height = 0.0f;
    // Each port's cursor, -1..1 across the image (kept between frames).
    float                        cursor_x[INPUT_PORT_COUNT] = {};
    float                        cursor_y[INPUT_PORT_COUNT] = {};
    bool                         cursor_off[INPUT_PORT_COUNT] = {};   // off the image (a mouse outside it)
    InputCursorArea              cursor_area[INPUT_PORT_COUNT] = {};  // where moving it can take it (the frontend's)
    InputSettings                settings;
    InputCapture                 capture;
    // Nothing is routed (no actions, no RetroPad) while set: a controller is
    // being mapped raw, so its presses must not do anything else.
    bool                         suspended = false;
    // While suspended: only `suspended_device` is (0: none of them), every other
    // local controller, on a port or not, drives the interface and nothing else
    // (a controller being mapped: another one presses the wizard's buttons).
    bool                         suspended_one = false;
    uint32_t                     suspended_device = 0;
};

// InputFrame::mouse_buttons bits.
enum class InputFrameMouse
{
    left,
    right,
    middle,
    wheel_up,
    wheel_down,
    reload,
    gun_aux_a,
    gun_aux_b,
    gun_aux_c,
    gun_start,
    gun_select,
};

struct InputFrame
{
    uint16_t pad_buttons[INPUT_PORT_COUNT] = {};    // bit N = RETRO_DEVICE_ID_JOYPAD_N
    int16_t  analog[INPUT_PORT_COUNT][2][2] = {};   // [port][left/right][x/y], -0x7fff..0x7fff
    bool     held[INPUT_ACTION_COUNT] = {};         // interface and hotkey actions, from controllers in those layers
    bool     pressed[INPUT_ACTION_COUNT] = {};      // went down this frame
    bool     keyboard_pressed[INPUT_ACTION_COUNT] = {};   // the same, from the keyboard only
    bool     gamepad_held[INPUT_ACTION_COUNT] = {}; // interface actions held on a GUI gamepad: to drive a UI
    bool     gamepad_enable_alone = false;          // a GUI gamepad holds HOTKEY ENABLE and no hotkey fired with it
    int32_t  ui_gamepad = -1;                       // the gamepad controller whose interface action or hotkey went
                                                    // down this frame (-1 none): whose buttons a UI's hints name
    int32_t  joined_port = INPUT_NO_PORT;           // a controller joined this frame (for a message)
    int32_t  joined_controller = -1;
    int32_t  left_port = INPUT_NO_PORT;             // a controller's device went away and left this port (its first)
    int32_t  left_controller = -1;
    bool     profiles_changed = false;              // a remap changed (a turbo's speed by taps): save input.cfg
    // Each port's cursor, for the core's mouse, pointer and lightgun.
    int16_t  mouse_dx[INPUT_PORT_COUNT] = {};       // moved this frame (window pixels)
    int16_t  mouse_dy[INPUT_PORT_COUNT] = {};
    uint16_t mouse_buttons[INPUT_PORT_COUNT] = {};  // bit = InputFrameMouse
    int16_t  cursor_x[INPUT_PORT_COUNT] = {};       // -0x7fff..0x7fff across the image
    int16_t  cursor_y[INPUT_PORT_COUNT] = {};
    bool     cursor_off[INPUT_PORT_COUNT] = {};     // off the image
};

// ---------------------------------------------------------------------------
// Actions and hotkey modes (input_bindings.cpp)
// ---------------------------------------------------------------------------

// "pad.b", "ui.accept", "hotkey.menu"... (for settings files).
const char* input_action_name(InputAction action);
bool        input_action_parse(const char* name, InputAction* action);

bool input_action_is_pad(InputAction action);
bool input_action_is_hotkey(InputAction action);
// A hotkey the router fires from the HOTKEY layer (all but hotkey_enable,
// the modifier itself, and hotkey_remap, which the frontend watches).
bool input_action_is_fired_hotkey(InputAction action);
// SAVE STATE's and LOAD STATE's undo, and back (InputAction::count: none).
InputAction input_action_undo_of(InputAction action);
InputAction input_action_undone_by(InputAction action);

// "hold", "one_hotkey", "stays_on" (for settings files).
const char* input_hotkey_mode_name(InputHotkeyMode mode);
bool        input_hotkey_mode_parse(const char* name, InputHotkeyMode* mode);

// ---------------------------------------------------------------------------
// Binding sets and conflicts (input_bindings.cpp)
// ---------------------------------------------------------------------------

// Adds `source` to the action (if it isn't there and a slot is free).
bool input_bind(InputBindingSet* set, InputAction action, InputSource source);
void input_unbind_all(InputBindingSet* set, InputAction action);

// One action's sources (INPUT_SOURCES_PER_ACTION of them) as rows, the way
// the binding tables show them: one row per source, in order.
uint32_t input_sources_count(const InputSource* sources);
// Puts `source` on `row` (row == count: a new row, if there is room). The
// same control on another row moves here.
void input_sources_set(InputSource* sources, uint32_t row, InputSource source);
void input_sources_remove(InputSource* sources, uint32_t row);
// Whether two actions' sources are the same ones, in any order.
bool input_sources_same(const InputSource* a, const InputSource* b);
bool input_is_bound(const InputBindingSet* set, InputAction action, InputSource source);

// "These keys as a RetroPad", for a frontend without the router (piccoletto):
// the RetroPad buttons (bit = RETRO_DEVICE_ID_JOYPAD_*, pad_b .. pad_r3)
// whose key bindings in `set` are down. `keys` is indexed by the router's
// key code (input_devices.h, Keys; input_sdl_keyboard_codes fills it from
// SDL_GetKeyboardState), `key_count` long. Only
// key sources count; sticks, turbo and the HOTKEY layer are the router's.
// With input_default_keyboard_bindings it is piccolo's default keyboard.
uint16_t input_keyboard_pad_buttons(const InputBindingSet* set, const bool* keys, uint32_t key_count);

// Every conflicting pair in a binding set, up to `max` (the count found,
// which may be more than `max`). Nothing is allocated.
uint32_t input_binding_conflicts(const InputBindingSet* set, InputConflict* out, uint32_t max);

// The first action that conflicts with `action` in the set
// (InputAction::count: none).
InputAction input_binding_conflict_with(const InputBindingSet* set, InputAction action);
// Does this key fire `action` (a hotkey of the keyboard's) only with HOTKEY
// ENABLE held? An undo on its own action's key, a hotkey on a game key (PAUSE).
bool input_binding_takes_modifier(const InputBindingSet* set, InputAction action, InputSource source);

// ---------------------------------------------------------------------------
// Default bindings (input_defaults.cpp)
// ---------------------------------------------------------------------------

// The defaults for the keyboard (arrows, Z X A S Q W E R, Enter, Right Shift;
// Escape goes back in the UI (Backspace is kept for the rewind DVR), Space
// opens the menu bar's first menu; the hotkey modifier is Left Shift:
// Escape menu, F2 save, F3 slots, F4 load (with Shift, their undos), F5 ports, F7 screen manager, F8
// screenshot, F9 the DVR, F10 statistics, F11 fullscreen, F6 grab mouse, Scroll Lock game
// focus, F12 the players, Space fast forward, Backspace rewind, Enter pause).
void input_default_keyboard_bindings(InputBindingSet* set);

// The defaults for a gamepad, by position (the RetroPad's SNES layout: B
// bottom, A right, Y left, X top; triggers L2 / R2, stick clicks L3 / R3,
// sticks analog). Interface: the d-pad only (the stick is added by hand),
// accept = bottom, back = right, shoulders page, the left button (Y) opens
// the menu bar's first menu. Hotkeys with HOTKEY ENABLE = Select: the left
// button or Start the menu, R save, L load, R2 fast forward, the top
// button the ports board; REMAP = Start (held, watched by the frontend). The
// cursor on the right stick, R2 its click / trigger, L2 the other button.
void input_default_gamepad_bindings(InputBindingSet* set);

// A mouse's: its buttons on the cursor's (left = click / trigger, right =
// the other and the lightgun's reload, middle / X1 / X2 the lightgun's aux
// buttons), its wheel.
void input_default_mouse_bindings(InputBindingSet* set);

// The defaults for a device's kind (keyboard, gamepad or mouse).
void input_default_bindings(InputDeviceKind kind, InputBindingSet* set);

// The defaults for this device: its kind's, and for a gamepad without d-pad
// buttons (has_dpad false) the RetroPad's directions on the left stick.
void input_default_bindings_for(const InputDevice* device, InputBindingSet* set);

// ---------------------------------------------------------------------------
// Profiles and controllers (input_controllers.cpp)
// ---------------------------------------------------------------------------

// The profile with this id, or nullptr; _for makes one.
const InputProfile* input_profile(const InputSystem* system, const char* id);
InputProfile*       input_profile_for(InputSystem* system, const char* id);

// The controllers a device gets when it first appears: from its profiles
// (every keyboard part, or the gamepad's GUID), else one with the defaults.
// Nothing if it already has controllers (a device coming back).
void input_add_controllers_for_device(InputSystem* system, uint32_t device_id);

// A controller as the UI names it: its name alone while no other has it;
// with two or more of the same name, every one numbered from 1 ("MOUSE 1",
// "MOUSE 2"; Andrés, 2026-12-15: one rule for every device, everywhere).
// Different names get no number. A name that already ends in a number (a
// keyboard part, "KEYBOARD 2") is shown as it is, and counts as one more of
// its name ("KEYBOARD 1", "KEYBOARD 2"); the others skip its number.
// input_devices_label: the same rule for the devices themselves.
std::string input_controller_label(const InputSystem* system, uint32_t controller);

// The profile id of a controller ("keyboard", "keyboard.2", or the GUID).
std::string input_controller_profile_id(const InputSystem* system, uint32_t controller);

// A new controller on a device; returns its index in system->controllers.
uint32_t input_add_controller(InputSystem* system, uint32_t device_id, const char* name, const InputBindingSet* bindings);

// The first controller on a device, or -1.
int32_t input_first_controller(const InputSystem* system, uint32_t device_id);

// Removes a controller (a keyboard part); ports after it are renumbered.
void input_remove_controller(InputSystem* system, uint32_t controller);

// ---------------------------------------------------------------------------
// Ports (input_ports.cpp)
// ---------------------------------------------------------------------------

// The first port the controller is on, or INPUT_NO_PORT.
int32_t input_controller_port(const InputSystem* system, uint32_t controller);
// The first port free for START from `from` on (what a controller on none
// would get now), or INPUT_NO_PORT.
int32_t input_ports_next_free(const InputSystem* system, uint32_t from);

// Is the controller on this port?
bool input_port_has(const InputSystem* system, uint32_t port, uint32_t controller);

// Puts a controller on a port, after its members (nothing if it is there),
// or takes it off that port only.
void input_port_add(InputSystem* system, uint32_t port, uint32_t controller);
void input_port_remove(InputSystem* system, uint32_t port, uint32_t controller);

// Joins a controller now (as START would), preferring port 1. False if no
// port was free (or it is already on one: nothing changes).
bool input_join(InputSystem* system, uint32_t controller);

// Takes a controller off every port.
void input_leave(InputSystem* system, uint32_t controller);

// The controller on no port, by hand (PORT MANAGER's DISABLED): its START
// joins nothing until it's put on a port again (any input_port_add).
void input_controller_disable(InputSystem* system, uint32_t controller);

// Every port empty, nothing remembered for devices that come back (a new
// game); the keyboard is put back on port 1 if it shares it.
void input_leave_all(InputSystem* system);

// A game played with other devices, one player on each (Andrés, 2026-12-30):
// this device is the player of `port`, its other ports are somebody else's.
// Whoever is on port 1 goes on there and the rest wait on none; START joins
// that port only. INPUT_NO_PORT: over, everybody back where they were (one
// whose device is away, when it returns), and who joined meanwhile as START
// would. The same port again: nothing.
void input_ports_only(InputSystem* system, int32_t port);

// Swaps two ports' members (reordering from the quick menu).
void input_swap_ports(InputSystem* system, uint32_t a, uint32_t b);

// ---------------------------------------------------------------------------
// GUI: who drives the UI (input_ports.cpp)
// ---------------------------------------------------------------------------

// A controller that can be in GUI: a local gamepad's (not the keyboard, a
// mouse, a device that shares port 1 or a game-only one), connected or not.
bool input_gui_eligible(const InputSystem* system, uint32_t controller);

// In GUI now: eligible, connected and flagged.
bool input_controller_in_gui(const InputSystem* system, uint32_t controller);

// Drives the UI: in GUI, or the keyboard or a device that shares port 1
// (always), connected and local.
bool input_controller_drives_ui(const InputSystem* system, uint32_t controller);

// How many connected controllers are in GUI.
uint32_t input_gui_count(const InputSystem* system);

// In or out of GUI. Refuses (false) a controller that isn't eligible, and
// taking out the last connected GUI gamepad; true when it changed.
bool input_gui_set(InputSystem* system, uint32_t controller, bool in);

// ---------------------------------------------------------------------------
// Remaps: core profiles, combos, macros (input_remaps.cpp)
// ---------------------------------------------------------------------------

// The controller's profile for a core (and game: "" = the core's) and
// device, or nullptr. _for makes one.
const InputCoreProfile* input_core_profile(const InputSystem* system, const char* core, const char* game, uint32_t device,
                                           const char* profile_id);
InputCoreProfile*       input_core_profile_for(InputSystem* system, const char* core, const char* game, uint32_t device,
                                               const char* profile_id);

// The profile a controller plays with on a port now: the running game's,
// else the core's; nullptr if neither exists.
const InputCoreProfile* input_active_core_profile(const InputSystem* system, uint32_t controller, uint32_t port);

// Removes a profile (a game's going back to the core's remap).
void input_core_profile_remove(InputSystem* system, const InputCoreProfile* profile);

// A core's remaps for the device `from` are for `to` now, its games' too: the
// core stopped offering `from`. One already there for `to` stays as it is.
void input_core_profiles_move(InputSystem* system, const char* core, uint32_t from, uint32_t to);

// Combos of a core. _add makes one (its id the next free) and returns it;
// _remove also unbinds it from every remap.
const InputCombo* input_combo(const InputSystem* system, const char* core, const char* id);
InputCombo*       input_combo_add(InputSystem* system, const char* core, const char* name, uint16_t buttons);
void              input_combo_remove(InputSystem* system, const char* core, const char* id);

// Macros of a core, the same way.
const InputMacro* input_macro(const InputSystem* system, const char* core, const char* id);
InputMacro*       input_macro_add(InputSystem* system, const char* core, const char* name);
void              input_macro_remove(InputSystem* system, const char* core, const char* id);

// How many frames a macro lasts.
uint32_t input_macro_frames(const InputMacro* macro);

// The bindings a controller plays with on a port now: its own, with the
// RetroPad changes of its custom profile for the running core and the
// port's device.
void input_effective_bindings(const InputSystem* system, uint32_t controller, uint32_t port, InputBindingSet* out);

// ---------------------------------------------------------------------------
// Binding by pressing (input_capture.cpp)
// ---------------------------------------------------------------------------

// Binding by pressing: start waiting on a device, then poll each frame until
// it gives a source (a key or button that wasn't held when it started, or
// an axis half pushed past half from the center that wasn't when it
// started). A key counts at once; a gamepad's control once held
// settings.hold_ms (the frontend shows it meanwhile, to confirm it), and so
// does a modifier key (Shift, Ctrl, Alt...): another key pressed meanwhile is
// the one taken, as the character it types with it (AltGr + a key: '['). Cancel
// to give up. When it ends, what is still held does nothing until let go
// (it doesn't close the window it was for).
void input_capture_begin(InputSystem* system, uint32_t device_id);
bool input_capture_poll(InputSystem* system, uint64_t now_ms, InputSource* source);
void input_capture_cancel(InputSystem* system);

// The gamepad control or modifier key being held to be taken (false if none), and how far
// its hold has come (0 .. 1).
bool  input_capture_candidate(const InputSystem* system, InputSource* source);
float input_capture_hold_progress(const InputSystem* system, uint64_t now_ms);

// ---------------------------------------------------------------------------
// One frame (input_update.cpp, input_game_layer.cpp)
// ---------------------------------------------------------------------------

// One frame: joins, ports of devices that left or came back, hotkey state,
// and what every action says. Call once per frame, then
// input_devices_end_frame(&system->devices).
void input_update(InputSystem* system, uint64_t now_ms, InputFrame* frame);

// Everything held now is ignored until let go, by every controller (the
// frontend changed what has the input: the key that did it, or anything
// held meanwhile, must not act in what comes next). A turned-on modifier
// (ONE HOTKEY / STAYS ON) turns off too.
void input_hold_until_released(InputSystem* system);

// Is this action held on this controller right now (its own bindings)?
bool input_controller_action_held(const InputSystem* system, uint32_t controller, InputAction action);

// The RetroPad buttons a controller holds now through its bindings for a
// port (no layers, combos or macros): what a recording takes.
uint16_t input_controller_pad_buttons(const InputSystem* system, uint32_t controller, uint32_t port);
