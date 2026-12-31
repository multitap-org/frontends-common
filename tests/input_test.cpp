// Checks the neutral input layer (input_devices, input_bindings, input_config,
// input_layouts, input_hold) with no hardware: sources and their text form,
// joining ports, a gamepad taking the keyboard's port, devices leaving and
// coming back, hotkeys (keyboard rules, HOLD, DOUBLE TAP), combos, the stick
// deadzone, short taps and fake gamepads; input.cfg read and written, binding
// by pressing, core profiles, combos and game remaps, macros, turbo, cursors,
// layouts, pad positions, binding conflicts and the hold timer.
//
// Exit code 0 = all checks passed. Each failure is printed.

#include <cstdio>
#include <cstring>

#include "input_bindings.h"
#include "input_hold.h"
#include "input_config.h"
#include "input_devices.h"
#include "input_layouts.h"
#include "input_sdl.h"
#include "test_check.h"

constexpr uint32_t KEY_Z = INPUT_KEY_CHARACTER + 'z', KEY_X = INPUT_KEY_CHARACTER + 'x', HID_RETURN = 40, HID_F1 = 58, HID_F2 = 59, HID_BACKSPACE = 42, HID_UP = 82, HID_LEFT_SHIFT = 225;
constexpr uint32_t HID_ESCAPE = 41, HID_TAB = 43, HID_SPACE = 44, HID_F5 = 62;
constexpr uint32_t PAD_BIT_B = 1u << 0, PAD_BIT_START = 1u << 3, PAD_BIT_A = 1u << 8;

static InputSource button(InputButton b)
{
    InputSource source = {};
    source.type = InputSourceType::button;
    source.code = static_cast<uint16_t>(b);
    return source;
}

static InputSource key_source(uint32_t code)
{
    InputSource source = {};
    source.type = InputSourceType::key;
    source.code = static_cast<uint16_t>(code);
    return source;
}

static InputSource axis(InputAxis a, bool plus)
{
    InputSource source = {};
    source.type = plus ? InputSourceType::axis_plus : InputSourceType::axis_minus;
    source.code = static_cast<uint16_t>(a);
    return source;
}

static void gamepad_bindings(InputBindingSet* set)
{
    *set = InputBindingSet{};
    input_bind(set, InputAction::pad_b, button(InputButton::south));
    input_bind(set, InputAction::pad_a, button(InputButton::east));
    input_bind(set, InputAction::pad_start, button(InputButton::start));
    input_bind(set, InputAction::pad_select, button(InputButton::back));
    input_bind(set, InputAction::pad_left_x_plus, axis(InputAxis::left_x, true));
    input_bind(set, InputAction::pad_left_x_minus, axis(InputAxis::left_x, false));
    input_bind(set, InputAction::pad_left_y_plus, axis(InputAxis::left_y, true));
    input_bind(set, InputAction::pad_left_y_minus, axis(InputAxis::left_y, false));
    input_bind(set, InputAction::hotkey_enable, button(InputButton::back));
    input_bind(set, InputAction::hotkey_menu, button(InputButton::start));
}

// One frame: update, then forget the taps (as a frontend does).
static void frame(InputSystem* system, uint64_t now_ms, InputFrame* out)
{
    input_update(system, now_ms, out);
    input_devices_end_frame(&system->devices);
}

static void test_sources()
{
    char text[64] = {};
    InputSource source = {};
    check(input_source_parse("key:Return", &source) && source.type == InputSourceType::key && source.code == HID_RETURN,
          "sources: key by name");
    check(input_source_format(source, text, sizeof(text)) && std::strcmp(text, "key:Return") == 0, "sources: key written back");
    check(input_source_parse("key:#250", &source) && source.code == 250, "sources: key by number");
    check(input_source_format(source, text, sizeof(text)) && std::strcmp(text, "key:#250") == 0, "sources: number written back");
    check(input_source_parse("button:left_shoulder", &source) && source.type == InputSourceType::button &&
              source.code == static_cast<uint16_t>(InputButton::left_shoulder),
          "sources: button");
    check(input_source_parse("axis:right_trigger+", &source) && source.type == InputSourceType::axis_plus &&
              source.code == static_cast<uint16_t>(InputAxis::right_trigger),
          "sources: axis");
    check(input_source_format(source, text, sizeof(text)) && std::strcmp(text, "axis:right_trigger+") == 0, "sources: axis written back");
    check(!input_source_parse("key:NoSuchKey", &source), "sources: unknown key refused");
    check(!input_source_parse("axis:left_x", &source), "sources: axis without direction refused");
    check(!input_source_parse("wheel:up", &source), "sources: unknown type refused");

    // A percent on a key or button: how far it pushes a stick.
    check(input_source_parse("button:dpad_right@20", &source) && source.type == InputSourceType::button &&
              source.code == static_cast<uint16_t>(InputButton::dpad_right) && source.percent == 20,
          "sources: a percent");
    check(input_source_format(source, text, sizeof(text)) && std::strcmp(text, "button:dpad_right@20") == 0,
          "sources: a percent written back");
    InputSource full = source;
    full.percent = 100;
    check(input_source_equal(source, full), "sources: the percent isn't part of the control");
    check(!input_source_equal(InputSource{}, InputSource{}) && !input_source_equal(InputSource{}, full) &&
              !input_source_equal(full, InputSource{}),
          "sources: none is no control, it equals nothing");
    check(input_source_format(full, text, sizeof(text)) && std::strcmp(text, "button:dpad_right") == 0,
          "sources: 100 % isn't written");
    check(!input_source_parse("button:dpad_right@0", &source) && !input_source_parse("button:dpad_right@101", &source) &&
              !input_source_parse("button:dpad_right@", &source),
          "sources: a percent out of 1..100 refused");
    InputDevice device = {};
    device.held[static_cast<uint32_t>(InputButton::dpad_right)] = 1;
    InputSource walk = {};
    input_source_parse("button:dpad_right@20", &walk);
    float value = input_source_value(&device, walk);
    check(value > 0.19f && value < 0.21f, "sources: a button at 20 % gives 0.2");

    // An action's sources as rows.
    InputSource rows[INPUT_SOURCES_PER_ACTION] = {};
    InputSource up = {};
    input_source_parse("button:dpad_up", &up);
    InputSource stick = {};
    input_source_parse("axis:left_y-", &stick);
    InputSource north = {};
    input_source_parse("button:north", &north);
    input_sources_set(rows, 0, up);
    input_sources_set(rows, 1, stick);
    check(input_sources_count(rows) == 2 && input_source_equal(rows[1], stick), "rows: a second row added");
    input_sources_set(rows, 0, north);
    check(input_sources_count(rows) == 2 && input_source_equal(rows[0], north), "rows: a row replaced");
    input_sources_set(rows, 2, north);
    check(input_sources_count(rows) == 2 && input_source_equal(rows[0], stick) && input_source_equal(rows[1], north),
          "rows: the same control moves, not repeated");
    input_sources_remove(rows, 0);
    check(input_sources_count(rows) == 1 && input_source_equal(rows[0], north), "rows: removed, the rest moves up");
    InputSource one_way[INPUT_SOURCES_PER_ACTION] = {up, stick};
    InputSource other_way[INPUT_SOURCES_PER_ACTION] = {stick, up};
    InputSource nothing[INPUT_SOURCES_PER_ACTION] = {};
    check(input_sources_same(one_way, other_way) && input_sources_same(nothing, nothing), "rows: the same sources in any order");
    check(!input_sources_same(one_way, rows) && !input_sources_same(rows, one_way) && !input_sources_same(nothing, rows) &&
              !input_sources_same(rows, nothing),
          "rows: one more or another isn't the same");

    InputAction action = InputAction::count;
    check(input_action_parse("hotkey.menu", &action) && action == InputAction::hotkey_menu, "actions: by name");
    action = InputAction::count;
    check(input_action_parse("hotkey.quick_menu", &action) && action == InputAction::hotkey_menu,
          "actions: QUICK MENU's old name is MENU");
    check(std::strcmp(input_action_name(InputAction::hotkey_menu), "hotkey.menu") == 0, "actions: MENU's name");
    check(std::strcmp(input_action_name(InputAction::pad_l2), "pad.l2") == 0, "actions: name");
}

static void test_keyboard_join_and_play()
{
    InputSystem* system = new InputSystem{};
    system->settings.keyboard_shares_port1 = false;
    uint32_t keyboard = input_devices_add(&system->devices, InputDeviceKind::keyboard, "keyboard", "Keyboard");
    InputBindingSet keys = {};
    input_default_keyboard_bindings(&keys);
    input_add_controller(system, keyboard, "Keyboard", &keys);
    InputFrame out = {};

    input_devices_set_code(&system->devices, keyboard, KEY_Z, true);
    frame(system, 0, &out);
    check(out.pad_buttons[0] == 0, "keyboard: nothing before joining");

    input_devices_set_code(&system->devices, keyboard, HID_RETURN, true);
    frame(system, 16, &out);
    check(out.joined_port == 0 && input_port_has(system, 0, 0), "keyboard: START joins port 1");
    check((out.pad_buttons[0] & PAD_BIT_START) == 0, "keyboard: the joining START isn't the game's");
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, false);
    frame(system, 32, &out);
    check((out.pad_buttons[0] & PAD_BIT_B) != 0, "keyboard: Z is B once joined");

    input_devices_set_code(&system->devices, keyboard, HID_RETURN, true);
    frame(system, 48, &out);
    check((out.pad_buttons[0] & PAD_BIT_START) != 0, "keyboard: START reaches the game after joining");
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, false);

    // DISABLED by hand (PORT MANAGER), then Enter: Enter is START, and it
    // joined the keyboard again (Andrés, 2026-12-17). It stays off a port.
    input_controller_disable(system, 0);
    check(input_controller_port(system, 0) == INPUT_NO_PORT, "disabled: on no port");
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, true);
    frame(system, 50, &out);
    check(out.joined_port == INPUT_NO_PORT && input_controller_port(system, 0) == INPUT_NO_PORT,
          "disabled: Enter (START) doesn't join it again");
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, false);
    frame(system, 52, &out);
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, true);
    frame(system, 54, &out);
    check(input_controller_port(system, 0) == INPUT_NO_PORT, "disabled: nor a later Enter");
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, false);
    frame(system, 56, &out);
    input_port_add(system, 0, 0);   // put back on port 1 by hand
    check(!system->controllers[0].disabled && input_controller_port(system, 0) == 0, "disabled: back on a port, it's on");
    input_port_remove(system, 0, 0);
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, true);
    frame(system, 58, &out);
    check(out.joined_port == 0, "disabled: ...and its START joins again once off a port another way");
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, false);
    frame(system, 60, &out);

    // A tap shorter than a frame still counts once.
    input_devices_set_code(&system->devices, keyboard, KEY_X, true);
    input_devices_set_code(&system->devices, keyboard, KEY_X, false);
    frame(system, 64, &out);
    check((out.pad_buttons[0] & PAD_BIT_A) != 0, "keyboard: a short tap counts");
    frame(system, 80, &out);
    check((out.pad_buttons[0] & PAD_BIT_A) == 0, "keyboard: ...once");

    // The keyboard's hotkeys fire by themselves in the game (no HOTKEY MODE, B8).
    input_devices_set_code(&system->devices, keyboard, HID_ESCAPE, true);
    frame(system, 96, &out);
    check(out.pressed[static_cast<uint32_t>(InputAction::hotkey_menu)], "keyboard: Escape alone is the menu");
    check(system->controllers[0].layer == InputLayer::game, "keyboard: ...from the GAME layer");
    input_devices_set_code(&system->devices, keyboard, HID_ESCAPE, false);
    frame(system, 112, &out);
    input_devices_set_code(&system->devices, keyboard, HID_LEFT_SHIFT, true);
    input_devices_set_code(&system->devices, keyboard, HID_ESCAPE, true);
    frame(system, 128, &out);
    check(out.pressed[static_cast<uint32_t>(InputAction::hotkey_menu)], "keyboard: Shift + Escape is the menu");
    check(system->controllers[0].layer == InputLayer::hotkey, "keyboard: in the HOTKEY layer with Shift");
    input_devices_set_code(&system->devices, keyboard, KEY_Z, true);
    frame(system, 144, &out);
    check(out.pad_buttons[0] == 0, "keyboard: no RetroPad in the HOTKEY layer");
    input_devices_set_code(&system->devices, keyboard, HID_LEFT_SHIFT, false);
    input_devices_set_code(&system->devices, keyboard, HID_ESCAPE, false);
    frame(system, 160, &out);
    check(out.pad_buttons[0] == 0, "keyboard: back in the game, Z held since the switch is ignored");
    input_devices_set_code(&system->devices, keyboard, KEY_Z, false);
    frame(system, 176, &out);
    input_devices_set_code(&system->devices, keyboard, KEY_Z, true);
    frame(system, 192, &out);
    check((out.pad_buttons[0] & PAD_BIT_B) != 0, "keyboard: pressed again, it plays");
    delete system;
}

// The keyboard has no HOTKEY MODE (B8): its hotkeys fire alone in the game,
// except PAUSE (Enter is START too: Shift + Enter); a STAYS ON mode left in
// its profile acts as HOLD. GAME FOCUS: no hotkey at all, every key the game's.
static void test_keyboard_game_focus()
{
    InputSystem* system = new InputSystem{};
    uint32_t keyboard = input_devices_add(&system->devices, InputDeviceKind::keyboard, "keyboard", "Keyboard");
    InputBindingSet keys = {};
    input_default_keyboard_bindings(&keys);
    input_add_controller(system, keyboard, "Keyboard", &keys);
    system->controllers[0].hotkey_mode = InputHotkeyMode::stays_on;
    input_join(system, 0);
    InputFrame out = {};
    uint32_t pause = static_cast<uint32_t>(InputAction::hotkey_pause);
    uint32_t menu = static_cast<uint32_t>(InputAction::hotkey_menu);
    uint32_t ports = static_cast<uint32_t>(InputAction::hotkey_ports);
    frame(system, 0, &out);

    input_devices_set_code(&system->devices, keyboard, HID_ESCAPE, true);
    frame(system, 16, &out);
    check(out.pressed[menu], "focus off: Escape alone is MENU in the game");
    input_devices_set_code(&system->devices, keyboard, HID_ESCAPE, false);
    input_devices_set_code(&system->devices, keyboard, HID_F5, true);
    frame(system, 32, &out);
    check(out.pressed[ports], "focus off: F5 alone is PORTS");
    input_devices_set_code(&system->devices, keyboard, HID_F5, false);
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, true);
    frame(system, 48, &out);
    check(!out.pressed[pause] && (out.pad_buttons[0] & PAD_BIT_START) != 0, "focus off: Enter alone is START, not PAUSE");
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, false);
    frame(system, 64, &out);
    input_devices_set_code(&system->devices, keyboard, HID_LEFT_SHIFT, true);
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, true);
    frame(system, 80, &out);
    check(out.pressed[pause], "focus off: Shift + Enter is PAUSE");
    input_devices_set_code(&system->devices, keyboard, HID_LEFT_SHIFT, false);
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, false);
    frame(system, 96, &out);

    // F2 saves; Shift + F2 undoes that save (Andrés, 2026-12-25).
    uint32_t save = static_cast<uint32_t>(InputAction::hotkey_save_state);
    uint32_t undo = static_cast<uint32_t>(InputAction::hotkey_undo_save_state);
    input_devices_set_code(&system->devices, keyboard, HID_F2, true);
    frame(system, 98, &out);
    check(out.pressed[save] && !out.pressed[undo], "the undos: F2 alone saves");
    input_devices_set_code(&system->devices, keyboard, HID_F2, false);
    frame(system, 100, &out);
    input_devices_set_code(&system->devices, keyboard, HID_LEFT_SHIFT, true);
    input_devices_set_code(&system->devices, keyboard, HID_F2, true);
    frame(system, 102, &out);
    check(out.pressed[undo] && !out.pressed[save], "the undos: Shift + F2 undoes the save");
    input_devices_set_code(&system->devices, keyboard, HID_F2, false);
    input_devices_set_code(&system->devices, keyboard, HID_LEFT_SHIFT, false);
    frame(system, 104, &out);

    // STAYS ON in the keyboard's profile: a double tap of Shift turns nothing on.
    input_devices_set_code(&system->devices, keyboard, HID_LEFT_SHIFT, true);
    frame(system, 112, &out);
    input_devices_set_code(&system->devices, keyboard, HID_LEFT_SHIFT, false);
    frame(system, 128, &out);
    input_devices_set_code(&system->devices, keyboard, HID_LEFT_SHIFT, true);
    frame(system, 144, &out);
    input_devices_set_code(&system->devices, keyboard, HID_LEFT_SHIFT, false);
    frame(system, 160, &out);
    check(!system->controllers[0].modifier_on, "keyboard: no STAYS ON (always HOLD)");
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, true);
    frame(system, 176, &out);
    check(!out.pressed[pause], "keyboard: Enter after a double tap of Shift is no PAUSE");
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, false);
    frame(system, 192, &out);

    // GAME FOCUS: no hotkey alone nor with Shift; the RetroPad still plays.
    system->settings.keyboard_game_focus = true;
    input_devices_set_code(&system->devices, keyboard, HID_ESCAPE, true);
    frame(system, 208, &out);
    check(!out.pressed[menu], "focus on: Escape is no hotkey");
    input_devices_set_code(&system->devices, keyboard, HID_ESCAPE, false);
    frame(system, 224, &out);
    input_devices_set_code(&system->devices, keyboard, HID_LEFT_SHIFT, true);
    input_devices_set_code(&system->devices, keyboard, HID_ESCAPE, true);
    frame(system, 240, &out);
    check(!out.pressed[menu] && system->controllers[0].layer == InputLayer::game, "focus on: Shift + Escape is no hotkey either");
    input_devices_set_code(&system->devices, keyboard, HID_LEFT_SHIFT, false);
    input_devices_set_code(&system->devices, keyboard, HID_ESCAPE, false);
    input_devices_set_code(&system->devices, keyboard, KEY_Z, true);
    frame(system, 256, &out);
    check((out.pad_buttons[0] & PAD_BIT_B) != 0, "focus on: Z still plays B");
    input_devices_set_code(&system->devices, keyboard, KEY_Z, false);
    frame(system, 272, &out);

    // Off again: Escape is the menu.
    system->settings.keyboard_game_focus = false;
    input_devices_set_code(&system->devices, keyboard, HID_ESCAPE, true);
    frame(system, 288, &out);
    check(out.pressed[menu], "focus off again: Escape is the menu");
    delete system;
}

