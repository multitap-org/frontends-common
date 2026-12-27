#pragma once

// The input router (input_devices, input_bindings, input_config; backends
// like input_sdl feed it): takes input from any source and routes it to the
// game's ports, the UI and the hotkeys. This part: the physical controllers
// and their raw state (keyboard, gamepads, mice, remote pads, a touch pad),
// with no libretro and no SDL in it. A backend (input_sdl for SDL, input_net
// for remote pads, the frontend's own) adds devices and feeds their keys,
// buttons and axes; input_bindings turns that into actions.
//
// Codes:
//   keys     by character: a key that types one is INPUT_KEY_CHARACTER +
//            that character, the others their USB HID usage id (see Keys);
//   buttons  InputButton, by position (SDL's gamepad layout);
//   axes     InputAxis, -1..1 (triggers 0..1);
//   mouse    InputMouseButton (the wheel's two ways as taps), plus its
//            motion and position (in window pixels).
//
// Short taps: a press that comes and goes between two frames is remembered
// (tapped) until input_devices_end_frame(), so it still counts once.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

enum class InputDeviceKind
{
    keyboard,
    gamepad,
    mouse,
};

enum class InputMouseButton
{
    left,
    right,
    middle,
    x1,
    x2,
    wheel_up,     // the wheel: a tap per notch
    wheel_down,
    count,
};

constexpr uint32_t INPUT_MOUSE_BUTTON_COUNT = static_cast<uint32_t>(InputMouseButton::count);

// Keys are by the character they type, not by their place (Andrés,
// 2026-12-21: "todo debe ser por carácter", or the names INPUT shows don't
// match the keyboard). A key that types a character with no modifier is
// INPUT_KEY_CHARACTER + that character: Latin-1, in lower case ('z', '[',
// 'ñ'). The others (F1, Return, Escape, Backspace, Tab, Space, the arrows,
// Shift, the keypad's...) keep their USB HID usage id, below it, which is
// the same on every layout. A key whose character is not Latin-1 (a Cyrillic
// letter) counts as the character the US layout has in its place. A key pressed
// with Shift or AltGr held is also the character it types with it, so [ works
// where it takes AltGr (Andrés, 2026-12-25; input_devices_set_typed).
constexpr uint32_t INPUT_KEY_CHARACTER = 512;
constexpr uint32_t INPUT_KEY_COUNT = INPUT_KEY_CHARACTER + 256;

enum class InputButton
{
    south,
    east,
    west,
    north,
    back,
    guide,
    start,
    left_stick,
    right_stick,
    left_shoulder,
    right_shoulder,
    dpad_up,
    dpad_down,
    dpad_left,
    dpad_right,
    misc1,
    right_paddle1,
    left_paddle1,
    right_paddle2,
    left_paddle2,
    touchpad,
    misc2,          // SDL3's extra buttons; MAP CONTROLLER's L4 / R4 are misc5 / misc6
    misc3,
    misc4,
    misc5,
    misc6,
    count,
};

enum class InputAxis
{
    left_x,
    left_y,
    right_x,
    right_y,
    left_trigger,
    right_trigger,
    count,
};

// An axis this close to an extreme (-1 / 1) counts as pinned there.
constexpr float INPUT_PINNED_AXIS = 0.99f;

enum class InputIgnore
{
    automatic,
    yes,
    no,
};

constexpr uint32_t INPUT_BUTTON_COUNT = static_cast<uint32_t>(InputButton::count);
constexpr uint32_t INPUT_AXIS_COUNT = static_cast<uint32_t>(InputAxis::count);

struct InputDevice
{
    uint32_t        id = 0;          // unique while the program runs (input_devices_add)
    InputDeviceKind kind = InputDeviceKind::keyboard;
    std::string     guid;            // identity across runs: same model = same guid
    std::string     name;            // as the system reports it
    bool            connected = false;

    uint8_t held[INPUT_KEY_COUNT] = {};     // keyboard keys, or buttons (first INPUT_BUTTON_COUNT), or mouse buttons
    uint8_t tapped[INPUT_KEY_COUNT] = {};   // pressed since the last end_frame
    // The last key pressed with a modifier held that types another character
    // with it: its own code and that character's (0: none, or typed_key let go).
    uint16_t typed_key = 0;
    uint16_t typed_code = 0;
    float   axes[INPUT_AXIS_COUNT] = {};
    // Axes pinned at an extreme since the device appeared and never moved:
    // a device that isn't really a gamepad (a keyboard's thumbstick receiver).
    bool    axes_moved = false;
    bool    axes_pinned_at_start = false;
    // SDL calls it a gamepad but it has no face buttons (A / B): a TV
    // remote's keys, a receiver. Looks fake too (input_devices_looks_fake).
    bool    has_face_buttons = true;