// Tab is the keyboard's RESET (Andrés, 2026-12-04), in the interface.
static void test_keyboard_reset_key()
{
    InputBindingSet keys = {};
    input_default_keyboard_bindings(&keys);
    const InputSource* reset = keys.sources[static_cast<uint32_t>(InputAction::ui_reset)];
    check(reset[0].type == InputSourceType::key && reset[0].code == HID_TAB, "defaults: Tab is RESET");
    InputSource tab = key_source(HID_TAB);
    for (uint32_t a = 0; a < INPUT_ACTION_COUNT; a++)
    {
        if (a == static_cast<uint32_t>(InputAction::ui_reset))
        {
            continue;
        }
        for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
        {
            if (keys.sources[a][s].type != InputSourceType::none && input_source_equal(keys.sources[a][s], tab))
            {
                check(false, "defaults: Tab is nothing else");
            }
        }
    }

    InputSystem* system = new InputSystem{};
    uint32_t keyboard = input_devices_add(&system->devices, InputDeviceKind::keyboard, "keyboard", "Keyboard");
    input_add_controller(system, keyboard, "Keyboard", &keys);
    system->settings.ui_active = true;
    InputFrame out = {};
    frame(system, 0, &out);
    input_devices_set_code(&system->devices, keyboard, HID_TAB, true);
    frame(system, 16, &out);
    check(out.pressed[static_cast<uint32_t>(InputAction::ui_reset)], "interface: Tab is RESET");
    delete system;
}

// keyboard_hotkeys_free (piccolo's MAIN MENU): the keyboard's hotkeys
// without Shift in the interface, except keys the interface uses; and
// input_hold_until_released.
static void test_keyboard_hotkeys_free()
{
    InputSystem* system = new InputSystem{};
    uint32_t keyboard = input_devices_add(&system->devices, InputDeviceKind::keyboard, "keyboard", "Keyboard");
    InputBindingSet keys = {};
    input_default_keyboard_bindings(&keys);
    input_add_controller(system, keyboard, "Keyboard", &keys);
    InputFrame out = {};
    system->settings.ui_active = true;
    frame(system, 0, &out);

    input_devices_set_code(&system->devices, keyboard, HID_F2, true);
    frame(system, 16, &out);
    check(!out.pressed[static_cast<uint32_t>(InputAction::hotkey_save_state)], "free: off, F2 alone is no hotkey in the UI");
    input_devices_set_code(&system->devices, keyboard, HID_F2, false);
    input_devices_set_code(&system->devices, keyboard, 68, true);
    frame(system, 24, &out);
    check(out.pressed[static_cast<uint32_t>(InputAction::hotkey_fullscreen)], "free: off, FULLSCREEN is free all the same");
    input_devices_set_code(&system->devices, keyboard, 68, false);
    input_devices_set_code(&system->devices, keyboard, 63, true);
    input_devices_set_code(&system->devices, keyboard, HID_F1, true);
    frame(system, 28, &out);
    check(out.pressed[static_cast<uint32_t>(InputAction::hotkey_grab_mouse)] && out.pressed[static_cast<uint32_t>(InputAction::hotkey_help)],
          "free: off, MOUSE GRAB and HELP too");
    input_devices_set_code(&system->devices, keyboard, 63, false);
    input_devices_set_code(&system->devices, keyboard, HID_F1, false);
    frame(system, 32, &out);

    system->settings.keyboard_hotkeys_free = true;
    input_devices_set_code(&system->devices, keyboard, HID_F2, true);
    frame(system, 48, &out);
    check(out.pressed[static_cast<uint32_t>(InputAction::hotkey_save_state)], "free: F2 alone saves");
    check(!out.pressed[static_cast<uint32_t>(InputAction::hotkey_undo_save_state)], "free: ...and undoes nothing");
    check(!out.pressed[static_cast<uint32_t>(InputAction::ui_alternate)], "free: F2 is not ALTERNATE");
    input_devices_set_code(&system->devices, keyboard, HID_F2, false);
    input_devices_set_code(&system->devices, keyboard, HID_SPACE, true);
    frame(system, 64, &out);
    check(out.pressed[static_cast<uint32_t>(InputAction::ui_alternate)], "free: Space is ALTERNATE");
    check(!out.held[static_cast<uint32_t>(InputAction::hotkey_fast_forward)], "free: ...and the interface keeps it from FAST FORWARD");
    input_devices_set_code(&system->devices, keyboard, HID_SPACE, false);
    input_devices_set_code(&system->devices, keyboard, HID_ESCAPE, true);
    frame(system, 80, &out);
    check(out.pressed[static_cast<uint32_t>(InputAction::ui_back)] && !out.pressed[static_cast<uint32_t>(InputAction::hotkey_menu)],
          "free: Escape stays BACK (the interface keeps its keys)");
    input_devices_set_code(&system->devices, keyboard, HID_ESCAPE, false);
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, true);
    frame(system, 96, &out);
    check(out.pressed[static_cast<uint32_t>(InputAction::ui_accept)] && !out.pressed[static_cast<uint32_t>(InputAction::hotkey_pause)],
          "free: Enter stays ACCEPT, not PAUSE");
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, false);
    frame(system, 112, &out);
    input_devices_set_code(&system->devices, keyboard, HID_LEFT_SHIFT, true);
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, true);
    frame(system, 128, &out);
    check(out.pressed[static_cast<uint32_t>(InputAction::hotkey_pause)], "free: Shift + Enter is PAUSE");
    input_devices_set_code(&system->devices, keyboard, HID_LEFT_SHIFT, false);
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, false);
    frame(system, 144, &out);

    // Held across a change of what has the input: ignored until let go.
    input_devices_set_code(&system->devices, keyboard, HID_UP, true);
    frame(system, 160, &out);
    check(out.held[static_cast<uint32_t>(InputAction::ui_up)], "hold: UP held drives the UI");
    input_hold_until_released(system);
    frame(system, 176, &out);
    check(!out.held[static_cast<uint32_t>(InputAction::ui_up)], "hold: after the change it's ignored");
    input_devices_set_code(&system->devices, keyboard, HID_UP, false);
    frame(system, 192, &out);
    input_devices_set_code(&system->devices, keyboard, HID_UP, true);
    frame(system, 208, &out);
    check(out.pressed[static_cast<uint32_t>(InputAction::ui_up)], "hold: pressed again, it counts");
    delete system;
}

static void test_split_keyboard()
{
    InputSystem* system = new InputSystem{};
    system->settings.keyboard_shares_port1 = false;
    uint32_t keyboard = input_devices_add(&system->devices, InputDeviceKind::keyboard, "keyboard", "Keyboard");
    InputBindingSet left = {};
    input_default_keyboard_bindings(&left);
    InputBindingSet right = {};
    InputSource up = {};
    up.type = InputSourceType::key;
    up.code = HID_UP;
    InputSource f1 = {};
    f1.type = InputSourceType::key;
    f1.code = HID_F1;
    input_bind(&right, InputAction::pad_start, f1);
    input_bind(&right, InputAction::pad_up, up);
    input_add_controller(system, keyboard, "Keyboard 1", &left);
    input_add_controller(system, keyboard, "Keyboard 2", &right);
    InputFrame out = {};

    input_devices_set_code(&system->devices, keyboard, HID_RETURN, true);
    frame(system, 0, &out);
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, false);
    input_devices_set_code(&system->devices, keyboard, HID_F1, true);
    frame(system, 16, &out);
    check(input_port_has(system, 0, 0) && input_port_has(system, 1, 1), "split keyboard: two controllers on two ports");
    delete system;
}

static void test_shared_port_and_reconnects()
{
    InputSystem* system = new InputSystem{};
    uint32_t keyboard = input_devices_add(&system->devices, InputDeviceKind::keyboard, "keyboard", "Keyboard");
    uint32_t pad = input_devices_add(&system->devices, InputDeviceKind::gamepad, "pad-guid", "Pad");
    InputBindingSet keys = {};
    input_default_keyboard_bindings(&keys);
    InputBindingSet pad_set = {};
    gamepad_bindings(&pad_set);
    uint32_t keyboard_controller = input_add_controller(system, keyboard, "Keyboard", &keys);
    uint32_t pad_controller = input_add_controller(system, pad, "Pad", &pad_set);
    InputFrame out = {};

    // Nobody is on a port by itself (Andrés, 2026-12-27).
    input_devices_set_code(&system->devices, keyboard, KEY_Z, true);
    frame(system, 0, &out);
    check(out.pad_buttons[0] == 0 && system->ports[0].empty(), "nobody: the keyboard isn't on port 1 by itself");
    input_devices_set_code(&system->devices, keyboard, KEY_Z, false);
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, true);
    frame(system, 8, &out);
    check(out.joined_port == 0 && input_port_has(system, 0, keyboard_controller), "nobody: its START joins port 1");
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, false);

    // A gamepad does nothing until START; then it's on port 1 too, with the keyboard (one player's).
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::south), true);
    frame(system, 16, &out);
    check(out.pad_buttons[0] == 0, "shared: a gamepad that hasn't joined does nothing");
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::south), false);
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::start), true);
    frame(system, 32, &out);
    check(out.joined_port == 0 && input_port_has(system, 0, pad_controller), "shared: the gamepad joins port 1 (only the keyboard there)");
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::start), false);
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::east), true);
    input_devices_set_code(&system->devices, keyboard, KEY_Z, true);
    frame(system, 48, &out);
    check((out.pad_buttons[0] & (PAD_BIT_A | PAD_BIT_B)) == (PAD_BIT_A | PAD_BIT_B), "shared: both press port 1");
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::east), false);
    input_devices_set_code(&system->devices, keyboard, KEY_Z, false);

    // Joining works with the UI up; only port 1's gamepad drives the UI.
    system->settings.ui_active = true;
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::dpad_down), true);
    frame(system, 64, &out);
    check(!out.gamepad_held[static_cast<uint32_t>(InputAction::ui_down)], "ui: a gamepad without ui bindings doesn't drive it");
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::dpad_down), false);
    system->settings.ui_active = false;
    frame(system, 72, &out);

    // Unplugged: port freed and reported; plugged back: same port, same id.
    input_devices_disconnect(&system->devices, pad);
    frame(system, 80, &out);
    check(!input_port_has(system, 0, pad_controller) && out.left_port == 0 && out.left_controller == static_cast<int32_t>(pad_controller),
          "reconnect: unplugging frees the port and says so");
    uint32_t again = input_devices_add(&system->devices, InputDeviceKind::gamepad, "pad-guid", "Pad");
    check(again == pad, "reconnect: same device id");
    frame(system, 96, &out);
    check(input_port_has(system, 0, pad_controller), "reconnect: back on its port");

    // The keyboard taken off: it needs START again.
    input_leave(system, keyboard_controller);
    input_devices_set_code(&system->devices, keyboard, KEY_Z, true);
    frame(system, 112, &out);
    check((out.pad_buttons[0] & PAD_BIT_B) == 0, "taken off: the keyboard plays only after joining");
    input_devices_set_code(&system->devices, keyboard, KEY_Z, false);
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, true);
    frame(system, 128, &out);
    check(out.joined_port == 0 && input_port_has(system, 0, keyboard_controller) && input_port_has(system, 0, pad_controller),
          "taken off: START puts it on port 1 again, beside the gamepad");
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, false);
    frame(system, 136, &out);

    // A split keyboard's second player goes to a port of its own, never the first's.
    InputBindingSet second_keys = {};
    input_bind(&second_keys, InputAction::pad_start, InputSource{InputSourceType::key, HID_BACKSPACE});
    uint32_t second = input_add_controller(system, keyboard, "Keyboard 2", &second_keys);
    input_devices_set_code(&system->devices, keyboard, HID_BACKSPACE, true);
    frame(system, 138, &out);
    check(input_controller_port(system, second) == 1, "shared: the split keyboard's second player joins port 2");
    input_devices_set_code(&system->devices, keyboard, HID_BACKSPACE, false);
    input_leave(system, second);
    frame(system, 140, &out);

    // Without sharing, it takes a port of its own.
    system->settings.keyboard_shares_port1 = false;
    input_leave(system, keyboard_controller);
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, true);
    frame(system, 144, &out);
    check(!input_port_has(system, 0, keyboard_controller) && input_port_has(system, 1, keyboard_controller),
          "not shared: START puts it on the next free port");

    input_swap_ports(system, 0, 1);
    check(input_port_has(system, 0, keyboard_controller) && input_port_has(system, 1, pad_controller), "swap: ports reordered");
    delete system;
}

static void test_gamepad_hotkeys()
{
    InputSystem* system = new InputSystem{};
    uint32_t pad = input_devices_add(&system->devices, InputDeviceKind::gamepad, "pad-guid", "Pad");
    InputBindingSet pad_set = {};
    gamepad_bindings(&pad_set);
    uint32_t controller = input_add_controller(system, pad, "Pad", &pad_set);
    input_join(system, controller);
    InputFrame out = {};
    uint32_t menu = static_cast<uint32_t>(InputAction::hotkey_menu);
    uint32_t back = static_cast<uint32_t>(InputButton::back);
    uint32_t start = static_cast<uint32_t>(InputButton::start);

    // START alone: the game's, not a hotkey.
    input_devices_set_code(&system->devices, pad, start, true);
    frame(system, 0, &out);
    check(!out.pressed[menu] && (out.pad_buttons[0] & PAD_BIT_START) != 0, "hold: START alone is the game's");
    input_devices_set_code(&system->devices, pad, start, false);
    frame(system, 16, &out);

    // A quick SELECT tap reaches the game.
    input_devices_set_code(&system->devices, pad, back, true);
    frame(system, 32, &out);
    check((out.pad_buttons[0] & (1u << 2)) != 0, "hold: a quick SELECT reaches the game");
    // Held past the delay: the RetroPad goes quiet, SELECT+START = the menu.
    frame(system, 200, &out);
    check(out.pad_buttons[0] == 0, "hold: RetroPad quiet while enable is held");
    check(out.gamepad_enable_alone, "hold: SELECT held alone is reported (port 1)");
    input_devices_set_code(&system->devices, pad, start, true);
    frame(system, 216, &out);
    check(out.pressed[menu], "hold: SELECT+START is the menu");
    check(!out.gamepad_enable_alone, "hold: not alone once a hotkey fired with it");
    input_devices_set_code(&system->devices, pad, start, false);
    input_devices_set_code(&system->devices, pad, back, false);
    frame(system, 232, &out);

    // ONE HOTKEY: a double tap of SELECT turns hotkeys on for one hotkey.
    system->controllers[controller].hotkey_mode = InputHotkeyMode::one_hotkey;
    input_devices_set_code(&system->devices, pad, back, true);
    frame(system, 1000, &out);
    input_devices_set_code(&system->devices, pad, back, false);
    frame(system, 1050, &out);
    input_devices_set_code(&system->devices, pad, back, true);
    frame(system, 1100, &out);
    input_devices_set_code(&system->devices, pad, back, false);
    frame(system, 1150, &out);
    check(system->controllers[controller].layer == InputLayer::hotkey, "one hotkey: on after a double tap");
    check(out.pad_buttons[0] == 0, "one hotkey: no RetroPad while on");
    input_devices_set_code(&system->devices, pad, start, true);
    frame(system, 1200, &out);
    check(out.pressed[menu], "one hotkey: START fires the hotkey");
    input_devices_set_code(&system->devices, pad, start, false);
    frame(system, 1216, &out);
    check(system->controllers[controller].layer == InputLayer::game, "one hotkey: back to the game after one");
    input_devices_set_code(&system->devices, pad, start, true);
    frame(system, 1232, &out);
    check(!out.pressed[menu] && (out.pad_buttons[0] & PAD_BIT_START) != 0, "one hotkey: START is the game's again");
    input_devices_set_code(&system->devices, pad, start, false);
    frame(system, 1248, &out);

    // Slow taps don't turn it on; it turns itself off after a while.
    input_devices_set_code(&system->devices, pad, back, true);
    frame(system, 3000, &out);
    input_devices_set_code(&system->devices, pad, back, false);
    frame(system, 3100, &out);
    input_devices_set_code(&system->devices, pad, back, true);
    frame(system, 3500, &out);
    check(system->controllers[controller].layer != InputLayer::hotkey, "one hotkey: slow taps don't turn it on");
    input_devices_set_code(&system->devices, pad, back, false);
    frame(system, 3550, &out);
    input_devices_set_code(&system->devices, pad, back, true);
    frame(system, 3600, &out);
    input_devices_set_code(&system->devices, pad, back, false);
    frame(system, 3650, &out);
    check(system->controllers[controller].layer == InputLayer::hotkey, "one hotkey: on again");
    frame(system, 7000, &out);
    check(system->controllers[controller].layer == InputLayer::game, "one hotkey: times out");

    // STAYS ON: on after a double tap, through hotkeys, off after another.
    system->controllers[controller].hotkey_mode = InputHotkeyMode::stays_on;
    for (uint64_t t = 8000; t <= 8150; t += 50)
    {
        input_devices_set_code(&system->devices, pad, back, (t / 50) % 2 == 0);
        frame(system, t, &out);
    }
    check(system->controllers[controller].layer == InputLayer::hotkey, "stays on: on after a double tap");
    input_devices_set_code(&system->devices, pad, start, true);
    frame(system, 8200, &out);
    input_devices_set_code(&system->devices, pad, start, false);
    frame(system, 8250, &out);
    check(out.pressed[menu] || system->controllers[controller].layer == InputLayer::hotkey, "stays on: a hotkey fires");
    check(system->controllers[controller].layer == InputLayer::hotkey, "stays on: still on after a hotkey");
    for (uint64_t t = 9000; t <= 9150; t += 50)
    {
        input_devices_set_code(&system->devices, pad, back, (t / 50) % 2 == 0);
        frame(system, t, &out);
    }
    check(system->controllers[controller].layer == InputLayer::game, "stays on: off after another double tap");
    delete system;
}

// A button held for the game when the hotkeys come on isn't a hotkey until
// it's pressed again.
static void test_held_into_hotkeys()
{
    InputSystem* system = new InputSystem{};
    uint32_t pad = input_devices_add(&system->devices, InputDeviceKind::gamepad, "pad-guid", "Pad");
    InputBindingSet pad_set = {};
    gamepad_bindings(&pad_set);
    input_bind(&pad_set, InputAction::pad_r, button(InputButton::right_shoulder));
    input_bind(&pad_set, InputAction::hotkey_fast_forward, button(InputButton::right_shoulder));
    uint32_t controller = input_add_controller(system, pad, "Pad", &pad_set);
    input_join(system, controller);
    InputFrame out = {};
    uint32_t fast = static_cast<uint32_t>(InputAction::hotkey_fast_forward);
    uint32_t shoulder = static_cast<uint32_t>(InputButton::right_shoulder);
    uint32_t back = static_cast<uint32_t>(InputButton::back);

    input_devices_set_code(&system->devices, pad, shoulder, true);
    frame(system, 0, &out);
    input_devices_set_code(&system->devices, pad, back, true);
    frame(system, 16, &out);
    frame(system, 300, &out);
    check(system->controllers[controller].layer == InputLayer::hotkey, "held into hotkeys: SELECT turns them on");
    check(!out.held[fast] && !out.pressed[fast], "held into hotkeys: the R held for the game isn't FAST FORWARD");
    input_devices_set_code(&system->devices, pad, shoulder, false);
    frame(system, 316, &out);
    check(system->controllers[controller].layer == InputLayer::hotkey, "held into hotkeys: SELECT still holds them on");
    input_devices_set_code(&system->devices, pad, shoulder, true);
    frame(system, 332, &out);
    check(out.held[fast] && out.pressed[fast], "held into hotkeys: pressed again it is");
    delete system;
}

static void test_combo_and_stick()
{
    InputSystem* system = new InputSystem{};
    uint32_t pad = input_devices_add(&system->devices, InputDeviceKind::gamepad, "pad-guid", "Pad");
    InputBindingSet pad_set = {};
    gamepad_bindings(&pad_set);
    // L as A + B (a combo): the same source on two actions.
    input_bind(&pad_set, InputAction::pad_a, button(InputButton::left_shoulder));
    input_bind(&pad_set, InputAction::pad_b, button(InputButton::left_shoulder));
    uint32_t controller = input_add_controller(system, pad, "Pad", &pad_set);
    input_join(system, controller);
    InputFrame out = {};

    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::left_shoulder), true);
    input_devices_set_axis(&system->devices, pad, InputAxis::left_x, 0.1f);   // inside the deadzone
    frame(system, 0, &out);
    check((out.pad_buttons[0] & (PAD_BIT_A | PAD_BIT_B)) == (PAD_BIT_A | PAD_BIT_B), "combo: L presses A and B");
    check(out.analog[0][0][0] == 0, "stick: inside the deadzone is 0");
    input_devices_set_axis(&system->devices, pad, InputAxis::left_x, 1.0f);
    frame(system, 16, &out);
    check(out.analog[0][0][0] == 32767, "stick: all the way is full");
    input_devices_set_axis(&system->devices, pad, InputAxis::left_x, -0.575f);
    frame(system, 32, &out);
    check(out.analog[0][0][0] < -16000 && out.analog[0][0][0] > -17000, "stick: rescaled past the deadzone");

    // D-pad right on the stick at 50 %, the real stick resting a little off on Y:
    // the drift stays inside the deadzone, only X moves.
    InputController* bound = &system->controllers[controller];
    InputSource half = button(InputButton::dpad_right);
    half.percent = 50;
    input_bind(&bound->bindings, InputAction::pad_left_x_plus, half);
    input_devices_set_axis(&system->devices, pad, InputAxis::left_x, 0.0f);
    input_devices_set_axis(&system->devices, pad, InputAxis::left_y, -0.04f);
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::dpad_right), true);
    frame(system, 48, &out);
    check(out.analog[0][0][0] > 16000 && out.analog[0][0][0] < 16700, "stick: a button at 50 % pushes half way");
    check(out.analog[0][0][1] == 0, "stick: the resting drift on the other axis stays out");
    delete system;
}

// Presses START on a gamepad and lets go (a frame each).
static void press_start(InputSystem* system, uint32_t pad, uint64_t now_ms, InputFrame* out)
{
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::start), true);
    frame(system, now_ms, out);
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::start), false);
    InputFrame after = {};
    frame(system, now_ms + 8, &after);
}

// The touch pad (screen_pad): it joins with its START as any other, and takes
// the port; put aside (hidden: a gamepad plays), its port is that gamepad's.
static void test_touch_pad_joins()
{
    InputSystem* system = new InputSystem{};
    InputBindingSet pad_set = {};
    gamepad_bindings(&pad_set);
    uint32_t touch = input_devices_add(&system->devices, InputDeviceKind::gamepad, "touch", "TOUCH PAD");
    input_devices_find(&system->devices, touch)->screen_pad = true;
    input_add_controller(system, touch, "TOUCH PAD", &pad_set);   // controller 0
    uint32_t pad_a = input_devices_add(&system->devices, InputDeviceKind::gamepad, "guid-a", "Pad");
    input_add_controller(system, pad_a, "Pad", &pad_set);          // controller 1
    uint32_t pad_b = input_devices_add(&system->devices, InputDeviceKind::gamepad, "guid-b", "Pad");
    input_add_controller(system, pad_b, "Pad", &pad_set);          // controller 2
    InputFrame out = {};
    frame(system, 0, &out);
    check(input_controller_port(system, 0) == INPUT_NO_PORT, "touch pad: on no port by itself");
    press_start(system, touch, 50, &out);
    check(out.joined_port == 0 && input_port_has(system, 0, 0), "touch pad: its START joins port 1");
    press_start(system, pad_a, 100, &out);
    check(out.joined_port == 1, "touch pad: it takes the port, a gamepad's START joins port 2");
    input_leave(system, 1);
    input_devices_find(&system->devices, touch)->aside = true;
    press_start(system, pad_a, 200, &out);
    check(out.joined_port == 0 && input_port_has(system, 0, 0), "touch pad: put aside, the gamepad's START joins port 1 with it");
    press_start(system, pad_b, 300, &out);
    check(out.joined_port == 1, "touch pad: the next gamepad port 2");
    delete system;
}

// N:N: several controllers on a port (N:1), a controller on several ports
// (1:N), START with every port taken, unplugging from several ports.
// A controller being mapped (suspended_one): it does nothing; another one, on a
// port or not, drives the interface and nothing else.
static void test_suspended_one()
{
    InputSystem* system = new InputSystem;
    InputBindingSet pad_set;
    gamepad_bindings(&pad_set);
    input_bind(&pad_set, InputAction::ui_accept, button(InputButton::south));
    uint32_t mapped = input_devices_add(&system->devices, InputDeviceKind::gamepad, "guid-a", "Mapped");
    uint32_t other = input_devices_add(&system->devices, InputDeviceKind::gamepad, "guid-b", "Other");
    input_add_controller(system, mapped, "Mapped", &pad_set);
    input_add_controller(system, other, "Other", &pad_set);
    InputFrame out = {};
    press_start(system, mapped, 0, &out);   // the mapped one has port 1
    system->settings.ui_active = true;
    system->suspended = true;
    system->suspended_one = true;
    system->suspended_device = mapped;
    frame(system, 100, &out);
    uint32_t accept = static_cast<uint32_t>(InputAction::ui_accept);
    input_devices_set_code(&system->devices, mapped, static_cast<uint32_t>(InputButton::south), true);
    frame(system, 116, &out);
    check(!out.pressed[accept] && !out.gamepad_held[accept], "mapping: the mapped one presses nothing");
    input_devices_set_code(&system->devices, other, static_cast<uint32_t>(InputButton::south), true);
    frame(system, 132, &out);
    check(out.pressed[accept] && out.gamepad_held[accept] && out.ui_gamepad == 1, "mapping: another one, on no port, presses the buttons");
    input_devices_set_code(&system->devices, other, static_cast<uint32_t>(InputButton::south), false);
    input_devices_set_code(&system->devices, mapped, static_cast<uint32_t>(InputButton::south), false);
    press_start(system, other, 200, &out);
    check(out.joined_port == INPUT_NO_PORT && input_controller_port(system, 1) == INPUT_NO_PORT, "mapping: START joins nothing");
    system->suspended_one = false;
    frame(system, 300, &out);
    input_devices_set_code(&system->devices, other, static_cast<uint32_t>(InputButton::south), true);
    frame(system, 316, &out);
    check(!out.pressed[accept], "suspended for all: nobody");
    delete system;
}

// NETPLAY's one player a device: port 1's go to the device's own port and
// back, the others wait, START joins no other port.
static void test_only_port()
{
    InputSystem system = {};
    InputFrame frame = {};
    uint32_t devices[3] = {};
    uint32_t pads[3] = {};
    InputBindingSet set = {};
    gamepad_bindings(&set);
    for (uint32_t i = 0; i < 3; i++)
    {
        const char* guids[3] = {"only-a", "only-b", "only-c"};
        devices[i] = input_devices_add(&system.devices, InputDeviceKind::gamepad, guids[i], "Pad");
        pads[i] = input_add_controller(&system, devices[i], "Pad", &set);
    }
    input_port_add(&system, 0, pads[0]);
    input_port_add(&system, 1, pads[1]);
    input_ports_only(&system, 1);
    check(input_controller_port(&system, pads[0]) == 1 && input_controller_port(&system, pads[1]) == INPUT_NO_PORT,
          "only port: port 1's pad plays on ours, the other one waits");
    check(!input_join(&system, pads[1]) && !input_join(&system, pads[2]), "only port: no other port to join");
    input_devices_find(&system.devices, devices[0])->connected = false;
    input_update(&system, 100, &frame);
    check(input_join(&system, pads[2]) && input_controller_port(&system, pads[2]) == 1, "only port: free, START joins it");
    input_devices_find(&system.devices, devices[0])->connected = true;
    input_update(&system, 200, &frame);
    check(input_controller_port(&system, pads[0]) == 1, "only port: a pad that comes back is on it again");
    input_ports_only(&system, INPUT_NO_PORT);
    check(input_controller_port(&system, pads[0]) == 0 && input_controller_port(&system, pads[1]) == 1,
          "only port: over, everybody where they were");
    check(input_controller_port(&system, pads[2]) == 2, "only port: ...and who joined meanwhile on the next one");

    input_leave_all(&system);
    input_ports_only(&system, 1);
    check(input_join(&system, pads[0]) && input_controller_port(&system, pads[0]) == 1, "only port: a new game's first START");
    input_ports_only(&system, INPUT_NO_PORT);
    check(input_controller_port(&system, pads[0]) == 0, "only port: alone again, on port 1");
}

// ...and a pad that is away when that game begins or ends keeps its place.
static void test_only_port_away()
{
    InputSystem system = {};
    InputFrame frame = {};
    uint32_t devices[3] = {};
    uint32_t pads[3] = {};
    InputBindingSet set = {};
    gamepad_bindings(&set);
    for (uint32_t i = 0; i < 3; i++)
    {
        const char* guids[3] = {"away-a", "away-b", "away-c"};
        devices[i] = input_devices_add(&system.devices, InputDeviceKind::gamepad, guids[i], "Pad");
        pads[i] = input_add_controller(&system, devices[i], "Pad", &set);
        input_port_add(&system, i, pads[i]);
    }

    // Away before it begins, back after it.
    input_devices_find(&system.devices, devices[1])->connected = false;
    input_update(&system, 100, &frame);
    input_ports_only(&system, 0);
    input_update(&system, 116, &frame);
    input_ports_only(&system, INPUT_NO_PORT);
    input_update(&system, 132, &frame);
    check(frame.left_port == INPUT_NO_PORT && input_controller_port(&system, pads[1]) == INPUT_NO_PORT,
          "only port: away all along, on no port and not reported again");
    input_devices_find(&system.devices, devices[1])->connected = true;
    input_update(&system, 148, &frame);
    check(input_controller_port(&system, pads[1]) == 1, "only port: away before it began, back on its port after it");

    // Away before it begins, back in the middle: START joins it, its own port after.
    input_devices_find(&system.devices, devices[1])->connected = false;
    input_update(&system, 200, &frame);
    input_ports_only(&system, 0);
    input_devices_find(&system.devices, devices[1])->connected = true;
    input_update(&system, 216, &frame);
    check(input_controller_port(&system, pads[1]) == INPUT_NO_PORT, "only port: back in the middle, it waits for START");
    input_ports_only(&system, INPUT_NO_PORT);
    check(input_controller_port(&system, pads[1]) == 1, "only port: ...and has its port after it");

    // The player goes away in the middle and returns after it.
    input_ports_only(&system, 2);
    input_devices_find(&system.devices, devices[0])->connected = false;
    input_update(&system, 300, &frame);
    check(frame.left_port == 2, "only port: the player's pad went away");
    input_ports_only(&system, INPUT_NO_PORT);
    check(input_controller_port(&system, pads[0]) == INPUT_NO_PORT, "only port: over, it isn't put on a port while away");
    input_update(&system, 316, &frame);
    check(frame.left_port == INPUT_NO_PORT, "only port: ...nor reported as leaving twice");
    input_devices_find(&system.devices, devices[0])->connected = true;
    input_update(&system, 332, &frame);
    check(input_controller_port(&system, pads[0]) == 0 && input_controller_port(&system, pads[2]) == 2,
          "only port: back, on the port it had before that game");
}

static void test_shared_ports()
{
    InputSystem* system = new InputSystem{};
    system->settings.keyboard_shares_port1 = false;
    InputBindingSet pad_set = {};
    gamepad_bindings(&pad_set);
    uint32_t pads[5] = {};
    const char* guids[5] = {"guid-a", "guid-b", "guid-c", "guid-d", "guid-e"};
    for (uint32_t i = 0; i < 5; i++)
    {
        pads[i] = input_devices_add(&system->devices, InputDeviceKind::gamepad, guids[i], "Pad");
        input_add_controller(system, pads[i], "Pad", &pad_set);   // controller i
    }
    InputFrame out = {};
    press_start(system, pads[0], 0, &out);
    check(out.joined_port == 0, "n:n: the first START joins port 1");
    press_start(system, pads[1], 100, &out);
    check(out.joined_port == 1, "n:n: the next one port 2");

    // B also on port 1 (N:1 there, 1:N for B).
    input_port_add(system, 0, 1);
    input_port_add(system, 0, 1);
    check(system->ports[0].size() == 2 && system->ports[1].size() == 1, "n:n: added once");
    input_devices_set_code(&system->devices, pads[0], static_cast<uint32_t>(InputButton::east), true);
    input_devices_set_code(&system->devices, pads[1], static_cast<uint32_t>(InputButton::south), true);
    frame(system, 200, &out);
    check(out.pad_buttons[0] == (PAD_BIT_A | PAD_BIT_B), "n:1: both members' buttons on port 1");
    check(out.pad_buttons[1] == PAD_BIT_B, "1:n: B plays port 2 as well");
    input_devices_set_code(&system->devices, pads[0], static_cast<uint32_t>(InputButton::east), false);
    input_devices_set_code(&system->devices, pads[1], static_cast<uint32_t>(InputButton::south), false);

    // Sticks: the member pushing furthest, not a sum.
    input_devices_set_axis(&system->devices, pads[1], InputAxis::left_x, -0.5f);   // (a real stick: not pinned from the start)
    input_devices_set_axis(&system->devices, pads[0], InputAxis::left_x, 0.6f);
    input_devices_set_axis(&system->devices, pads[1], InputAxis::left_x, -1.0f);
    frame(system, 216, &out);
    check(out.analog[0][0][0] == -32767, "n:1: the stick pushed furthest wins");
    input_devices_set_axis(&system->devices, pads[1], InputAxis::left_x, -0.3f);
    frame(system, 232, &out);
    check(out.analog[0][0][0] > 16000, "n:1: ...whichever it is now");
    check(out.analog[1][0][0] < 0 && out.analog[1][0][0] > -16000, "1:n: port 2 has B's stick alone");
    input_devices_set_axis(&system->devices, pads[0], InputAxis::left_x, 0.0f);
    input_devices_set_axis(&system->devices, pads[1], InputAxis::left_x, 0.0f);

    // GUI, not port 1, says who drives the UI: A was used first. B, on port
    // 1 too, doesn't until it's in GUI.
    check(input_controller_in_gui(system, 0) && !input_controller_in_gui(system, 1), "n:n: the first pad used is in GUI");
    system->settings.ui_active = true;
    input_bind(&system->controllers[1].bindings, InputAction::ui_down, button(InputButton::dpad_down));
    frame(system, 248, &out);
    input_devices_set_code(&system->devices, pads[1], static_cast<uint32_t>(InputButton::dpad_down), true);
    frame(system, 264, &out);
    check(!out.gamepad_held[static_cast<uint32_t>(InputAction::ui_down)], "n:n: a member of port 1 not in GUI doesn't drive the UI");
    input_devices_set_code(&system->devices, pads[1], static_cast<uint32_t>(InputButton::dpad_down), false);
    frame(system, 266, &out);
    check(input_gui_set(system, 1, true), "n:n: B joins GUI");
    input_devices_set_code(&system->devices, pads[1], static_cast<uint32_t>(InputButton::dpad_down), true);
    frame(system, 268, &out);
    check(out.gamepad_held[static_cast<uint32_t>(InputAction::ui_down)], "n:n: a GUI member drives the UI");
    check(out.ui_gamepad == 1, "n:n: the hints name the member that pressed (ui_gamepad)");
    frame(system, 270, &out);
    check(out.ui_gamepad == -1, "n:n: no press this frame: no ui_gamepad");
    input_devices_set_code(&system->devices, pads[1], static_cast<uint32_t>(InputButton::dpad_down), false);
    system->settings.ui_active = false;
    frame(system, 280, &out);
    input_gui_set(system, 1, false);

    // Unplugged: off both ports; back on both.
    input_devices_disconnect(&system->devices, pads[1]);
    frame(system, 300, &out);
    check(!input_port_has(system, 0, 1) && !input_port_has(system, 1, 1) && out.left_port == 0, "n:n: unplugged leaves every port");
    input_devices_add(&system->devices, InputDeviceKind::gamepad, guids[1], "Pad");
    frame(system, 316, &out);
    check(input_port_has(system, 0, 1) && input_port_has(system, 1, 1), "n:n: plugged back on every port");

    // Off one port only.
    input_port_remove(system, 0, 1);
    check(!input_port_has(system, 0, 1) && input_port_has(system, 1, 1) && input_port_has(system, 0, 0), "n:n: - leaves that port only");

    // Every port taken: START doesn't join (it can still be added by hand).
    press_start(system, pads[2], 400, &out);
    press_start(system, pads[3], 500, &out);
    check(input_port_has(system, 2, 2) && input_port_has(system, 3, 3), "n:n: ports 3 and 4 taken");
    // The ports past 4 taken by hand, by more pads.
    for (uint32_t p = 4; p < INPUT_PORT_COUNT; p++)
    {
        char guid[16] = {};
        std::snprintf(guid, sizeof(guid), "guid-more-%u", static_cast<unsigned>(p));
        uint32_t more = input_devices_add(&system->devices, InputDeviceKind::gamepad, guid, "Pad");
        input_port_add(system, p, input_add_controller(system, more, "Pad", &pad_set));
    }
    press_start(system, pads[4], 600, &out);
    check(out.joined_port == INPUT_NO_PORT && input_controller_port(system, 4) == INPUT_NO_PORT, "n:n: all taken, START doesn't join");
    check(input_ports_next_free(system, 0) == INPUT_NO_PORT, "n:n: ...and no port is next");
    input_port_add(system, 2, 4);
    check(input_port_has(system, 2, 4), "n:n: added by hand to a taken port");

    // Hotkeys are the GUI's: port 4's SELECT + START (not in GUI) is the game's.
    input_devices_set_code(&system->devices, pads[3], static_cast<uint32_t>(InputButton::back), true);
    frame(system, 700, &out);
    frame(system, 900, &out);
    input_devices_set_code(&system->devices, pads[3], static_cast<uint32_t>(InputButton::start), true);
    frame(system, 916, &out);
    check(!out.pressed[static_cast<uint32_t>(InputAction::hotkey_menu)] && (out.pad_buttons[3] & PAD_BIT_START) != 0,
          "n:n: hotkeys only from GUI");
    input_devices_set_code(&system->devices, pads[3], static_cast<uint32_t>(InputButton::back), false);
    input_devices_set_code(&system->devices, pads[3], static_cast<uint32_t>(InputButton::start), false);
    frame(system, 932, &out);

    // Swapping ports moves whole member lists.
    input_swap_ports(system, 1, 2);
    check(input_port_has(system, 1, 2) && input_port_has(system, 1, 4) && input_port_has(system, 2, 1), "n:n: swap moves the lists");
    delete system;
}