    // A gamepad whose d-pad SDL reports as d-pad buttons (false: some pads
    // report it as the left stick, so the defaults use that instead).
    bool    has_dpad = true;

    // The user's word on it: auto = ignored only if it looks fake.
    InputIgnore ignore = InputIgnore::automatic;

    // The frontend's own pad on the screen (piccolo's touch pad, the browser
    // page's): it always drives the interface, and is never in GUI. It joins a
    // port with its START, as any other (Andrés, 2026-12-27).
    bool    screen_pad = false;
    // Put aside for now (a touch pad hidden because a gamepad plays): its place
    // on a port doesn't count, so that gamepad's START gets it.
    bool    aside = false;

    // Only for playing: never the interface, even on port 1, and of the
    // hotkeys only the game's (SAVE STATE, LOAD STATE, FAST FORWARD). Set for
    // remote devices (input_net): someone on the network plays, the menus
    // stay with the people at this machine, except for a peer allowed to
    // drive them (InputNetJoin::interface).
    bool    game_only = false;
    // Where START puts it when it's on no port (Andrés, 2026-12-16, for
    // remote devices): the first free port from `join_from` (0-based); with
    // `join_beside`, port `join_from` itself, beside whoever plays there (the
    // home page's TRY NOW). Invited guests: from port 2.
    uint8_t join_from = 0;
    bool    join_beside = false;
    // A game-only device may use those game hotkeys at all (input_net: only
    // devices with STREAM access or above; Andrés, 2026-11-20).
    bool    game_hotkeys = true;

    // A RetroPad from the network (input_net): the remote app already mapped
    // its controls to the core's RetroPad (Andrés: the phone does the
    // mapping), so the router hands these to the device's port as they are:
    // no bindings, remaps, turbo or combos. START still joins a port.
    bool     retropad = false;
    uint16_t retropad_buttons = 0;        // bit N = RETRO_DEVICE_ID_JOYPAD_N, held now
    uint16_t retropad_tapped = 0;         // went down since the last end_frame (a tap inside one frame counts)
    int16_t  retropad_analog[2][2] = {};  // [left/right][x/y], -0x7fff..0x7fff

    // A mouse: how far it moved since the last end_frame, and where it is
    // in the window (when the system says; not while it is grabbed).
    float   motion_x = 0.0f;
    float   motion_y = 0.0f;
    bool    has_position = false;
    float   position_x = 0.0f;
    float   position_y = 0.0f;

    // Activity, for the UI's light by a device (like a port's LED: Andrés,
    // 2026-12-15, to tell which mouse or keyboard is which): `activity`
    // counts presses, sticks or triggers pushed, mouse motion and wheel
    // notches; input_update notes when it last changed (or something is held).
    uint32_t activity = 0;
    uint32_t activity_seen = 0;
    uint64_t active_ms = 0;   // input_update's now_ms then (0 = not used yet)
};

// How long a device's light stays on after it was used.
constexpr uint64_t INPUT_ACTIVE_MS = 250;

struct InputDevices
{
    std::vector<InputDevice> devices;
    uint32_t                 next_id = 1;
};

// A new device (connected). Returns its id. A device that comes back (same
// guid, disconnected) is reused, so it keeps its id and its port.
uint32_t input_devices_add(InputDevices* devices, InputDeviceKind kind, const char* guid, const char* name);
void     input_devices_disconnect(InputDevices* devices, uint32_t id);

InputDevice*       input_devices_find(InputDevices* devices, uint32_t id);
const InputDevice* input_devices_find_const(const InputDevices* devices, uint32_t id);

// A RetroPad device's state (see InputDevice::retropad).
void input_devices_set_retropad(InputDevices* devices, uint32_t id, uint16_t buttons, const int16_t analog[2][2]);

// Keys (keyboard) and buttons (gamepad) share the code space of `held`.
void input_devices_set_code(InputDevices* devices, uint32_t id, uint32_t code, bool down);
void input_devices_set_axis(InputDevices* devices, uint32_t id, InputAxis axis, float value);
// The key `key` types the character `typed` with the modifiers held: that code goes down or up with it.
void input_devices_set_typed(InputDevices* devices, uint32_t id, uint32_t key, uint32_t typed, bool down);