// GUI (Andrés, 2026-12-15): who drives the UI, apart from the ports. The
// first gamepad used joins; several may be in it; never the last one out;
// with none connected the next one used joins; the keyboard always drives.
static void test_gui()
{
    InputSystem* system = new InputSystem{};
    uint32_t keyboard = input_devices_add(&system->devices, InputDeviceKind::keyboard, "keyboard", "Keyboard");
    InputBindingSet keys = {};
    input_default_keyboard_bindings(&keys);
    uint32_t keyboard_controller = input_add_controller(system, keyboard, "Keyboard", &keys);
    InputBindingSet pad_set = {};
    gamepad_bindings(&pad_set);
    input_bind(&pad_set, InputAction::ui_down, button(InputButton::dpad_down));
    uint32_t pad_a = input_devices_add(&system->devices, InputDeviceKind::gamepad, "guid-a", "Pad");
    uint32_t pad_b = input_devices_add(&system->devices, InputDeviceKind::gamepad, "guid-b", "Pad");
    uint32_t a = input_add_controller(system, pad_a, "Pad A", &pad_set);
    uint32_t b = input_add_controller(system, pad_b, "Pad B", &pad_set);
    uint32_t down = static_cast<uint32_t>(InputAction::ui_down);
    InputFrame out = {};
    system->settings.ui_active = true;

    frame(system, 0, &out);
    check(input_gui_count(system) == 0, "gui: empty until a gamepad is used");
    check(input_controller_drives_ui(system, keyboard_controller) && !input_gui_eligible(system, keyboard_controller),
          "gui: the keyboard always drives, never in GUI");

    // The first gamepad used joins, on no port, and its press drives at once.
    input_devices_set_code(&system->devices, pad_b, static_cast<uint32_t>(InputButton::dpad_down), true);
    frame(system, 16, &out);
    check(input_controller_in_gui(system, b) && !input_controller_in_gui(system, a), "gui: the first gamepad used joins");
    check(out.gamepad_held[down] && out.ui_gamepad == static_cast<int32_t>(b), "gui: its first press drives the UI");
    input_devices_set_code(&system->devices, pad_b, static_cast<uint32_t>(InputButton::dpad_down), false);
    frame(system, 32, &out);

    // The other one, used next, doesn't.
    input_devices_set_code(&system->devices, pad_a, static_cast<uint32_t>(InputButton::dpad_down), true);
    frame(system, 48, &out);
    check(!input_controller_in_gui(system, a) && !out.gamepad_held[down], "gui: the next pad used isn't in GUI");
    input_devices_set_code(&system->devices, pad_a, static_cast<uint32_t>(InputButton::dpad_down), false);
    frame(system, 64, &out);

    // Ports don't decide it: B on port 2, A on port 1.
    input_port_add(system, 0, a);
    input_port_add(system, 1, b);
    input_devices_set_code(&system->devices, pad_b, static_cast<uint32_t>(InputButton::dpad_down), true);
    frame(system, 80, &out);
    check(out.gamepad_held[down], "gui: a GUI pad on port 2 drives the UI");
    input_devices_set_code(&system->devices, pad_b, static_cast<uint32_t>(InputButton::dpad_down), false);
    frame(system, 96, &out);

    // Never the last one out; several may be in.
    check(!input_gui_set(system, b, false) && input_controller_in_gui(system, b), "gui: the last one can't leave");
    check(input_gui_set(system, a, true) && input_gui_count(system) == 2, "gui: a second one joins");
    check(input_gui_set(system, b, false) && input_gui_count(system) == 1, "gui: then one may leave");
    check(!input_gui_set(system, a, false), "gui: ...but not the last again");
    check(!input_gui_set(system, keyboard_controller, true), "gui: the keyboard isn't a member");

    // The last GUI pad unplugged: the next gamepad used joins.
    input_devices_disconnect(&system->devices, pad_a);
    frame(system, 112, &out);
    check(input_gui_count(system) == 0, "gui: its pad gone, GUI has nobody connected");
    input_devices_set_code(&system->devices, pad_b, static_cast<uint32_t>(InputButton::dpad_down), true);
    frame(system, 128, &out);
    check(input_controller_in_gui(system, b) && out.gamepad_held[down], "gui: the next one used joins");
    input_devices_set_code(&system->devices, pad_b, static_cast<uint32_t>(InputButton::dpad_down), false);
    frame(system, 144, &out);
    input_devices_add(&system->devices, InputDeviceKind::gamepad, "guid-a", "Pad");
    frame(system, 160, &out);
    check(input_controller_in_gui(system, a) && input_gui_count(system) == 2, "gui: back, it is in GUI again");
    delete system;
}

static void test_fake_gamepad()
{
    InputSystem* system = new InputSystem{};
    uint32_t fake = input_devices_add(&system->devices, InputDeviceKind::gamepad, "k83", "Keyboard receiver");
    input_devices_set_axis(&system->devices, fake, InputAxis::left_x, -1.0f);
    input_devices_set_axis(&system->devices, fake, InputAxis::left_y, -1.0f);
    check(input_devices_looks_fake(input_devices_find(&system->devices, fake)), "fake: pinned axes from the start");
    InputBindingSet pad_set = {};
    gamepad_bindings(&pad_set);
    uint32_t controller = input_add_controller(system, fake, "Receiver", &pad_set);
    InputFrame out = {};
    input_devices_set_code(&system->devices, fake, static_cast<uint32_t>(InputButton::start), true);
    frame(system, 0, &out);
    check(input_controller_port(system, controller) == INPUT_NO_PORT, "fake: can't join");

    uint32_t real = input_devices_add(&system->devices, InputDeviceKind::gamepad, "real", "Pad");
    input_devices_set_axis(&system->devices, real, InputAxis::left_x, 0.02f);
    input_devices_set_axis(&system->devices, real, InputAxis::left_x, 1.0f);
    check(!input_devices_looks_fake(input_devices_find(&system->devices, real)), "fake: a real stick isn't");

    // A pad with digital triggers and no sticks: the trigger going to its end
    // as the first axis event is not evidence of a fake pad.
    uint32_t triggers = input_devices_add(&system->devices, InputDeviceKind::gamepad, "retro-usb", "Retro USB pad");
    input_devices_find(&system->devices, triggers)->has_face_buttons = true;
    input_devices_set_axis(&system->devices, triggers, InputAxis::left_trigger, 1.0f);
    input_devices_set_axis(&system->devices, triggers, InputAxis::right_trigger, 1.0f);
    check(!input_devices_looks_fake(input_devices_find(&system->devices, triggers)), "fake: pinned triggers aren't evidence");
    check(!input_devices_ignored(input_devices_find(&system->devices, triggers)), "fake: a pad with digital triggers works");

    // No face buttons (a TV remote's keys): fake, unless the user says otherwise.
    uint32_t remote = input_devices_add(&system->devices, InputDeviceKind::gamepad, "remote", "Remote");
    InputDevice* remote_device = input_devices_find(&system->devices, remote);
    remote_device->has_face_buttons = false;
    check(input_devices_looks_fake(remote_device) && input_devices_ignored(remote_device), "fake: no face buttons");
    remote_device->ignore = InputIgnore::no;
    check(!input_devices_ignored(remote_device), "fake: the user's word wins");
    delete system;
}

static void test_hold()
{
    InputHold hold;
    check(!input_hold_update(&hold, true, 1000, 1000), "hold: not yet at the press");
    check(!input_hold_update(&hold, true, 1999, 1000), "hold: not yet before the time");
    check(input_hold_update(&hold, true, 2000, 1000), "hold: fires at the time");
    check(!input_hold_update(&hold, true, 5000, 1000) && input_hold_fired(&hold), "hold: once, until let go");
    check(!input_hold_update(&hold, false, 5016, 1000) && !input_hold_fired(&hold), "hold: let go");
    check(!input_hold_update(&hold, true, 0, 1000) && !input_hold_update(&hold, true, 999, 1000), "hold: from 0 too");
    check(input_hold_update(&hold, true, 1001, 1000), "hold: from 0 fires");

    InputHold long_press;
    check(!input_hold_update(&long_press, false, 3000, INPUT_LONG_PRESS_MS), "long press: up");
    check(!input_hold_update(&long_press, true, 3016, INPUT_LONG_PRESS_MS), "long press: down");
    check(!input_hold_update(&long_press, true, 3016 + INPUT_LONG_PRESS_MS - 1, INPUT_LONG_PRESS_MS), "long press: not yet");
    check(input_hold_update(&long_press, true, 3016 + INPUT_LONG_PRESS_MS, INPUT_LONG_PRESS_MS), "long press: fires");

    InputTapHold reset;
    check(input_tap_hold_update(&reset, true, 100, 1000) == InputTapHoldEvent::none, "tap / hold: nothing at the press");
    check(input_tap_hold_update(&reset, true, 600, 1000) == InputTapHoldEvent::none, "tap / hold: nothing while held");
    check(input_tap_hold_update(&reset, false, 700, 1000) == InputTapHoldEvent::tap, "tap / hold: let go early, a tap");
    check(input_tap_hold_update(&reset, false, 800, 1000) == InputTapHoldEvent::none, "tap / hold: once");
    check(input_tap_hold_update(&reset, true, 900, 1000) == InputTapHoldEvent::none, "tap / hold: down again");
    check(input_tap_hold_update(&reset, true, 1900, 1000) == InputTapHoldEvent::hold, "tap / hold: held, the hold");
    check(input_tap_hold_update(&reset, true, 2500, 1000) == InputTapHoldEvent::none, "tap / hold: the hold once");
    check(input_tap_hold_update(&reset, false, 2600, 1000) == InputTapHoldEvent::none, "tap / hold: no tap after a hold");
}

static void test_menus_and_defaults()
{
    InputSystem* system = new InputSystem{};
    system->settings.keyboard_shares_port1 = false;
    uint32_t keyboard = input_devices_add(&system->devices, InputDeviceKind::keyboard, "keyboard", "Keyboard");
    InputBindingSet keys = {};
    input_default_keyboard_bindings(&keys);
    uint32_t controller = input_add_controller(system, keyboard, "Keyboard", &keys);
    InputFrame out = {};

    // Menus up: the keyboard neither joins (Enter picks things) nor plays, but its hotkeys work.
    system->settings.ui_active = true;
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, true);
    input_devices_set_code(&system->devices, keyboard, HID_F1, true);
    frame(system, 0, &out);
    check(input_controller_port(system, controller) == INPUT_NO_PORT, "menus: the keyboard's START doesn't join with the UI up");
    input_port_add(system, 0, controller);
    check(!out.pressed[static_cast<uint32_t>(InputAction::hotkey_menu)], "menus: F1 alone is no hotkey in the UI either");
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, false);
    input_devices_set_code(&system->devices, keyboard, KEY_Z, true);
    frame(system, 16, &out);
    check(out.pad_buttons[0] == 0, "menus: the keyboard doesn't play");
    system->settings.ui_active = false;
    frame(system, 32, &out);
    check(out.pad_buttons[0] == 0, "menus closed: quiet while Z is still held");
    input_devices_set_code(&system->devices, keyboard, KEY_Z, false);
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, false);   // START, a RetroPad button too
    frame(system, 48, &out);
    input_devices_set_code(&system->devices, keyboard, KEY_Z, true);
    frame(system, 64, &out);
    check((out.pad_buttons[0] & PAD_BIT_B) != 0, "menus closed: it plays again once let go");

    input_leave_all(system);
    check(system->ports[0].empty() && input_first_controller(system, keyboard) == static_cast<int32_t>(controller),
          "leave all: ports free, controller kept");

    // A gamepad's interface actions are reported apart (to drive the UI).
    uint32_t pad = input_devices_add(&system->devices, InputDeviceKind::gamepad, "pad-guid", "Pad");
    InputBindingSet defaults = {};
    input_default_gamepad_bindings(&defaults);
    uint32_t pad_controller = input_add_controller(system, pad, "Pad", &defaults);
    input_leave_all(system);
    input_join(system, pad_controller);   // port 1 drives the UI
    system->settings.ui_active = true;   // the INTERFACE layer
    frame(system, 72, &out);
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::dpad_down), true);
    input_devices_set_code(&system->devices, keyboard, HID_UP, true);
    frame(system, 80, &out);
    check(out.gamepad_held[static_cast<uint32_t>(InputAction::ui_down)], "ui: the gamepad's down is reported");
    check(!out.gamepad_held[static_cast<uint32_t>(InputAction::ui_up)], "ui: the keyboard's up is not in gamepad_held");
    check(out.held[static_cast<uint32_t>(InputAction::ui_up)], "ui: ...but is in held");
    check(out.ui_gamepad == static_cast<int32_t>(pad_controller), "ui: the gamepad's press names it (not the keyboard's)");

    // A gamepad without d-pad buttons: its directions on the left stick.
    InputDevice no_dpad = {};
    no_dpad.kind = InputDeviceKind::gamepad;
    no_dpad.has_dpad = false;
    InputBindingSet stick_dpad = {};
    input_default_bindings_for(&no_dpad, &stick_dpad);
    check(input_is_bound(&stick_dpad, InputAction::pad_up, axis(InputAxis::left_y, false)) &&
              !input_is_bound(&stick_dpad, InputAction::pad_up, button(InputButton::dpad_up)),
          "defaults: no d-pad buttons, directions on the left stick");
    check(input_is_bound(&stick_dpad, InputAction::ui_left, axis(InputAxis::left_x, false)),
          "defaults: no d-pad buttons, the interface on the left stick too");
    InputBindingSet with_dpad = {};
    input_default_gamepad_bindings(&with_dpad);
    check(input_sources_count(with_dpad.sources[static_cast<uint32_t>(InputAction::ui_up)]) == 1 &&
              input_is_bound(&with_dpad, InputAction::ui_up, button(InputButton::dpad_up)),
          "defaults: the interface moves with the D-pad only");

    // The gamepad defaults: B bottom, A right, R2 on the trigger, SELECT+Y the menu.
    InputBindingSet pad_set = {};
    input_default_gamepad_bindings(&pad_set);
    check(input_is_bound(&pad_set, InputAction::pad_b, button(InputButton::south)), "defaults: B is the bottom button");
    check(input_is_bound(&pad_set, InputAction::pad_a, button(InputButton::east)), "defaults: A is the right button");
    check(input_is_bound(&pad_set, InputAction::pad_r2, axis(InputAxis::right_trigger, true)), "defaults: R2 is the trigger");
    check(input_is_bound(&pad_set, InputAction::hotkey_enable, button(InputButton::back)), "defaults: HOTKEY ENABLE is SELECT");
    check(input_is_bound(&pad_set, InputAction::hotkey_pause, button(InputButton::start)) &&
              !input_is_bound(&pad_set, InputAction::hotkey_menu, button(InputButton::start)),
          "defaults: + START = PAUSE, not the menu");
    check(input_is_bound(&pad_set, InputAction::hotkey_fast_forward, axis(InputAxis::left_x, true)) &&
              input_is_bound(&pad_set, InputAction::hotkey_rewind, axis(InputAxis::left_x, false)) &&
              input_is_bound(&pad_set, InputAction::hotkey_slow_motion, axis(InputAxis::left_y, true)),
          "defaults: + the left stick = FAST FORWARD, REWIND, SLOW MOTION");
    check(input_is_bound(&pad_set, InputAction::hotkey_slot_previous, button(InputButton::dpad_left)) &&
              input_is_bound(&pad_set, InputAction::hotkey_slot_next, button(InputButton::dpad_right)),
          "defaults: + the d-pad's left / right = the slot before / after");
    check(input_is_bound(&pad_set, InputAction::ui_alternate, button(InputButton::west)), "defaults: Y (left) opens the menu bar");
    check(input_is_bound(&pad_set, InputAction::ui_reset, button(InputButton::north)), "defaults: the top button is RESET");
    InputAction old_name = InputAction::count;
    check(input_action_parse("ui.open_menu", &old_name) && old_name == InputAction::ui_alternate,
          "an input.cfg from before: ui.open_menu is ALTERNATE");
    InputAction first = InputAction::count;
    check(input_is_bound(&keys, InputAction::hotkey_rewind, key_source(HID_BACKSPACE)), "defaults: REWIND is Backspace");
    check(input_is_bound(&keys, InputAction::hotkey_slots, key_source(60)), "defaults: SAVE SLOTS is F3");
    check(input_action_parse("hotkey.slots", &first) && first == InputAction::hotkey_slots, "actions: hotkey.slots");
    check(input_is_bound(&keys, InputAction::hotkey_ports, key_source(HID_F5)), "defaults: PORT MANAGER is F5");
    check(input_is_bound(&keys, InputAction::hotkey_dvr, key_source(66)), "defaults: the DVR is F9");
    check(input_is_bound(&keys, InputAction::hotkey_statistics, key_source(67)), "defaults: STATISTICS is F10");
    check(input_is_bound(&keys, InputAction::hotkey_screenshot, key_source(65)), "defaults: SCREENSHOT is F8");
    check(input_sources_count(keys.sources[static_cast<uint32_t>(InputAction::hotkey_remap)]) == 0, "defaults: REMAP has no key");
    check(input_action_parse("hotkey.rewind", &first) && first == InputAction::hotkey_rewind, "actions: hotkey.rewind");
    check(input_action_parse("hotkey.dvr", &first) && first == InputAction::hotkey_dvr, "actions: hotkey.dvr");
    check(input_action_parse("hotkey.volume_down", &first) && first == InputAction::hotkey_volume_down,
          "actions: hotkey.volume_down");
    check(input_action_parse("hotkey.zoom_auto", &first) && first == InputAction::hotkey_zoom_auto,
          "actions: hotkey.zoom_auto");
    check(input_action_parse("hotkey.quick_switch_next", &first) && first == InputAction::hotkey_quick_switch_next,
          "actions: hotkey.quick_switch_next");
    check(input_action_parse("hotkey.statistics", &first) && first == InputAction::hotkey_statistics,
          "actions: hotkey.statistics");
    check(input_is_bound(&keys, InputAction::hotkey_session, key_source(69)), "defaults: SHOW PLAYERS is F12");
    check(input_action_parse("hotkey.session", &first) && first == InputAction::hotkey_session,
          "actions: hotkey.session");
    check(input_action_parse("hotkey.slow_motion", &first) && first == InputAction::hotkey_slow_motion,
          "actions: hotkey.slow_motion");
    check(input_sources_count(keys.sources[static_cast<uint32_t>(InputAction::hotkey_slow_motion)]) == 0,
          "defaults: SLOW MOTION has no key");
    check(input_sources_count(keys.sources[static_cast<uint32_t>(InputAction::hotkey_touch_controls)]) == 0,
          "defaults: the touch controls have no key");
    check(input_action_parse("hotkey.touch_controls", &first) && first == InputAction::hotkey_touch_controls,
          "actions: hotkey.touch_controls");
    check(input_action_parse("hotkey.fullscreen", &first) && first == InputAction::hotkey_fullscreen,
          "actions: hotkey.fullscreen");
    check(input_action_parse("hotkey.next_theme", &first) && first == InputAction::hotkey_next_theme,
          "actions: hotkey.next_theme");
    check(input_action_parse("hotkey.help", &first) && first == InputAction::hotkey_help, "actions: hotkey.help (the last)");
    check(input_is_bound(&keys, InputAction::hotkey_help, key_source(HID_F1)), "defaults: HELP is F1");
    check(input_sources_count(keys.sources[static_cast<uint32_t>(InputAction::hotkey_next_theme)]) == 0,
          "defaults: NEXT THEME has no key");
    check(input_is_bound(&keys, InputAction::hotkey_fullscreen, key_source(68)) &&
              input_is_bound(&keys, InputAction::hotkey_grab_mouse, key_source(63)),
          "defaults: FULLSCREEN is F11 and MOUSE GRAB F6");
    check(input_is_bound(&keys, InputAction::hotkey_game_focus, key_source(71)), "defaults: GAME FOCUS is Scroll Lock");
    check(input_action_parse("hotkey.game_focus", &first) && first == InputAction::hotkey_game_focus, "actions: hotkey.game_focus");
    check(input_action_parse("hotkey.slot_next", &first) && first == InputAction::hotkey_slot_next, "actions: hotkey.slot_next");
    check(input_is_bound(&keys, InputAction::hotkey_screen_manager, key_source(64)), "defaults: SCREEN MANAGER is F7");
    check(input_is_bound(&keys, InputAction::hotkey_quick_switch_previous, key_source(75)) &&
              input_is_bound(&keys, InputAction::hotkey_quick_switch_next, key_source(78)),
          "defaults: QUICK SWITCH is Page Up / Page Down");
    check(input_is_bound(&keys, InputAction::hotkey_volume_up, key_source(87)) &&
              input_is_bound(&keys, InputAction::hotkey_volume_down, key_source(86)),
          "defaults: VOLUME UP / DOWN are the keypad's + and -");
    check(input_is_bound(&keys, InputAction::hotkey_menu, key_source(HID_ESCAPE)), "defaults: MENU is Escape");
    for (uint32_t a = 0; a < INPUT_ACTION_COUNT; a++)
    {
        check(input_sources_count(keys.sources[a]) <= 1, "defaults: one key at most for each action");
    }
    check(input_sources_count(pad_set.sources[static_cast<uint32_t>(InputAction::hotkey_volume_up)]) == 0 &&
              input_sources_count(pad_set.sources[static_cast<uint32_t>(InputAction::hotkey_volume_down)]) == 0,
          "defaults: VOLUME UP / DOWN have no gamepad button");
    check(input_is_bound(&keys, InputAction::hotkey_zoom_out, key_source(input_key_character('['))) &&
              input_is_bound(&keys, InputAction::hotkey_zoom_in, key_source(input_key_character(']'))),
          "defaults: ZOOM OUT / IN are [ and ]");
    for (uint32_t a = static_cast<uint32_t>(InputAction::hotkey_zoom_in); a <= static_cast<uint32_t>(InputAction::hotkey_zoom_auto); a++)
    {
        check(input_sources_count(pad_set.sources[a]) == 0, "defaults: ZOOM has no gamepad button");
    }
    check(input_sources_count(keys.sources[static_cast<uint32_t>(InputAction::hotkey_zoom_auto)]) == 0,
          "defaults: ZOOM AUTO has no key");
    check(input_is_bound(&pad_set, InputAction::hotkey_menu, button(InputButton::west)), "defaults: + Y (left) = menu");
    InputAction last = InputAction::count;
    check(input_action_parse("hotkey.fast_forward", &last) && last == InputAction::hotkey_fast_forward, "actions: names line up");
    delete system;
}

// A RetroPad button's bit (bit N = RETRO_DEVICE_ID_JOYPAD_N).
static uint16_t pad_bit(InputAction a)
{
    return static_cast<uint16_t>(1u << static_cast<uint32_t>(a));
}

// A RetroPad device (a screen pad, a phone app's): on port 1 it drives the
// interface with its own buttons; a remote one (game-only) never does.
static void test_retropad_interface()
{
    InputSystem* system = new InputSystem{};
    uint32_t screen = input_devices_add(&system->devices, InputDeviceKind::gamepad, "screen", "Screen pad");
    input_devices_find(&system->devices, screen)->retropad = true;
    InputBindingSet none = {};
    uint32_t controller = input_add_controller(system, screen, "Screen pad", &none);
    input_join(system, controller);
    system->settings.ui_active = true;
    InputFrame out = {};
    const int16_t centered[2][2] = {};
    frame(system, 0, &out);
    input_devices_set_retropad(&system->devices, screen, static_cast<uint16_t>(pad_bit(InputAction::pad_down) | pad_bit(InputAction::pad_b)), centered);
    out = {};
    frame(system, 16, &out);
    check(out.gamepad_held[static_cast<uint32_t>(InputAction::ui_down)], "retropad ui: the d-pad moves");
    check(out.gamepad_held[static_cast<uint32_t>(InputAction::ui_accept)], "retropad ui: B accepts");
    check(!out.gamepad_held[static_cast<uint32_t>(InputAction::ui_back)], "retropad ui: A isn't held");
    input_devices_set_retropad(&system->devices, screen, pad_bit(InputAction::pad_start), centered);
    out = {};
    frame(system, 32, &out);
    check(out.pressed[static_cast<uint32_t>(InputAction::ui_alternate)], "retropad ui: START opens the menu bar");
    check(!out.pressed[static_cast<uint32_t>(InputAction::hotkey_menu)], "retropad ui: no hotkeys");

    input_devices_set_retropad(&system->devices, screen, 0, centered);
    input_devices_find(&system->devices, screen)->game_only = true;
    frame(system, 48, &out);
    input_devices_set_retropad(&system->devices, screen, pad_bit(InputAction::pad_down), centered);
    out = {};
    frame(system, 64, &out);
    check(!out.held[static_cast<uint32_t>(InputAction::ui_down)], "retropad ui: a remote one never drives it");
    delete system;
}

static void test_config()
{
    // A split keyboard, a renamed gamepad with a changed binding and deadzone.
    InputSystem* first = new InputSystem{};
    InputSource f1 = {};
    f1.type = InputSourceType::key;
    f1.code = HID_F1;
    InputProfile second_part = {};
    second_part.id = "keyboard.2";
    second_part.name = "Keyboard right";
    InputBindingOverride start = {};
    start.action = InputAction::pad_start;
    start.sources[0] = f1;
    second_part.overrides.push_back(start);
    InputBindingOverride dvr = {};   // the player's own DVR key: Backspace, REWIND's default
    dvr.action = InputAction::hotkey_dvr;
    dvr.sources[0] = key_source(HID_BACKSPACE);
    second_part.overrides.push_back(dvr);
    first->profiles.push_back(second_part);
    uint32_t keyboard = input_devices_add(&first->devices, InputDeviceKind::keyboard, "keyboard", "Keyboard");
    uint32_t pad = input_devices_add(&first->devices, InputDeviceKind::gamepad, "pad-guid", "Pad");
    input_add_controllers_for_device(first, keyboard);
    input_add_controllers_for_device(first, pad);
    check(first->controllers.size() == 3, "config: two keyboard parts and the gamepad");
    check(first->controllers[1].name == "Keyboard right", "config: profile name used");
    check(input_is_bound(&first->controllers[1].bindings, InputAction::pad_start, f1), "config: profile binding used");
    InputController* gamepad = &first->controllers[2];
    gamepad->name = "My pad";
    gamepad->deadzone = 0.25f;
    input_unbind_all(&gamepad->bindings, InputAction::pad_y);
    input_bind(&gamepad->bindings, InputAction::pad_y, button(InputButton::north));
    input_unbind_all(&gamepad->bindings, InputAction::hotkey_save_state);
    const char* MAPPING = "pad-guid,Pad,a:b1,b:b0,dpup:h0.1,leftx:a0,platform:Linux,";
    input_profile_for(first, "pad-guid")->sdl_mapping = MAPPING;
    input_profile_for(first, "pad-guid")->button_labels[static_cast<uint32_t>(InputButton::misc1)] = "VOLUME UP";

    SettingsFile file = {};
    input_config_write(first, &file);
    std::string text;
    settings_file_to_text(&file, nullptr, &text);
    check(text.find("[controller/pad-guid]") != std::string::npos && text.find("deadzone = 25") != std::string::npos,
          "config: name and deadzone written");
    check(text.find("pad.y = button:north") != std::string::npos, "config: changed binding written");
    check(text.find("hotkey.save_state = none") != std::string::npos, "config: unbound written as none");
    check(text.find("pad.b") == std::string::npos, "config: unchanged bindings not written");
    check(text.find("[retropad/keyboard]") == std::string::npos, "config: the default keyboard writes no bindings");

    // Read back into a fresh system: the same controllers.
    SettingsFile parsed = {};
    settings_file_parse(&parsed, text.c_str(), text.size(), "test");
    InputSystem* second = new InputSystem{};
    input_config_read(second, &parsed);
    uint32_t keyboard2 = input_devices_add(&second->devices, InputDeviceKind::keyboard, "keyboard", "Keyboard");
    uint32_t pad2 = input_devices_add(&second->devices, InputDeviceKind::gamepad, "pad-guid", "Pad");
    input_add_controllers_for_device(second, keyboard2);
    input_add_controllers_for_device(second, pad2);
    check(second->controllers.size() == 3, "config: same controllers after reading");
    if (second->controllers.size() == 3)
    {
        const InputController* back = &second->controllers[2];
        check(back->name == "My pad", "config: name back");
        check(back->deadzone > 0.24f && back->deadzone < 0.26f, "config: deadzone back");
        check(input_is_bound(&back->bindings, InputAction::pad_y, button(InputButton::north)) &&
                  !input_is_bound(&back->bindings, InputAction::pad_y, button(InputButton::west)),
              "config: binding back");
        check(back->bindings.sources[static_cast<uint32_t>(InputAction::hotkey_save_state)][0].type == InputSourceType::none,
              "config: unbound back");
        check(input_is_bound(&back->bindings, InputAction::pad_b, button(InputButton::south)), "config: defaults kept");
        check(second->controllers[1].name == "Keyboard right", "config: keyboard part back");
        check(input_is_bound(&second->controllers[1].bindings, InputAction::hotkey_dvr, key_source(HID_BACKSPACE)),
              "config: the player's own DVR key kept");
    }

    // A profile for a gamepad not connected now survives a write.
    InputSystem* third = new InputSystem{};
    input_config_read(third, &parsed);
    SettingsFile again = {};
    input_config_write(third, &again);
    std::string text_again;
    settings_file_to_text(&again, nullptr, &text_again);
    check(text_again.find("[controller/pad-guid]") != std::string::npos, "config: absent controller kept");
    const InputProfile* kept = input_profile(third, "pad-guid");
    check(kept != nullptr && kept->sdl_mapping == MAPPING, "config: SDL mapping read back");
    check(kept != nullptr && kept->button_labels[static_cast<uint32_t>(InputButton::misc1)] == "VOLUME UP",
          "config: a button's name read back");
    check(text_again.find("label.misc1 = VOLUME UP") != std::string::npos, "config: a button's name written");
    check(text_again.find(std::string("sdl_mapping = ") + MAPPING) != std::string::npos, "config: SDL mapping kept");
    delete first;
    delete second;
    delete third;
}

// An input.cfg from before 2026-12-21, when QUICK MENU had a hotkey of its
// own: its controls join MENU's when MENU was changed too (whichever comes
// first); alone, MENU keeps its defaults, which hold QUICK MENU's old ones.
static void test_config_old_quick_menu()
{
    const char* TEXT = "[ui/pad-a]\nhotkey.quick_menu = button:north\nhotkey.menu = button:west\n"
                       "[ui/pad-b]\nhotkey.quick_menu = button:north\n"
                       "[ui/pad-c]\nhotkey.menu = button:west\nhotkey.quick_menu = none\n";
    SettingsFile parsed = {};
    settings_file_parse(&parsed, TEXT, std::strlen(TEXT), "test");
    InputSystem* system = new InputSystem{};
    input_config_read(system, &parsed);
    const InputProfile* a = input_profile(system, "pad-a");
    const InputProfile* b = input_profile(system, "pad-b");
    const InputProfile* c = input_profile(system, "pad-c");
    check(a != nullptr && a->overrides.size() == 1 && a->overrides[0].action == InputAction::hotkey_menu &&
              input_source_equal(a->overrides[0].sources[0], button(InputButton::west)) &&
              input_source_equal(a->overrides[0].sources[1], button(InputButton::north)),
          "old quick menu: its button joins MENU's");
    check(b != nullptr && b->overrides.empty(), "old quick menu: alone, MENU keeps its defaults");
    check(c != nullptr && c->overrides.size() == 1 && input_source_equal(c->overrides[0].sources[0], button(InputButton::west)) &&
              c->overrides[0].sources[1].type == InputSourceType::none,
          "old quick menu: unbound, it takes nothing from MENU");
    SettingsFile again = {};
    input_config_write(system, &again);
    std::string text;
    settings_file_to_text(&again, nullptr, &text);
    check(text.find("quick_menu") == std::string::npos && text.find("hotkey.menu = button:west button:north") != std::string::npos,
          "old quick menu: written back as MENU only");
    delete system;
}

static void test_capture_and_remove()
{
    InputSystem* system = new InputSystem{};
    uint32_t keyboard = input_devices_add(&system->devices, InputDeviceKind::keyboard, "keyboard", "Keyboard");
    uint32_t pad = input_devices_add(&system->devices, InputDeviceKind::gamepad, "pad-guid", "Pad");
    input_add_controllers_for_device(system, keyboard);
    input_add_controllers_for_device(system, pad);
    InputFrame out = {};
    InputSource source = {};

    // A key held when capture starts doesn't count until pressed again.
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, true);
    input_capture_begin(system, keyboard);
    frame(system, 0, &out);
    check(!input_capture_poll(system, 0, &source), "capture: a key already held doesn't count");
    input_devices_set_code(&system->devices, keyboard, HID_F1, true);
    frame(system, 16, &out);
    check(!out.pressed[static_cast<uint32_t>(InputAction::hotkey_menu)], "capture: no hotkeys while capturing");
    check(input_capture_poll(system, 16, &source) && source.type == InputSourceType::key && source.code == HID_F1,
          "capture: the new key (a key counts at once)");
    check(!system->capture.active, "capture: done after one");
    input_devices_set_code(&system->devices, keyboard, HID_F1, false);
    input_devices_set_code(&system->devices, keyboard, HID_RETURN, false);

    // A modifier alone is taken once held, as a pad's button...
    constexpr uint32_t HID_RIGHT_ALT = 230;
    constexpr uint32_t KEY_GRAVE = INPUT_KEY_CHARACTER + '`', KEY_BRACKET = INPUT_KEY_CHARACTER + '[';
    input_capture_begin(system, keyboard);
    input_devices_set_code(&system->devices, keyboard, HID_RIGHT_ALT, true);
    check(!input_capture_poll(system, 100, &source) && input_capture_candidate(system, &source) && source.code == HID_RIGHT_ALT,
          "capture: a modifier isn't taken at once, its ring fills");
    check(input_capture_poll(system, 100 + system->settings.hold_ms, &source) && source.code == HID_RIGHT_ALT,
          "capture: a modifier held is taken");
    input_devices_set_code(&system->devices, keyboard, HID_RIGHT_ALT, false);
    // ...and with another key, the character both type.
    input_capture_begin(system, keyboard);
    input_devices_set_code(&system->devices, keyboard, HID_RIGHT_ALT, true);
    check(!input_capture_poll(system, 200, &source), "capture: AltGr, waiting");
    input_devices_set_code(&system->devices, keyboard, KEY_GRAVE, true);
    input_devices_set_typed(&system->devices, keyboard, KEY_GRAVE, KEY_BRACKET, true);
    check(input_capture_poll(system, 216, &source) && source.type == InputSourceType::key && source.code == KEY_BRACKET,
          "capture: AltGr + ` is [");
    input_devices_set_typed(&system->devices, keyboard, KEY_GRAVE, KEY_BRACKET, false);
    input_devices_set_code(&system->devices, keyboard, KEY_GRAVE, false);
    const InputDevice* typed = input_devices_find_const(&system->devices, keyboard);
    check(typed->held[KEY_BRACKET] == 0 && typed->typed_code == 0, "capture: let go, [ goes too");
    // A key that types itself with the modifier is itself.
    input_devices_set_code(&system->devices, keyboard, KEY_Z, true);
    input_devices_end_frame(&system->devices);
    input_devices_set_code(&system->devices, keyboard, KEY_Z, false);
    input_capture_begin(system, keyboard);
    input_devices_set_code(&system->devices, keyboard, KEY_Z, true);
    check(input_capture_poll(system, 232, &source) && source.code == KEY_Z, "capture: a modifier and Z is Z");
    input_devices_set_code(&system->devices, keyboard, KEY_Z, false);
    input_devices_set_code(&system->devices, keyboard, HID_RIGHT_ALT, false);
    input_devices_end_frame(&system->devices);

    // An axis pushed past half. The pad's stick moved at some point (the
    // trigger no longer counts as proof of a real pad), or the pad would be
    // ignored as a fake one with the sticks pinned at -1 below.
    input_devices_set_axis(&system->devices, pad, InputAxis::left_y, 0.3f);
    input_devices_set_axis(&system->devices, pad, InputAxis::left_y, 0.0f);
    input_devices_set_axis(&system->devices, pad, InputAxis::left_trigger, 0.0f);
    input_capture_begin(system, pad);
    input_devices_set_axis(&system->devices, pad, InputAxis::left_trigger, 0.8f);
    check(!input_capture_poll(system, 1000, &source), "capture: a gamepad's control isn't taken at once");
    check(input_capture_poll(system, 1000 + system->settings.hold_ms, &source) && source.type == InputSourceType::axis_plus &&
              source.code == static_cast<uint16_t>(InputAxis::left_trigger),
          "capture: an axis, held");
    // An axis held when it starts: going back to the center is not the
    // other direction (the d-pad of a pad that reports it as an axis).
    input_devices_set_axis(&system->devices, pad, InputAxis::left_x, -1.0f);
    input_capture_begin(system, pad);
    input_devices_set_axis(&system->devices, pad, InputAxis::left_x, 0.0f);
    check(!input_capture_poll(system, 5000, &source), "capture: an axis let go is not a push");
    input_devices_set_axis(&system->devices, pad, InputAxis::left_x, -1.0f);
    input_capture_poll(system, 5000, &source);
    check(input_capture_poll(system, 5000 + system->settings.hold_ms, &source) && source.type == InputSourceType::axis_minus,
          "capture: pushed again after letting go");
    input_devices_set_axis(&system->devices, pad, InputAxis::left_x, 0.0f);
    input_capture_begin(system, pad);
    input_capture_cancel(system);
    check(!input_capture_poll(system, 9000, &source), "capture: cancelled");

    // A gamepad's button is taken once held 2 s (let go sooner, it isn't);
    // still held when the capture ends, it does nothing (BACK mustn't close
    // the window it was bound in) until pressed again.
    system->settings.ui_active = true;
    system->ports[0].clear();
    input_port_add(system, 0, 1);
    input_gui_set(system, 1, true);   // the gamepad drives the interface
    uint32_t back = static_cast<uint32_t>(InputAction::ui_back);
    input_capture_begin(system, pad);
    frame(system, 10000, &out);
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::east), true);
    frame(system, 10016, &out);
    check(!input_capture_poll(system, 10016, &source), "capture: held, not taken yet");
    float half = input_capture_hold_progress(system, 10016 + system->settings.hold_ms / 2);
    check(half > 0.4f && half < 0.6f, "capture: the hold's progress");
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::east), false);
    frame(system, 11000, &out);
    check(!input_capture_poll(system, 11000, &source) && input_capture_hold_progress(system, 11000) == 0.0f,
          "capture: let go too soon, not taken");
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::east), true);
    frame(system, 12000, &out);
    input_capture_poll(system, 12000, &source);
    check(input_capture_poll(system, 12000 + system->settings.hold_ms, &source) && source.type == InputSourceType::button &&
              source.code == static_cast<uint16_t>(InputButton::east),
          "capture: a button held 2 s");
    frame(system, 14100, &out);
    frame(system, 14200, &out);
    check(!out.gamepad_held[back], "capture: the button still held after it does nothing");
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::east), false);
    frame(system, 14300, &out);
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::east), true);
    frame(system, 14400, &out);
    check(out.gamepad_held[back], "capture: pressed again, it works");
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::east), false);
    frame(system, 14500, &out);

    system->settings.ui_active = false;

    // Removing a keyboard part renumbers the ports after it.
    InputBindingSet empty = {};
    uint32_t part = input_add_controller(system, keyboard, "Keyboard 2", &empty);
    input_leave_all(system);
    input_port_add(system, 0, part);
    input_port_add(system, 1, 1);   // the gamepad
    input_port_add(system, 1, 0);   // the first keyboard controller, removed next
    input_remove_controller(system, 0);
    check(input_port_has(system, 0, part - 1) && system->ports[1].size() == 1 && input_port_has(system, 1, 0),
          "remove: off its ports, the others renumbered");

    // Ignoring by hand, and using a fake one anyway.
    InputDevice* device = input_devices_find(&system->devices, pad);
    device->ignore = InputIgnore::yes;
    check(input_devices_ignored(device), "ignore: by hand");
    device->ignore = InputIgnore::no;
    device->axes_pinned_at_start = true;
    check(!input_devices_ignored(device), "ignore: a fake one used anyway");
    delete system;
}