// A mouse: motion (added up until end_frame), its position, a wheel notch.
void input_devices_add_motion(InputDevices* devices, uint32_t id, float dx, float dy);
void input_devices_set_position(InputDevices* devices, uint32_t id, float x, float y);
void input_devices_wheel(InputDevices* devices, uint32_t id, bool up);

// Releases everything a device holds (focus lost: the key-ups go elsewhere).
void input_devices_release_all(InputDevices* devices, uint32_t id);

// After the frame's input was read: forget the taps and the mice's motion.
void input_devices_end_frame(InputDevices* devices);

// Used in the last INPUT_ACTIVE_MS (its light is on).
bool input_devices_active(const InputDevice* device, uint64_t now_ms);

// Notes the time of each device's last use (input_update calls it).
void input_devices_note_activity(InputDevices* devices, uint64_t now_ms);

// A device as the UI names it, by the rule of input_controller_label
// (input_bindings.h): its name alone, or numbered from 1 when two or more
// have that name ("MOUSE 1", "MOUSE 2").
std::string input_devices_label(const InputDevices* devices, uint32_t id);

// The numbering both labels use: names[index] alone while no other name is
// like it, else numbered from 1 among those of that very name. A name that
// ends in a number is kept as it is and counts as one like the name before
// its number ("KEYBOARD" and "KEYBOARD 2": "KEYBOARD 1"); the numbers taken
// so are skipped ("PHONE", "PHONE 2", "PHONE": 1, 2 and 3).
std::string input_numbered_label(const std::vector<std::string>* names, size_t index);

// A device whose axes sat at an extreme from the start and never moved.
bool input_devices_looks_fake(const InputDevice* device);

// Not used for input: the user said so, or (automatic) it looks fake.
bool input_devices_ignored(const InputDevice* device);

// ---------------------------------------------------------------------------
// Sources: one physical control, and its text form for settings files
// (input_sources.cpp)
// ---------------------------------------------------------------------------

enum class InputSourceType
{
    none,
    key,          // code = a character key or a HID usage (INPUT_KEY_CHARACTER)
    button,       // code = InputButton
    axis_plus,    // code = InputAxis, the positive half
    axis_minus,   // the negative half
    mouse,        // code = InputMouseButton
};

struct InputSource
{
    InputSourceType type = InputSourceType::none;
    uint16_t        code = 0;
    // A key or button pushes an analog action (a stick direction) this far
    // (1..100): D-pad right at 20 = the stick pushed a fifth of the way.
    // Settings text: "button:dpad_right@20". Axes give their own value.
    uint8_t         percent = 100;
    // A key or button on a RetroPad button with turbo: pressed and let go
    // every this many frames while held (0 = no turbo). Text: "button:x*2".
    uint8_t         turbo = 0;
};

// The same control (the percent and the turbo don't count). None is no
// control: it equals nothing, not even another none.
bool input_source_equal(InputSource a, InputSource b);

// How far an axis is pushed toward the source's direction, 0..1 (keys and
// buttons: 0 or 1; taps count as 1).
float input_source_value(const InputDevice* device, InputSource source);

// "key:Z", "key:[", "key:Ñ", "key:Return", "button:south", "axis:left_x+",
// "axis:right_trigger+". Keys with no name are written as their HID usage
// ("key:#101"). False if it doesn't fit.
// Older files had keys by place: "key:#29" (a HID usage) and the names of
// the US layout's places ("key:LeftBracket", "key:Minus"). They are read as
// the character the US layout has there ('z', '[', '-').
bool input_source_format(InputSource source, char* out, size_t out_size);
bool input_source_parse(const char* text, InputSource* source);

// The name a key has in the text form and in the UI: the character itself,
// letters in upper case ("Z", "[", "Ñ"), or the key's name ("Return",
// "F1"...). Nullptr if it has none.
const char* input_key_name(uint32_t code);

// The code of the key that types `character` (any case: 'Z' and 'z' are
// one key). 0 if it is not a printable Latin-1 character; a space is the
// Space key (its HID usage).
uint16_t input_key_character(uint32_t character);

// The character of a character key (lower case), 0 for the others.
uint32_t input_key_character_of(uint32_t code);

// A HID usage as the US layout reads it: 29 (the Z place) is 'z', 47 is
// '['; a usage of a key with no character (F1, the arrows) stays itself.
// For old files, and for keys whose character is not Latin-1.
uint16_t input_key_from_us_usage(uint32_t usage);