static void test_core_profiles_move()
{
    InputSystem* system = new InputSystem{};
    input_core_profile_for(system, "sameboy", "", 1, "pad")->decided = true;
    input_core_profile_for(system, "sameboy", "tetris", 1, "pad");
    input_core_profile_for(system, "snes9x", "", 1, "pad");
    input_core_profile_for(system, "sameboy", "", 1, "other");
    input_core_profile_for(system, "sameboy", "", 257, "other")->decided = true;
    input_core_profiles_move(system, "sameboy", 1, 257);
    const InputCoreProfile* moved = input_core_profile(system, "sameboy", "", 257, "pad");
    check(moved != nullptr && moved->decided, "profiles move: the core's");
    check(input_core_profile(system, "sameboy", "tetris", 257, "pad") != nullptr, "profiles move: a game's");
    check(input_core_profile(system, "snes9x", "", 1, "pad") != nullptr, "profiles move: another core's stay");
    check(input_core_profile(system, "sameboy", "", 1, "other") != nullptr, "profiles move: not over one already there");
    delete system;
}

static void test_core_profiles()
{
    InputSystem* system = new InputSystem{};
    system->settings.keyboard_shares_port1 = false;
    uint32_t pad = input_devices_add(&system->devices, InputDeviceKind::gamepad, "pad-guid", "Pad");
    input_add_controllers_for_device(system, pad);
    input_join(system, 0);
    InputFrame out = {};

    // A custom profile for snes9x's device 257 on this pad: B on the top button.
    InputCoreProfile* profile = input_core_profile_for(system, "snes9x", "", 257, "pad-guid");
    profile->decided = true;
    profile->custom = true;
    InputBindingOverride change = {};
    change.action = InputAction::pad_b;
    change.sources[0] = button(InputButton::north);
    profile->overrides.push_back(change);

    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::north), true);
    frame(system, 0, &out);
    check((out.pad_buttons[0] & PAD_BIT_B) == 0, "core profile: not used without that core running");
    system->core_name = "snes9x";
    system->port_devices[0] = 257;
    frame(system, 16, &out);
    check((out.pad_buttons[0] & PAD_BIT_B) != 0, "core profile: used for that core and device");
    system->port_devices[0] = 1;
    frame(system, 32, &out);
    check((out.pad_buttons[0] & PAD_BIT_B) == 0, "core profile: not for another device");
    system->port_devices[0] = 257;
    profile->custom = false;
    frame(system, 48, &out);
    check((out.pad_buttons[0] & PAD_BIT_B) == 0, "core profile: kept the RetroPad");
    profile->custom = true;

    // Written and read back.
    SettingsFile file = {};
    input_config_write(system, &file);
    std::string text;
    settings_file_to_text(&file, nullptr, &text);
    check(text.find("[core:snes9x/257/pad-guid]") != std::string::npos && text.find("remap = custom") != std::string::npos &&
              text.find("pad.b = button:north") != std::string::npos,
          "core profile: written");
    SettingsFile parsed = {};
    settings_file_parse(&parsed, text.c_str(), text.size(), "test");
    InputSystem* back = new InputSystem{};
    input_config_read(back, &parsed);
    const InputCoreProfile* read = input_core_profile(back, "snes9x", "", 257, "pad-guid");
    check(read != nullptr && read->decided && read->custom && read->overrides.size() == 1 &&
              read->overrides[0].action == InputAction::pad_b,
          "core profile: read back");
    delete system;
    delete back;
}

// Combos (per core, bound in a remap) and a game's own remap over the core's.
static void test_combos_and_game_remaps()
{
    InputSystem* system = new InputSystem{};
    system->settings.keyboard_shares_port1 = false;
    uint32_t pad = input_devices_add(&system->devices, InputDeviceKind::gamepad, "pad-guid", "Pad");
    InputBindingSet pad_set = {};
    gamepad_bindings(&pad_set);
    input_add_controller(system, pad, "Pad", &pad_set);
    input_join(system, 0);
    system->core_name = "fbneo";
    InputFrame out = {};
    constexpr uint32_t PAD_BIT_Y = 1u << 1, PAD_BIT_X = 1u << 9, PAD_BIT_L = 1u << 10;

    // THREE PUNCHES on the core, bound to R1 in the core's remap (not custom: combos work anyway).
    std::string id = input_combo_add(system, "fbneo", "THREE PUNCHES", static_cast<uint16_t>(PAD_BIT_Y | PAD_BIT_X | PAD_BIT_L))->id;
    check(id == "c1" && input_combo_add(system, "fbneo", "", static_cast<uint16_t>(PAD_BIT_A))->id == "c2" &&
              input_combo_add(system, "snes9x", "", static_cast<uint16_t>(PAD_BIT_A))->id == "c1",
          "combos: ids per core");
    InputCoreProfile* core = input_core_profile_for(system, "fbneo", "", 1, "pad-guid");
    InputComboBinding binding = {};
    binding.combo = id;
    binding.sources[0] = button(InputButton::right_shoulder);
    core->combos.push_back(binding);
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::right_shoulder), true);
    frame(system, 0, &out);
    check(out.pad_buttons[0] == (PAD_BIT_Y | PAD_BIT_X | PAD_BIT_L), "combos: one input presses all its buttons");
    system->core_name = "snes9x";
    frame(system, 16, &out);
    check(out.pad_buttons[0] == 0, "combos: only for its core");
    system->core_name = "fbneo";

    // sf2's own remap (a copy, then changed): used in sf2 only.
    system->game_name = "sf2";
    InputCoreProfile copy = *core;
    copy.game = "sf2";
    copy.combos.clear();
    system->core_profiles.push_back(copy);
    frame(system, 32, &out);
    check(out.pad_buttons[0] == 0, "game remap: the game's, without the combo");
    system->game_name = "kof98";
    frame(system, 48, &out);
    check(out.pad_buttons[0] == (PAD_BIT_Y | PAD_BIT_X | PAD_BIT_L), "game remap: other games use the core's");

    // Written and read back.
    SettingsFile file = {};
    input_config_write(system, &file);
    std::string text;
    settings_file_to_text(&file, nullptr, &text);
    check(text.find("[combos:fbneo]") != std::string::npos && text.find("c1 = pad.y+pad.x+pad.l | THREE PUNCHES") != std::string::npos &&
              text.find("[game:fbneo/1/pad-guid/sf2]") != std::string::npos &&
              text.find("combo.c1 = button:right_shoulder") != std::string::npos,
          "combos: written");
    SettingsFile parsed = {};
    settings_file_parse(&parsed, text.c_str(), text.size(), "test");
    InputSystem* back = new InputSystem{};
    input_config_read(back, &parsed);
    const InputCombo* combo = input_combo(back, "fbneo", "c1");
    check(combo != nullptr && combo->name == "THREE PUNCHES" && combo->buttons == (PAD_BIT_Y | PAD_BIT_X | PAD_BIT_L) &&
              back->combos.size() == 3,
          "combos: read back");
    const InputCoreProfile* read = input_core_profile(back, "fbneo", "", 1, "pad-guid");
    check(read != nullptr && read->combos.size() == 1 && read->combos[0].combo == "c1" &&
              input_core_profile(back, "fbneo", "sf2", 1, "pad-guid") != nullptr,
          "game remap: read back");

    // Removing a combo unbinds it everywhere.
    input_combo_remove(system, "fbneo", "c1");
    core = input_core_profile_for(system, "fbneo", "", 1, "pad-guid");   // (the list grew since: look it up again)
    check(input_combo(system, "fbneo", "c1") == nullptr && core->combos.empty(), "combos: removed and unbound");
    delete system;
    delete back;
}

// Macros: steps over frames, once or again while held, written and read back.
static void test_macros()
{
    InputSystem* system = new InputSystem{};
    system->settings.keyboard_shares_port1 = false;
    uint32_t pad = input_devices_add(&system->devices, InputDeviceKind::gamepad, "pad-guid", "Pad");
    InputBindingSet pad_set = {};
    gamepad_bindings(&pad_set);
    input_add_controller(system, pad, "Pad", &pad_set);
    input_join(system, 0);
    system->core_name = "fbneo";
    InputFrame out = {};
    constexpr uint32_t DOWN = 1u << 5, RIGHT = 1u << 7;

    InputMacro* macro = input_macro_add(system, "fbneo", "HADOUKEN");
    InputMacroStep steps[4] = {{static_cast<uint16_t>(DOWN), 2}, {static_cast<uint16_t>(DOWN | RIGHT), 2},
                               {static_cast<uint16_t>(RIGHT | PAD_BIT_A), 2}, {0, 1}};
    for (int i = 0; i < 4; i++)
    {
        macro->steps.push_back(steps[i]);
    }
    std::string id = macro->id;
    check(id == "m1" && input_macro_frames(macro) == 7, "macros: id and length");
    InputCoreProfile* core = input_core_profile_for(system, "fbneo", "", 1, "pad-guid");
    InputComboBinding binding = {};
    binding.combo = id;
    binding.sources[0] = button(InputButton::north);
    core->combos.push_back(binding);

    // Pressed once (and let go at once): the whole sequence plays.
    uint16_t seen[9] = {};
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::north), true);
    for (int f = 0; f < 9; f++)
    {
        frame(system, static_cast<uint64_t>(f) * 16, &out);
        seen[f] = out.pad_buttons[0];
        input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::north), false);
    }
    check(seen[0] == DOWN && seen[1] == DOWN && seen[2] == (DOWN | RIGHT) && seen[4] == (RIGHT | PAD_BIT_A) &&
              seen[6] == 0 && seen[7] == 0 && seen[8] == 0,
          "macros: plays its steps once");

    // Repeat: again while held, not after.
    system->macros[0].repeat = true;
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::north), true);
    for (int f = 0; f < 9; f++)
    {
        frame(system, 200 + static_cast<uint64_t>(f) * 16, &out);
        seen[f] = out.pad_buttons[0];
    }
    check(seen[7] == DOWN && seen[8] == DOWN, "macros: repeat plays again while held");
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::north), false);
    for (int f = 0; f < 9; f++)
    {
        frame(system, 400 + static_cast<uint64_t>(f) * 16, &out);
    }
    check(out.pad_buttons[0] == 0, "macros: ...and stops at the end once let go");

    // Written and read back.
    SettingsFile file = {};
    input_config_write(system, &file);
    std::string text;
    settings_file_to_text(&file, nullptr, &text);
    check(text.find("m1 = pad.down:2 pad.down+pad.right:2 pad.right+pad.a:2 -:1 | repeat | HADOUKEN") != std::string::npos &&
              text.find("macro.m1 = button:north") != std::string::npos,
          "macros: written");
    SettingsFile parsed = {};
    settings_file_parse(&parsed, text.c_str(), text.size(), "test");
    InputSystem* back = new InputSystem{};
    input_config_read(back, &parsed);
    const InputMacro* read = input_macro(back, "fbneo", "m1");
    check(read != nullptr && read->repeat && read->name == "HADOUKEN" && read->steps.size() == 4 && read->steps[3].buttons == 0 &&
              read->steps[1].buttons == (DOWN | RIGHT) && input_macro_frames(read) == 7,
          "macros: read back");
    const InputCoreProfile* read_core = input_core_profile(back, "fbneo", "", 1, "pad-guid");
    check(read_core != nullptr && read_core->combos.size() == 1 && read_core->combos[0].combo == "m1", "macros: binding read back");

    // The controller's RetroPad as a recording sees it (no layers).
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::east), true);
    check(input_controller_pad_buttons(system, 0, 0) == PAD_BIT_A, "macros: what a recording takes");
    input_macro_remove(system, "fbneo", "m1");
    core = input_core_profile_for(system, "fbneo", "", 1, "pad-guid");
    check(input_macro(system, "fbneo", "m1") == nullptr && core->combos.empty(), "macros: removed and unbound");
    delete system;
    delete back;
}

// Turbo: a remap row's (its speed by double / triple taps) and TURBO
// BUTTON's for the session.
static void test_turbo()
{
    InputSystem* system = new InputSystem{};
    system->settings.keyboard_shares_port1 = false;
    uint32_t pad = input_devices_add(&system->devices, InputDeviceKind::gamepad, "pad-guid", "Pad");
    InputBindingSet pad_set = {};
    gamepad_bindings(&pad_set);
    input_add_controller(system, pad, "Pad", &pad_set);
    input_join(system, 0);
    system->core_name = "nestopia";
    InputFrame out = {};
    uint32_t west = static_cast<uint32_t>(InputButton::west);
    uint32_t east = static_cast<uint32_t>(InputButton::east);
    uint32_t r1 = static_cast<uint32_t>(InputButton::right_shoulder);

    // A on east as it is, and on west with turbo (2 frames); TURBO BUTTON on R.
    InputCoreProfile* profile = input_core_profile_for(system, "nestopia", "", 1, "pad-guid");
    profile->decided = true;
    profile->custom = true;
    InputBindingOverride a = {};
    a.action = InputAction::pad_a;
    a.sources[0] = button(InputButton::east);
    a.sources[1] = button(InputButton::west);
    a.sources[1].turbo = 2;
    profile->overrides.push_back(a);
    InputBindingOverride turbo = {};
    turbo.action = InputAction::pad_turbo;
    turbo.sources[0] = button(InputButton::right_shoulder);
    profile->overrides.push_back(turbo);

    uint64_t now = 0;
    bool pattern[6] = {};
    input_devices_set_code(&system->devices, pad, west, true);
    for (int f = 0; f < 6; f++)
    {
        now += 16;
        frame(system, now, &out);
        pattern[f] = (out.pad_buttons[0] & PAD_BIT_A) != 0;
    }
    check(pattern[0] && pattern[1] && !pattern[2] && !pattern[3] && pattern[4] && pattern[5], "turbo: 2 frames on, 2 off, from the first");
    input_devices_set_code(&system->devices, pad, west, false);
    now += 500;
    frame(system, now, &out);

    // Double tap: faster (1 frame), kept in the remap, saved.
    for (int t = 0; t < 2; t++)
    {
        input_devices_set_code(&system->devices, pad, west, true);
        now += 16;
        frame(system, now, &out);
        input_devices_set_code(&system->devices, pad, west, false);
        now += 16;
        frame(system, now, &out);
    }
    now += INPUT_TURBO_TAP_MS + 16;
    frame(system, now, &out);
    profile = input_core_profile_for(system, "nestopia", "", 1, "pad-guid");
    check(out.profiles_changed && profile->overrides[0].sources[1].turbo == 1, "turbo: a double tap makes it faster");
    for (int t = 0; t < 3; t++)
    {
        input_devices_set_code(&system->devices, pad, west, true);
        now += 16;
        frame(system, now, &out);
        input_devices_set_code(&system->devices, pad, west, false);
        now += 16;
        frame(system, now, &out);
    }
    now += INPUT_TURBO_TAP_MS + 16;
    frame(system, now, &out);
    check(profile->overrides[0].sources[1].turbo == 2, "turbo: a triple tap makes it slower");

    // TURBO BUTTON + east: east's turbo on for the session, the press not passed on.
    input_devices_set_code(&system->devices, pad, r1, true);
    now += 16;
    frame(system, now, &out);
    input_devices_set_code(&system->devices, pad, east, true);
    now += 16;
    frame(system, now, &out);
    check(out.pad_buttons[0] == 0 && system->controllers[0].turbo_session.size() == 1, "turbo button: east's turbo on, not passed on");
    input_devices_set_code(&system->devices, pad, r1, false);
    input_devices_set_code(&system->devices, pad, east, false);
    now += 16;
    frame(system, now, &out);
    input_devices_set_code(&system->devices, pad, east, true);
    for (int f = 0; f < 6; f++)
    {
        now += 16;
        frame(system, now, &out);
        pattern[f] = (out.pad_buttons[0] & PAD_BIT_A) != 0;
    }
    check(pattern[0] && pattern[1] && !pattern[2] && !pattern[3], "turbo button: east now pulses");
    input_devices_set_code(&system->devices, pad, east, false);
    now += 500;
    frame(system, now, &out);
    input_devices_set_code(&system->devices, pad, r1, true);
    input_devices_set_code(&system->devices, pad, east, true);
    now += 16;
    frame(system, now, &out);
    check(system->controllers[0].turbo_session.empty(), "turbo button: again turns it off");
    // On again, then another game: forgotten.
    input_devices_set_code(&system->devices, pad, east, false);
    now += 16;
    frame(system, now, &out);
    input_devices_set_code(&system->devices, pad, east, true);
    now += 16;
    frame(system, now, &out);
    check(system->controllers[0].turbo_session.size() == 1, "turbo button: on again");
    std::string game = system->game_name;
    system->game_name = "another game";
    now += 16;
    frame(system, now, &out);
    check(system->controllers[0].turbo_session.empty(), "turbo button: another game forgets it, its buttons still held");
    system->game_name = game;
    input_leave_all(system);
    check(system->controllers[0].turbo_session.empty(), "turbo button: a new game forgets it");

    // Text form.
    InputSource parsed = {};
    char text[64] = {};
    InputSource fast = button(InputButton::west);
    fast.turbo = 3;
    check(input_source_format(fast, text, sizeof(text)) && std::strcmp(text, "button:west*3") == 0 &&
              input_source_parse(text, &parsed) && parsed.turbo == 3 && parsed.code == static_cast<uint16_t>(InputButton::west),
          "turbo: written and read as *frames");
    delete system;
}

// The ports' cursors: a mouse (on port 1 with a click; its position when it is
// the only one, else its motion), a stick moving it, the buttons.
static void test_cursor()
{
    InputSystem* system = new InputSystem{};
    system->settings.keyboard_shares_port1 = false;
    system->view_x = 100.0f;
    system->view_y = 50.0f;
    system->view_width = 640.0f;
    system->view_height = 480.0f;
    uint32_t mouse = input_devices_add(&system->devices, InputDeviceKind::mouse, "mouse", "Mouse");
    input_add_controllers_for_device(system, mouse);
    InputFrame out = {};
    frame(system, 0, &out);
    uint32_t left = static_cast<uint32_t>(InputMouseButton::left);
    check(input_controller_port(system, 0) == INPUT_NO_PORT && input_controller_profile_id(system, 0) == "mouse",
          "cursor: the mouse is on no port by itself");
    input_devices_set_position(&system->devices, mouse, 50.0f, 290.0f);   // left of the image
    input_devices_set_code(&system->devices, mouse, left, true);
    frame(system, 2, &out);
    check(input_controller_port(system, 0) == INPUT_NO_PORT, "cursor: a click out of the image joins nothing");
    input_devices_set_code(&system->devices, mouse, left, false);
    frame(system, 4, &out);
    input_devices_set_position(&system->devices, mouse, 420.0f, 290.0f);
    input_devices_set_code(&system->devices, mouse, left, true);
    frame(system, 6, &out);
    check(out.joined_port == 0 && input_port_has(system, 0, 0), "cursor: a click on the image joins port 1");
    check(out.mouse_buttons[0] == 0, "cursor: ...and that click isn't the game's");
    check(input_ports_next_free(system, 0) == 0, "cursor: a mouse alone doesn't take the port");
    input_devices_set_code(&system->devices, mouse, left, false);
    frame(system, 8, &out);
    check(input_controller_label(system, 0) == "Mouse", "names: the first of a name has no number");

    // The only mouse: its position on the image, its motion, its buttons.
    input_devices_add_motion(&system->devices, mouse, 12.0f, -3.0f);
    input_devices_set_position(&system->devices, mouse, 420.0f, 290.0f);   // the image's centre
    input_devices_set_code(&system->devices, mouse, static_cast<uint32_t>(InputMouseButton::left), true);
    input_devices_wheel(&system->devices, mouse, true);
    frame(system, 16, &out);
    check(out.mouse_dx[0] == 12 && out.mouse_dy[0] == -3, "cursor: a mouse's motion");
    check(input_devices_active(input_devices_find_const(&system->devices, mouse), 16), "activity: a mouse moved is lit");
    check(out.cursor_x[0] == 0 && out.cursor_y[0] == 0 && !out.cursor_off[0], "cursor: a lone mouse's position");
    check((out.mouse_buttons[0] & (1u << static_cast<uint32_t>(InputFrameMouse::left))) != 0 &&
              (out.mouse_buttons[0] & (1u << static_cast<uint32_t>(InputFrameMouse::wheel_up))) != 0,
          "cursor: click and wheel");
    frame(system, 32, &out);
    check(out.mouse_dx[0] == 0 && (out.mouse_buttons[0] & (1u << static_cast<uint32_t>(InputFrameMouse::wheel_up))) == 0,
          "cursor: motion and wheel last a frame");
    input_devices_add_motion(&system->devices, mouse, 1.0f, 0.0f);
    input_devices_set_position(&system->devices, mouse, 50.0f, 290.0f);   // left of the image
    frame(system, 48, &out);
    check(out.cursor_off[0] && out.cursor_x[0] == -32767, "cursor: off the image (a lightgun's reload aim)");
    input_devices_set_code(&system->devices, mouse, static_cast<uint32_t>(InputMouseButton::left), false);
    input_devices_set_code(&system->devices, mouse, static_cast<uint32_t>(InputMouseButton::right), true);
    frame(system, 64, &out);
    check((out.mouse_buttons[0] & (1u << static_cast<uint32_t>(InputFrameMouse::reload))) != 0 &&
              (out.mouse_buttons[0] & (1u << static_cast<uint32_t>(InputFrameMouse::right))) != 0,
          "cursor: right button is right click and reload");
    input_devices_set_code(&system->devices, mouse, static_cast<uint32_t>(InputMouseButton::right), false);
    frame(system, 80, &out);
    check(!input_devices_active(input_devices_find_const(&system->devices, mouse), 80 + INPUT_ACTIVE_MS),
          "activity: the light goes out once it rests");

    // A gamepad on port 2: its right stick moves port 2's cursor, R2 clicks.
    uint32_t pad = input_devices_add(&system->devices, InputDeviceKind::gamepad, "pad-guid", "Pad");
    input_add_controllers_for_device(system, pad);
    input_port_add(system, 1, 1);
    input_devices_set_axis(&system->devices, pad, InputAxis::right_x, 0.5f);   // (a real stick first)
    input_devices_set_axis(&system->devices, pad, InputAxis::right_x, 1.0f);
    input_devices_set_axis(&system->devices, pad, InputAxis::right_trigger, 1.0f);
    for (int f = 0; f < 20; f++)
    {
        frame(system, 100 + static_cast<uint64_t>(f) * 16, &out);
    }
    check(out.cursor_x[1] > 16000 && out.cursor_y[1] == 0 && out.mouse_dx[1] > 0, "cursor: a stick moves it");
    check((out.mouse_buttons[1] & (1u << static_cast<uint32_t>(InputFrameMouse::left))) != 0, "cursor: R2 is the click / trigger");
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::start), true);
    frame(system, 430, &out);
    check((out.mouse_buttons[1] & (1u << static_cast<uint32_t>(InputFrameMouse::gun_start))) != 0, "cursor: the lightgun's START");
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::start), false);
    for (int f = 0; f < 60; f++)
    {
        frame(system, 500 + static_cast<uint64_t>(f) * 16, &out);
    }
    check(out.cursor_x[1] == 32767, "cursor: a stick keeps it on the image");
    check(out.cursor_x[0] == -32767, "cursor: each port its own");
    input_devices_set_axis(&system->devices, pad, InputAxis::right_x, 0.0f);
    input_devices_set_axis(&system->devices, pad, InputAxis::right_trigger, 0.0f);

    // A second mouse: positions are the system's then, motion moves each port's.
    uint32_t second = input_devices_add(&system->devices, InputDeviceKind::mouse, "mouse", "Mouse");
    input_add_controllers_for_device(system, second);
    check(second != mouse && system->controllers.size() == 3, "cursor: a second mouse, its own controller");
    check(input_controller_label(system, 0) == "Mouse 1" && input_controller_label(system, 2) == "Mouse 2" &&
              input_controller_label(system, 1) == "Pad",
          "names: two of a name are numbered from 1, others not");
    check(input_devices_label(&system->devices, mouse) == "Mouse 1" && input_devices_label(&system->devices, second) == "Mouse 2" &&
              input_devices_label(&system->devices, pad) == "Pad",
          "names: devices by the same rule");
    std::vector<std::string> parts = {"Keyboard", "Keyboard 2", "Pad"};
    check(input_numbered_label(&parts, 0) == "Keyboard 1" && input_numbered_label(&parts, 1) == "Keyboard 2" &&
              input_numbered_label(&parts, 2) == "Pad",
          "names: a keyboard part numbers the first one too");
    // Two phones called the same, the first with a second pad ("Phone 2").
    std::vector<std::string> phones = {"Phone", "Phone 2", "Phone"};
    check(input_numbered_label(&phones, 0) == "Phone 1" && input_numbered_label(&phones, 1) == "Phone 2" &&
              input_numbered_label(&phones, 2) == "Phone 3",
          "names: a number a name already has is skipped");
    // Grabbed, they are told apart: the second's click joins its own port
    // wherever the window's pointer was, and each moves its own cursor.
    input_leave(system, 2);
    system->settings.mouse_grabbed = true;
    input_devices_find(&system->devices, second)->join_from = 2;
    input_devices_set_position(&system->devices, second, 1.0f, 1.0f);   // off the image
    input_devices_set_code(&system->devices, second, static_cast<uint32_t>(InputMouseButton::left), true);
    frame(system, 1980, &out);
    check(out.joined_port == 2 && input_port_has(system, 2, 2), "cursor: grabbed, a second mouse's click joins its port");
    input_devices_set_code(&system->devices, second, static_cast<uint32_t>(InputMouseButton::left), false);
    frame(system, 1990, &out);
    input_leave(system, 2);
    system->settings.ui_active = true;
    input_devices_set_code(&system->devices, second, static_cast<uint32_t>(InputMouseButton::left), true);
    frame(system, 1992, &out);
    check(out.joined_port == 2 && out.mouse_buttons[2] == 0, "cursor: grabbed, a click over a menu joins too");
    system->settings.ui_active = false;
    frame(system, 1994, &out);
    check(out.mouse_buttons[2] == 0, "cursor: ...and that click never reaches the game");
    input_devices_set_code(&system->devices, second, static_cast<uint32_t>(InputMouseButton::left), false);
    frame(system, 1996, &out);
    int16_t first_x = out.cursor_x[0];
    input_devices_add_motion(&system->devices, second, 32.0f, 0.0f);
    input_devices_set_position(&system->devices, second, 420.0f, 290.0f);
    frame(system, 2000, &out);
    check(out.cursor_x[2] == 3276 && out.mouse_dx[2] == 32, "cursor: with two mice, motion moves each");
    check(out.cursor_x[0] == first_x, "cursor: ...and not the other's");
    system->cursor_area[2].right = 0.5f;
    input_devices_add_motion(&system->devices, second, 5000.0f, 0.0f);
    frame(system, 2005, &out);
    check(out.cursor_x[2] == 16383, "cursor: moving keeps it in its area");
    system->cursor_area[2] = InputCursorArea{};
    system->settings.mouse_grabbed = false;
    input_devices_add_motion(&system->devices, second, 4.0f, 0.0f);
    frame(system, 2010, &out);
    check(out.cursor_x[2] == 0, "cursor: free again, the one that moves is where the pointer is");

    // Text form; a mouse button is taken once held (a click may be for the window).
    InputSource parsed = {};
    check(input_source_parse("mouse:wheel_down", &parsed) && parsed.type == InputSourceType::mouse &&
              parsed.code == static_cast<uint16_t>(InputMouseButton::wheel_down),
          "cursor: mouse sources as text");
    input_capture_begin(system, mouse);
    input_devices_set_code(&system->devices, mouse, static_cast<uint32_t>(InputMouseButton::middle), true);
    InputSource taken = {};
    check(!input_capture_poll(system, 3000, &taken), "cursor: a click isn't taken at once");
    check(input_capture_poll(system, 3000 + system->settings.hold_ms, &taken) && taken.type == InputSourceType::mouse,
          "cursor: ...held, it is");
    delete system;
}

static void test_layouts()
{
    InputLayouts layouts = {};
    static const char GENESIS[] =
        "[layout]\nname = GENESIS\norder = 40\nsdl_types = segagenesis\ndpad = yes\nsticks = 0\nface = six\n"
        "extensions = md gen smd\ncores = genesis_plus_gx\n"
        "controllers = MD Joypad 6 Button | MD Joypad 6 Button + Teamplayer\n"
        "[labels]\na = A\nb = B\nrightshoulder = C\nx = X\ny = Y\nleftshoulder = Z\nstart = START\n"
        "[touch]\nface = six\nbuttons = y:A b:B a:C l:X x:Y r:Z\n";
    SettingsFile file = {};
    settings_file_parse(&file, GENESIS, sizeof(GENESIS) - 1, "test");
    input_layouts_add(&layouts, "Sega", "genesis6", &file);
    input_layouts_ensure_generic(&layouts);
    check(layouts.layouts.size() == 2 && layouts.layouts[0].id == "Generic/generic", "layouts: generic built in, sorted first");
    std::vector<std::string> makers;
    input_layouts_makers(&layouts, &makers);
    check(makers.size() == 2 && makers[0] == "Generic" && makers[1] == "Sega", "layouts: makers in order");
    const InputLayout* genesis = input_layouts_find(&layouts, "Sega/genesis6");
    check(genesis != nullptr && genesis->name == "GENESIS", "layouts: read by id");
    check(input_layouts_for_type(&layouts, "segagenesis") == genesis, "layouts: picked by SDL type");
    check(input_layouts_for_extension(&layouts, "gen") == genesis && input_layouts_for_extension(&layouts, "sfc") == nullptr,
          "layouts: picked by a game's extension");
    check(input_layouts_for_core(&layouts, "Genesis Plus GX") == genesis && input_layouts_for_core(&layouts, "genesis_plus") == nullptr &&
              input_layouts_for_core(&layouts, "") == nullptr,
          "layouts: picked by the core, however it is written");
    check(input_layouts_for_controller(&layouts, "MD Joypad 6 Button + Teamplayer") == genesis &&
              input_layouts_for_controller(&layouts, "MD Joypad 6 Button") == genesis &&
              input_layouts_for_controller(&layouts, "Joypad Auto") == nullptr && input_layouts_for_controller(&layouts, nullptr) == nullptr,
          "layouts: picked by the core's name for the controller");
    check(genesis != nullptr && genesis->touch.size() == 2 && genesis->touch[0].key == "face" && genesis->touch[0].value == "six" &&
              layouts.layouts[0].touch.empty(),
          "layouts: the touch pad's rows");
    check(genesis != nullptr && input_layout_has(genesis, InputMapControl::right_shoulder) &&
              genesis->labels[static_cast<uint32_t>(InputMapControl::right_shoulder)] == "C",
          "layouts: a labelled button is on the pad");
    check(genesis != nullptr && !input_layout_has(genesis, InputMapControl::left_trigger), "layouts: an unlisted button isn't");
    check(genesis != nullptr && !input_layout_has(genesis, InputMapControl::left_x) && input_layout_has(genesis, InputMapControl::dpad_up),
          "layouts: no sticks, a d-pad");
    check(genesis != nullptr && genesis->six_face && !layouts.layouts[0].six_face, "layouts: a six-button face");
    check(!input_layout_has(&layouts.layouts[0], InputMapControl::right_paddle1), "layouts: extras aren't on a layout");

    // A touch pad only one: its buttons come from [touch], but not a keypad's.
    static const char COLECO[] =
        "[layout]\nname = COLECO\npad = no\nsticks = 0\n"
        "[touch]\nface = two\nbuttons = b:L a:R\nkeypad = y:1 x:2\nmiddle = start:RUN\n";
    SettingsFile touch_file = {};
    settings_file_parse(&touch_file, COLECO, sizeof(COLECO) - 1, "test");
    input_layouts_add(&layouts, "Coleco", "coleco", &touch_file);
    const InputLayout* coleco = input_layouts_find(&layouts, "Coleco/coleco");
    check(coleco != nullptr && input_layout_has(coleco, InputMapControl::south) && input_layout_has(coleco, InputMapControl::east) &&
              input_layout_has(coleco, InputMapControl::start) &&
              coleco->labels[static_cast<uint32_t>(InputMapControl::south)] == "L",
          "layouts: a touch pad only one has its touch buttons");
    check(coleco != nullptr && !input_layout_has(coleco, InputMapControl::west) && !input_layout_has(coleco, InputMapControl::back),
          "layouts: ...not the keypad's, or one it doesn't name");

    // Only a drawing: found for its games and cores by the call for drawings, not by STYLE's.
    static const char HANDHELD[] =
        "[layout]\nname = HANDHELD\npad = no\npicture = gb\nextensions = gen gb\ncores = genesis_plus_gx handy\n"
        "[labels]\na = B\nb = A\n";
    SettingsFile drawing_file = {};
    settings_file_parse(&drawing_file, HANDHELD, sizeof(HANDHELD) - 1, "test");
    input_layouts_add(&layouts, "Any", "handheld", &drawing_file);
    const InputLayout* handheld = input_layouts_find(&layouts, "Any/handheld");
    check(handheld != nullptr && handheld->drawing_only && handheld->picture == "gb", "layouts: only a drawing");
    check(input_layouts_for_extension(&layouts, "gb") == nullptr && input_layouts_for_core(&layouts, "handy") == nullptr,
          "layouts: a drawing isn't a STYLE");
    check(input_layouts_picture_for(&layouts, "gb", nullptr) == handheld && input_layouts_picture_for(&layouts, "", "handy") == handheld,
          "layouts: a drawing by its games, and by its cores");
    check(input_layouts_picture_for(&layouts, "sfc", nullptr) == nullptr, "layouts: no drawing: nothing");
}

static void test_pad_positions()
{
    // Where a source is on the drawn pad.
    check(input_map_control_for_source(button(InputButton::south)) == InputMapControl::south, "pad: bottom button");
    check(input_map_control_for_source(button(InputButton::guide)) == InputMapControl::guide, "pad: guide");
    check(input_map_control_for_source(button(InputButton::touchpad)) == InputMapControl::count, "pad: not drawn");
    check(input_map_control_for_source(button(InputButton::left_paddle1)) == InputMapControl::left_paddle1 &&
              input_map_control_for_source(button(InputButton::misc5)) == InputMapControl::l4,
          "pad: the extras");
    check(!input_map_control_is_stick(InputMapControl::right_paddle1), "pad: an extra isn't a stick");
    check(std::strcmp(input_map_control_sdl_name(InputMapControl::left_paddle1), "paddle2") == 0 &&
              static_cast<uint32_t>(InputMapControl::left_paddle1) < static_cast<uint32_t>(InputMapControl::right_paddle1) &&
              std::strcmp(input_map_control_sdl_name(InputMapControl::l4), "misc5") == 0,
          "pad: the paddles asked left first (SDL's paddle2), L4 on misc5");
    InputSource up = {};
    up.type = InputSourceType::axis_minus;
    up.code = static_cast<uint16_t>(InputAxis::left_y);
    check(input_map_control_for_source(up) == InputMapControl::left_y, "pad: stick pushed up");
    InputSource trigger = {};
    trigger.type = InputSourceType::axis_plus;
    trigger.code = static_cast<uint16_t>(InputAxis::right_trigger);
    check(input_map_control_for_source(trigger) == InputMapControl::right_trigger, "pad: trigger");
    InputSource key = {};
    key.type = InputSourceType::key;
    key.code = HID_F1;
    check(input_map_control_for_source(key) == InputMapControl::count, "pad: a key isn't on it");
    check(input_map_control_is_stick(InputMapControl::right_y) && !input_map_control_is_stick(InputMapControl::count),
          "pad: sticks");
}

// Keys by character (Andrés, 2026-12-21): their names and text form, and
// the keys by place of older files read as the US layout's characters.
static bool key_text(const char* text, uint32_t code, const char* written)
{
    InputSource source = {};
    char out[64] = {};
    return input_source_parse(text, &source) && source.type == InputSourceType::key && source.code == code &&
           input_source_format(source, out, sizeof(out)) && std::strcmp(out, written) == 0;
}

static void test_key_characters()
{
    check(input_key_character('Z') == KEY_Z && input_key_character('z') == KEY_Z, "keys: a letter in either case is one key");
    check(input_key_character(' ') == 44, "keys: a space is the Space key");
    check(input_key_character(0x7f) == 0 && input_key_character(0x100) == 0 && input_key_character(0) == 0,
          "keys: no code for what isn't printable Latin-1");
    check(input_key_character_of(KEY_Z) == 'z' && input_key_character_of(HID_F1) == 0, "keys: the character back");
    check(input_key_character(0xd1) == input_key_character(0xf1), "keys: Ñ and ñ are one key");
    check(std::strcmp(input_key_name(input_key_character(0xf1)), "\xc3\x91") == 0, "keys: ñ is named Ñ");
    check(std::strcmp(input_key_name(input_key_character('[')), "[") == 0, "keys: [ is named [");
    check(std::strcmp(input_key_name(HID_F1), "F1") == 0 && input_key_name(29) == nullptr,
          "keys: F1 keeps its name; a letter's old place has none");

    // Round trips.
    check(key_text("key:Z", KEY_Z, "key:Z"), "keys: Z");
    check(key_text("key:z", KEY_Z, "key:Z"), "keys: z read as Z");
    check(key_text("key:[", INPUT_KEY_CHARACTER + '[', "key:["), "keys: [");
    check(key_text("key:]", INPUT_KEY_CHARACTER + ']', "key:]"), "keys: ]");
    check(key_text("key:=", INPUT_KEY_CHARACTER + '=', "key:="), "keys: =");
    check(key_text("key:-", INPUT_KEY_CHARACTER + '-', "key:-"), "keys: -");
    check(key_text("key:+", INPUT_KEY_CHARACTER + '+', "key:+"), "keys: +");
    check(key_text("key:#", INPUT_KEY_CHARACTER + '#', "key:#"), "keys: # (a German key)");
    check(key_text("key:\xc3\xb1", INPUT_KEY_CHARACTER + 0xf1, "key:\xc3\x91"), "keys: ñ read and written as Ñ");
    check(key_text("key:\xc2\xb4", INPUT_KEY_CHARACTER + 0xb4, "key:\xc2\xb4"), "keys: the acute accent (Spanish)");
    check(key_text("key:Return", HID_RETURN, "key:Return"), "keys: Return");
    check(key_text("key:Space", 44, "key:Space"), "keys: Space");
    check(key_text("key:LeftShift", HID_LEFT_SHIFT, "key:LeftShift"), "keys: Left Shift");
    check(key_text("key:KeypadMinus", 86, "key:KeypadMinus"), "keys: the keypad's - stays its own");
    InputSource source = {};
    char out[64] = {};
    check(input_source_parse("key:**3", &source) && source.code == INPUT_KEY_CHARACTER + '*' && source.turbo == 3 &&
              input_source_format(source, out, sizeof(out)) && std::strcmp(out, "key:**3") == 0,
          "keys: * with turbo");
    check(input_source_parse("key:@@50", &source) && source.code == INPUT_KEY_CHARACTER + '@' && source.percent == 50 &&
              input_source_format(source, out, sizeof(out)) && std::strcmp(out, "key:@@50") == 0,
          "keys: @ at a percent");
    check(input_source_parse("key:[*2", &source) && source.code == INPUT_KEY_CHARACTER + '[' && source.turbo == 2,
          "keys: [ with turbo");
    check(!input_source_parse("key:ZZ", &source) && !input_source_parse("key:\xc4\x9b", &source) &&
              !input_source_parse("key:", &source),
          "keys: two characters, one outside Latin-1, nothing: refused");

    // Older files: keys by place.
    check(key_text("key:#29", KEY_Z, "key:Z"), "migration: #29 (the Z place) is Z");
    check(key_text("key:#47", INPUT_KEY_CHARACTER + '[', "key:["), "migration: #47 is [");
    check(key_text("key:#30", INPUT_KEY_CHARACTER + '1', "key:1"), "migration: #30 is 1");
    check(key_text("key:#39", INPUT_KEY_CHARACTER + '0', "key:0"), "migration: #39 is 0");
    check(key_text("key:#58", HID_F1, "key:F1"), "migration: #58 is F1");
    check(key_text("key:#101", 101, "key:#101"), "migration: a key with no name stays a number");
    check(key_text("key:LeftBracket", INPUT_KEY_CHARACTER + '[', "key:["), "migration: LeftBracket is [");
    check(key_text("key:RightBracket", INPUT_KEY_CHARACTER + ']', "key:]"), "migration: RightBracket is ]");
    check(key_text("key:Minus", INPUT_KEY_CHARACTER + '-', "key:-"), "migration: Minus is -");
    check(key_text("key:Equals", INPUT_KEY_CHARACTER + '=', "key:="), "migration: Equals is =");
    check(key_text("key:Backslash", INPUT_KEY_CHARACTER + '\\', "key:\\"), "migration: Backslash is \\");
    check(key_text("key:Semicolon", INPUT_KEY_CHARACTER + ';', "key:;"), "migration: Semicolon is ;");
    check(key_text("key:Apostrophe", INPUT_KEY_CHARACTER + '\'', "key:'"), "migration: Apostrophe is '");
    check(key_text("key:Grave", INPUT_KEY_CHARACTER + '`', "key:`"), "migration: Grave is `");
    check(key_text("key:Comma", INPUT_KEY_CHARACTER + ',', "key:,"), "migration: Comma is ,");
    check(key_text("key:Period", INPUT_KEY_CHARACTER + '.', "key:."), "migration: Period is .");
    check(key_text("key:Slash", INPUT_KEY_CHARACTER + '/', "key:/"), "migration: Slash is /");
    check(input_key_from_us_usage(4) == input_key_character('a') && input_key_from_us_usage(82) == HID_UP,
          "migration: A's place is A, Up stays Up");

    // The defaults by character.
    InputBindingSet keys;
    input_default_keyboard_bindings(&keys);
    InputSource zoom_out = {};
    zoom_out.type = InputSourceType::key;
    zoom_out.code = input_key_character('[');
    InputSource b = {};
    b.type = InputSourceType::key;
    b.code = KEY_Z;
    check(input_is_bound(&keys, InputAction::hotkey_zoom_out, zoom_out) && input_is_bound(&keys, InputAction::pad_b, b),
          "defaults: ZOOM OUT on [, B on Z");
}

// Conflicts: two actions on one control that would fire together.
static void test_conflicts()
{
    InputConflict found[16] = {};
    InputBindingSet keys = {};
    input_default_bindings(InputDeviceKind::keyboard, &keys);
    InputBindingSet pad = {};
    input_default_gamepad_bindings(&pad);
    check(input_binding_conflicts(&keys, found, 16) == 0, "conflicts: none in the keyboard's defaults");
    check(input_binding_conflicts(&pad, found, 16) == 0, "conflicts: none in a gamepad's defaults");
    check(input_binding_conflict_with(&pad, InputAction::hotkey_remap) == InputAction::count,
          "conflicts: REMAP on START beside START and PAUSE is fine");

    // The keyboard's undos share their action's key: they take Shift. PAUSE on START's too.
    InputSource f2 = keys.sources[static_cast<uint32_t>(InputAction::hotkey_save_state)][0];
    InputSource enter = keys.sources[static_cast<uint32_t>(InputAction::hotkey_pause)][0];
    check(input_binding_takes_modifier(&keys, InputAction::hotkey_undo_save_state, f2) &&
              !input_binding_takes_modifier(&keys, InputAction::hotkey_save_state, f2) &&
              input_binding_takes_modifier(&keys, InputAction::hotkey_pause, enter),
          "the modifier: Shift + F2 is the undo, Shift + Enter PAUSE");
    check(!input_binding_takes_modifier(&keys, InputAction::hotkey_game_focus, enter), "the modifier: never GAME FOCUS's");
    // Two hotkeys on one button.
    InputBindingSet two = pad;
    input_bind(&two, InputAction::hotkey_save_state, button(InputButton::start));
    uint32_t count = input_binding_conflicts(&two, found, 16);
    check(count == 1 && found[0].first == InputAction::hotkey_save_state && found[0].second == InputAction::hotkey_pause,
          "conflicts: two hotkeys on START");
    check(input_source_equal(found[0].source, button(InputButton::start)), "conflicts: ...on that control");
    check(input_binding_conflict_with(&two, InputAction::hotkey_save_state) == InputAction::hotkey_pause,
          "conflicts: found from either side");

    // HOTKEY ENABLE on REMAP's button.
    InputBindingSet modifier = pad;
    modifier.sources[static_cast<uint32_t>(InputAction::hotkey_enable)][0] = button(InputButton::start);
    check(input_binding_conflict_with(&modifier, InputAction::hotkey_remap) == InputAction::hotkey_enable,
          "conflicts: REMAP on HOTKEY ENABLE's button");

    // ACCEPT and BACK on one button.
    InputBindingSet ui = pad;
    input_bind(&ui, InputAction::ui_back, button(InputButton::south));
    check(input_binding_conflict_with(&ui, InputAction::ui_accept) == InputAction::ui_back, "conflicts: two interface actions");

    // Not conflicts: a combo (two RetroPad buttons), a hotkey on a RetroPad button.
    InputBindingSet combo = pad;
    input_bind(&combo, InputAction::pad_a, button(InputButton::south));
    input_bind(&combo, InputAction::hotkey_save_state, button(InputButton::left_stick));   // also RetroPad L3
    check(input_binding_conflicts(&combo, found, 16) == 0, "conflicts: combos and hotkeys on game buttons are fine");

    // More than `max`: counted, only `max` written.
    InputBindingSet many = pad;
    input_bind(&many, InputAction::hotkey_save_state, button(InputButton::start));
    input_bind(&many, InputAction::hotkey_load_state, button(InputButton::start));
    check(input_binding_conflicts(&many, found, 1) == 3, "conflicts: all counted beyond max");
}

// input_keyboard_pad_buttons: the default keys as RetroPad bits (piccoletto's
// keyboard), a rebound key followed, keys past the array ignored.
static void test_keyboard_pad_buttons()
{
    InputBindingSet keys;
    input_default_keyboard_bindings(&keys);
    bool down[INPUT_KEY_COUNT] = {};
    check(input_keyboard_pad_buttons(&keys, down, INPUT_KEY_COUNT) == 0, "keyboard pad: nothing down");
    down[KEY_X] = true;   // X = A
    down[40] = true;      // Enter = START
    down[229] = true;     // Right Shift = SELECT
    uint16_t expected = static_cast<uint16_t>(pad_bit(InputAction::pad_a) | pad_bit(InputAction::pad_start) |
                                              pad_bit(InputAction::pad_select));
    check(input_keyboard_pad_buttons(&keys, down, INPUT_KEY_COUNT) == expected, "keyboard pad: X Enter RShift = A START SELECT");
    check(input_keyboard_pad_buttons(&keys, down, 300) ==
              static_cast<uint16_t>(pad_bit(InputAction::pad_start) | pad_bit(InputAction::pad_select)),
          "keyboard pad: a key past key_count is not read");

    down[KEY_X] = false;
    down[40] = false;
    down[229] = false;
    input_unbind_all(&keys, InputAction::pad_b);
    InputSource j = {};
    j.type = InputSourceType::key;
    j.code = input_key_character('j');
    input_bind(&keys, InputAction::pad_b, j);
    down[KEY_Z] = true;   // Z: B no more
    check(input_keyboard_pad_buttons(&keys, down, INPUT_KEY_COUNT) == 0, "keyboard pad: unbound Z does nothing");
    down[j.code] = true;
    check(input_keyboard_pad_buttons(&keys, down, INPUT_KEY_COUNT) == pad_bit(InputAction::pad_b), "keyboard pad: rebound J = B");
}

// input_sdl_rumble_due: a change is sent at once; a level held past SDL's
// duration is sent again before it runs out (bug rumble-5s: it went quiet
// after 5 s); off is not sent again.
static void test_rumble_resend()
{
    InputSdlGamepad gamepad = {};
    check(!input_sdl_rumble_due(&gamepad, 0, 0, 1000), "rumble: off stays off, nothing sent");
    check(input_sdl_rumble_due(&gamepad, 0x8000, 0, 1000), "rumble: a new level is sent");
    gamepad.rumble[0] = 0x8000;
    gamepad.rumble_sent_ms = 1000;
    check(!input_sdl_rumble_due(&gamepad, 0x8000, 0, 2000), "rumble: the same level a second later: not again");
    check(input_sdl_rumble_due(&gamepad, 0x8000, 0, 1000 + INPUT_RUMBLE_RESEND_MS), "rumble: the same level held: sent again");
    check(INPUT_RUMBLE_RESEND_MS < INPUT_RUMBLE_DURATION_MS, "rumble: sent again before SDL's duration ends");
    gamepad.rumble[0] = 0;
    gamepad.rumble_sent_ms = 1000;
    check(!input_sdl_rumble_due(&gamepad, 0, 0, 60000), "rumble: off is not sent again");
}

// A combo bound to the button that closed the menu (held as the GAME layer
// is entered) waits until it is let go, like the button's own RetroPad
// button (bug combo-layer, input A2: it fired on the first game frame).
static void test_combo_held_at_layer_switch()
{
    InputSystem* system = new InputSystem{};
    system->settings.keyboard_shares_port1 = false;
    uint32_t pad = input_devices_add(&system->devices, InputDeviceKind::gamepad, "pad-guid", "Pad");
    InputBindingSet pad_set = {};
    gamepad_bindings(&pad_set);
    input_bind(&pad_set, InputAction::ui_accept, button(InputButton::south));
    input_add_controller(system, pad, "Pad", &pad_set);
    input_join(system, 0);
    system->core_name = "fbneo";
    InputFrame out = {};
    std::string id = input_combo_add(system, "fbneo", "", static_cast<uint16_t>(PAD_BIT_A))->id;
    InputCoreProfile* core = input_core_profile_for(system, "fbneo", "", 1, "pad-guid");
    InputComboBinding binding = {};
    binding.combo = id;
    binding.sources[0] = button(InputButton::south);
    core->combos.push_back(binding);

    system->settings.ui_active = true;
    frame(system, 0, &out);
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::south), true);   // ACCEPT
    frame(system, 16, &out);
    system->settings.ui_active = false;   // the menu closed, south still held
    frame(system, 32, &out);
    check(out.pad_buttons[0] == 0, "combo: held as the game layer is entered: nothing");
    frame(system, 48, &out);
    check(out.pad_buttons[0] == 0, "combo: still held: still nothing");
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::south), false);
    frame(system, 64, &out);
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::south), true);
    frame(system, 80, &out);
    check(out.pad_buttons[0] == (PAD_BIT_B | PAD_BIT_A), "combo: pressed again: its button and the combo's");
    delete system;
}

// A macro playing as its core closes doesn't go on in the next core's macro
// of the same id (bug macro-shared, input A5: "m1" is in every core).
static void test_macro_not_shared_across_cores()
{
    InputSystem* system = new InputSystem{};
    system->settings.keyboard_shares_port1 = false;
    uint32_t pad = input_devices_add(&system->devices, InputDeviceKind::gamepad, "pad-guid", "Pad");
    InputBindingSet pad_set = {};
    gamepad_bindings(&pad_set);
    input_add_controller(system, pad, "Pad", &pad_set);
    input_join(system, 0);
    InputFrame out = {};
    constexpr uint32_t DOWN = 1u << 5, RIGHT = 1u << 7;
    const char* cores[2] = {"fbneo", "mame"};
    const uint16_t buttons[2] = {static_cast<uint16_t>(DOWN), static_cast<uint16_t>(RIGHT)};
    for (int c = 0; c < 2; c++)
    {
        InputMacro* macro = input_macro_add(system, cores[c], "");
        InputMacroStep step = {buttons[c], 10};
        macro->steps.push_back(step);
        InputCoreProfile* core = input_core_profile_for(system, cores[c], "", 1, "pad-guid");
        InputComboBinding binding = {};
        binding.combo = macro->id;
        binding.sources[0] = button(InputButton::north);
        core->combos.push_back(binding);
    }

    system->core_name = "fbneo";
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::north), true);
    frame(system, 0, &out);
    input_devices_set_code(&system->devices, pad, static_cast<uint32_t>(InputButton::north), false);
    frame(system, 16, &out);
    check(out.pad_buttons[0] == DOWN, "macro: fbneo's m1 playing");
    system->core_name = "mame";   // the game closed mid-macro, another core started
    frame(system, 32, &out);
    check(out.pad_buttons[0] == 0, "macro: mame's m1 doesn't go on from fbneo's");
    delete system;
}

int main()
{
    test_sources();
    test_key_characters();
    test_keyboard_join_and_play();
    test_keyboard_hotkeys_free();
    test_keyboard_game_focus();
    test_keyboard_reset_key();
    test_split_keyboard();
    test_shared_port_and_reconnects();
    test_gamepad_hotkeys();
    test_held_into_hotkeys();
    test_combo_and_stick();
    test_suspended_one();
    test_only_port();
    test_only_port_away();
    test_shared_ports();
    test_gui();
    test_touch_pad_joins();
    test_fake_gamepad();
    test_hold();
    test_menus_and_defaults();
    test_retropad_interface();
    test_config();
    test_config_old_quick_menu();
    test_capture_and_remove();
    test_core_profiles();
    test_core_profiles_move();
    test_combos_and_game_remaps();
    test_macros();
    test_turbo();
    test_cursor();
    test_layouts();
    test_pad_positions();
    test_conflicts();
    test_keyboard_pad_buttons();
    test_rumble_resend();
    test_combo_held_at_layer_switch();
    test_macro_not_shared_across_cores();
    return test_result("input");
}
