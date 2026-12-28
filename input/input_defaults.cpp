// The input router's default bindings: a keyboard's, a gamepad's, a mouse's
// (part of input_bindings.h; the rest of the router: input_bindings.cpp).

#include "input_bindings.h"

// ---------------------------------------------------------------------------
// A keyboard
// ---------------------------------------------------------------------------

static InputSource key(uint16_t code)
{
    InputSource source = {};
    source.type = InputSourceType::key;
    source.code = code;
    return source;
}

// A character key (by the character it types, input_devices.h).
static InputSource char_key(char character)
{
    return key(input_key_character(static_cast<unsigned char>(character)));
}

// HID usage ids of the keys with no character, for the defaults.
constexpr uint16_t HID_RETURN = 40, HID_ESCAPE = 41, HID_BACKSPACE = 42, HID_TAB = 43, HID_SPACE = 44;
constexpr uint16_t HID_F1 = 58, HID_F2 = 59, HID_F3 = 60, HID_F4 = 61, HID_F5 = 62, HID_F6 = 63, HID_F7 = 64;
constexpr uint16_t HID_F8 = 65, HID_F9 = 66, HID_F10 = 67, HID_F11 = 68, HID_F12 = 69;
constexpr uint16_t HID_SCROLL_LOCK = 71, HID_PAGE_UP = 75, HID_PAGE_DOWN = 78;
constexpr uint16_t HID_RIGHT = 79, HID_LEFT = 80, HID_DOWN = 81, HID_UP = 82;
constexpr uint16_t HID_KEYPAD_MINUS = 86, HID_KEYPAD_PLUS = 87;
constexpr uint16_t HID_RIGHT_SHIFT = 229;
constexpr uint16_t HID_LEFT_SHIFT = 225;

void input_default_keyboard_bindings(InputBindingSet* set)
{
    *set = InputBindingSet{};
    input_bind(set, InputAction::pad_up, key(HID_UP));
    input_bind(set, InputAction::pad_down, key(HID_DOWN));
    input_bind(set, InputAction::pad_left, key(HID_LEFT));
    input_bind(set, InputAction::pad_right, key(HID_RIGHT));
    input_bind(set, InputAction::pad_a, char_key('x'));
    input_bind(set, InputAction::pad_b, char_key('z'));
    input_bind(set, InputAction::pad_x, char_key('s'));
    input_bind(set, InputAction::pad_y, char_key('a'));
    input_bind(set, InputAction::pad_l, char_key('q'));
    input_bind(set, InputAction::pad_r, char_key('w'));
    input_bind(set, InputAction::pad_l2, char_key('e'));
    input_bind(set, InputAction::pad_r2, char_key('r'));
    input_bind(set, InputAction::pad_start, key(HID_RETURN));
    input_bind(set, InputAction::pad_select, key(HID_RIGHT_SHIFT));
    input_bind(set, InputAction::gun_start, key(HID_RETURN));
    input_bind(set, InputAction::gun_select, key(HID_RIGHT_SHIFT));

    input_bind(set, InputAction::ui_up, key(HID_UP));
    input_bind(set, InputAction::ui_down, key(HID_DOWN));
    input_bind(set, InputAction::ui_left, key(HID_LEFT));
    input_bind(set, InputAction::ui_right, key(HID_RIGHT));
    input_bind(set, InputAction::ui_accept, key(HID_RETURN));
    input_bind(set, InputAction::ui_back, key(HID_ESCAPE));   // Backspace is kept for rewind
    input_bind(set, InputAction::ui_page_left, key(HID_PAGE_UP));
    input_bind(set, InputAction::ui_page_right, key(HID_PAGE_DOWN));
    input_bind(set, InputAction::ui_alternate, key(HID_SPACE));   // Andrés, 2026-12-25 (F10 before); in the game, FAST FORWARD
    input_bind(set, InputAction::ui_reset, key(HID_TAB));   // Andrés, 2026-12-04

    // The modifier: Left Shift ("shift" to the HOTKEY layer; Right Shift is
    // SELECT). In the game only PAUSE (its key is START) and the undos need it; the others
    // fire by themselves.
    input_bind(set, InputAction::hotkey_enable, key(HID_LEFT_SHIFT));
    // One key for each action (Andrés, 2026-12-25). MENU, the one menu key: Escape.
    input_bind(set, InputAction::hotkey_menu, key(HID_ESCAPE));
    input_bind(set, InputAction::hotkey_save_state, key(HID_F2));
    input_bind(set, InputAction::hotkey_load_state, key(HID_F4));
    input_bind(set, InputAction::hotkey_undo_save_state, key(HID_F2));   // with Shift (Andrés, 2026-12-25)
    input_bind(set, InputAction::hotkey_undo_load_state, key(HID_F4));
    input_bind(set, InputAction::hotkey_fast_forward, key(HID_SPACE));
    input_bind(set, InputAction::hotkey_grab_mouse, key(HID_F6));
    input_bind(set, InputAction::hotkey_game_focus, key(HID_SCROLL_LOCK));   // as in RetroArch
    input_bind(set, InputAction::hotkey_fullscreen, key(HID_F11));
    input_bind(set, InputAction::hotkey_help, key(HID_F1));   // Andrés, 2026-12-28
    input_bind(set, InputAction::hotkey_slots, key(HID_F3));
    // The function keys (Andrés, 2026-12-25): F2 and F4 around F3, the slots, F5 PORT MANAGER, F6 the mouse
    // (2026-12-28), F7 SCREEN MANAGER, F8 SCREENSHOT, F9 the DVR, F10 STATISTICS and F12 SHOW PLAYERS. REMAP is the
    // gamepads' only.
    input_bind(set, InputAction::hotkey_ports, key(HID_F5));
    input_bind(set, InputAction::hotkey_dvr, key(HID_F9));
    input_bind(set, InputAction::hotkey_statistics, key(HID_F10));
    input_bind(set, InputAction::hotkey_session, key(HID_F12));
    input_bind(set, InputAction::hotkey_pause, key(HID_RETURN));   // Shift + Enter (Enter alone is START)
    // REWIND (held): Backspace.
    input_bind(set, InputAction::hotkey_rewind, key(HID_BACKSPACE));
    input_bind(set, InputAction::hotkey_screenshot, key(HID_F8));   // RetroArch's key for it
    // The interface's size a step down / up (Andrés, 2026-12-21): [ and ].
    input_bind(set, InputAction::hotkey_zoom_out, char_key('['));
    input_bind(set, InputAction::hotkey_zoom_in, char_key(']'));
    // SCREEN MANAGER: F7, usually the switch-screens Fn key on Windows laptops
    // (Andrés, 2026-12-13). QUICK SWITCH: Page Up / Page Down (Andrés,
    // 2026-12-13); in the INTERFACE layer they stay the pages' keys.
    input_bind(set, InputAction::hotkey_screen_manager, key(HID_F7));
    input_bind(set, InputAction::hotkey_quick_switch_previous, key(HID_PAGE_UP));
    input_bind(set, InputAction::hotkey_quick_switch_next, key(HID_PAGE_DOWN));
    // VOLUME: the keypad's + and - (Andrés, 2026-12-25).
    input_bind(set, InputAction::hotkey_volume_up, key(HID_KEYPAD_PLUS));
    input_bind(set, InputAction::hotkey_volume_down, key(HID_KEYPAD_MINUS));
}

// ---------------------------------------------------------------------------
// A gamepad
// ---------------------------------------------------------------------------

static InputSource pad_button(InputButton b)
{
    InputSource source = {};
    source.type = InputSourceType::button;
    source.code = static_cast<uint16_t>(b);
    return source;
}

static InputSource pad_axis(InputAxis a, bool plus)
{
    InputSource source = {};
    source.type = plus ? InputSourceType::axis_plus : InputSourceType::axis_minus;
    source.code = static_cast<uint16_t>(a);
    return source;
}

void input_default_gamepad_bindings(InputBindingSet* set)
{
    *set = InputBindingSet{};
    input_bind(set, InputAction::pad_up, pad_button(InputButton::dpad_up));
    input_bind(set, InputAction::pad_down, pad_button(InputButton::dpad_down));
    input_bind(set, InputAction::pad_left, pad_button(InputButton::dpad_left));
    input_bind(set, InputAction::pad_right, pad_button(InputButton::dpad_right));
    input_bind(set, InputAction::pad_b, pad_button(InputButton::south));
    input_bind(set, InputAction::pad_a, pad_button(InputButton::east));
    input_bind(set, InputAction::pad_y, pad_button(InputButton::west));
    input_bind(set, InputAction::pad_x, pad_button(InputButton::north));
    input_bind(set, InputAction::pad_l, pad_button(InputButton::left_shoulder));
    input_bind(set, InputAction::pad_r, pad_button(InputButton::right_shoulder));
    input_bind(set, InputAction::pad_l2, pad_axis(InputAxis::left_trigger, true));
    input_bind(set, InputAction::pad_r2, pad_axis(InputAxis::right_trigger, true));
    input_bind(set, InputAction::pad_l3, pad_button(InputButton::left_stick));
    input_bind(set, InputAction::pad_r3, pad_button(InputButton::right_stick));
    input_bind(set, InputAction::pad_start, pad_button(InputButton::start));
    input_bind(set, InputAction::pad_select, pad_button(InputButton::back));
    input_bind(set, InputAction::pad_left_x_plus, pad_axis(InputAxis::left_x, true));
    input_bind(set, InputAction::pad_left_x_minus, pad_axis(InputAxis::left_x, false));
    input_bind(set, InputAction::pad_left_y_plus, pad_axis(InputAxis::left_y, true));
    input_bind(set, InputAction::pad_left_y_minus, pad_axis(InputAxis::left_y, false));
    input_bind(set, InputAction::pad_right_x_plus, pad_axis(InputAxis::right_x, true));
    input_bind(set, InputAction::pad_right_x_minus, pad_axis(InputAxis::right_x, false));
    input_bind(set, InputAction::pad_right_y_plus, pad_axis(InputAxis::right_y, true));
    input_bind(set, InputAction::pad_right_y_minus, pad_axis(InputAxis::right_y, false));

    // The interface moves with the D-pad only (the stick is added by hand: +).
    input_bind(set, InputAction::ui_up, pad_button(InputButton::dpad_up));
    input_bind(set, InputAction::ui_down, pad_button(InputButton::dpad_down));
    input_bind(set, InputAction::ui_left, pad_button(InputButton::dpad_left));
    input_bind(set, InputAction::ui_right, pad_button(InputButton::dpad_right));
    // The bottom button accepts, the right one goes back (the frontend may
    // swap them: REVERSE ACCEPT / BACK).
    input_bind(set, InputAction::ui_accept, pad_button(InputButton::south));
    input_bind(set, InputAction::ui_back, pad_button(InputButton::east));
    input_bind(set, InputAction::ui_page_left, pad_button(InputButton::left_shoulder));
    input_bind(set, InputAction::ui_page_right, pad_button(InputButton::right_shoulder));
    // ALTERNATE: the west face button (RetroPad Y) in the interface (on the
    // desktop it opens the menu bar), and HOTKEY ENABLE + the same button in a
    // game for the menu (MAP CONTROLLER sets both). RESET: the north one.
    input_bind(set, InputAction::ui_alternate, pad_button(InputButton::west));
    input_bind(set, InputAction::ui_reset, pad_button(InputButton::north));

    input_bind(set, InputAction::hotkey_enable, pad_button(InputButton::back));
    // MENU, the one menu key: HOTKEY ENABLE + the west button (ALTERNATE's,
    // which MAP CONTROLLER sets). + START is PAUSE (Andrés, 2026-12-28).
    input_bind(set, InputAction::hotkey_menu, pad_button(InputButton::west));
    input_bind(set, InputAction::hotkey_pause, pad_button(InputButton::start));
    // REMAP: held on a controller whose remap for the core isn't decided
    // (piccolo's card). START, as the old HOLD START TO REMAP.
    input_bind(set, InputAction::hotkey_remap, pad_button(InputButton::start));
    input_bind(set, InputAction::hotkey_save_state, pad_button(InputButton::right_shoulder));
    input_bind(set, InputAction::hotkey_load_state, pad_button(InputButton::left_shoulder));
    input_bind(set, InputAction::hotkey_slot_previous, pad_button(InputButton::dpad_left));
    input_bind(set, InputAction::hotkey_slot_next, pad_button(InputButton::dpad_right));
    // The left stick is the tape: right FAST FORWARD, left REWIND, down SLOW MOTION (Andrés, 2026-12-28).
    input_bind(set, InputAction::hotkey_fast_forward, pad_axis(InputAxis::left_x, true));
    input_bind(set, InputAction::hotkey_rewind, pad_axis(InputAxis::left_x, false));
    input_bind(set, InputAction::hotkey_slow_motion, pad_axis(InputAxis::left_y, true));
    input_bind(set, InputAction::hotkey_ports, pad_button(InputButton::north));
    // The cursor (a core's mouse / pointer / lightgun) on the right stick, R2 its click / trigger, L2 the other.
    input_bind(set, InputAction::cursor_right, pad_axis(InputAxis::right_x, true));
    input_bind(set, InputAction::cursor_left, pad_axis(InputAxis::right_x, false));
    input_bind(set, InputAction::cursor_down, pad_axis(InputAxis::right_y, true));
    input_bind(set, InputAction::cursor_up, pad_axis(InputAxis::right_y, false));
    input_bind(set, InputAction::mouse_left, pad_axis(InputAxis::right_trigger, true));
    input_bind(set, InputAction::mouse_right, pad_axis(InputAxis::left_trigger, true));
    input_bind(set, InputAction::gun_reload, pad_axis(InputAxis::left_trigger, true));
    input_bind(set, InputAction::gun_aux_a, pad_button(InputButton::south));
    input_bind(set, InputAction::gun_aux_b, pad_button(InputButton::east));
    input_bind(set, InputAction::gun_aux_c, pad_button(InputButton::west));
    input_bind(set, InputAction::gun_start, pad_button(InputButton::start));
    input_bind(set, InputAction::gun_select, pad_button(InputButton::back));
}

// ---------------------------------------------------------------------------
// A mouse
// ---------------------------------------------------------------------------

static InputSource mouse_button(InputMouseButton b)
{
    InputSource source = {};
    source.type = InputSourceType::mouse;
    source.code = static_cast<uint16_t>(b);
    return source;
}

void input_default_mouse_bindings(InputBindingSet* set)
{
    *set = InputBindingSet{};
    input_bind(set, InputAction::mouse_left, mouse_button(InputMouseButton::left));
    input_bind(set, InputAction::mouse_right, mouse_button(InputMouseButton::right));
    input_bind(set, InputAction::mouse_middle, mouse_button(InputMouseButton::middle));
    input_bind(set, InputAction::mouse_wheel_up, mouse_button(InputMouseButton::wheel_up));
    input_bind(set, InputAction::mouse_wheel_down, mouse_button(InputMouseButton::wheel_down));
    input_bind(set, InputAction::gun_reload, mouse_button(InputMouseButton::right));
    input_bind(set, InputAction::gun_aux_a, mouse_button(InputMouseButton::middle));
    input_bind(set, InputAction::gun_aux_b, mouse_button(InputMouseButton::x1));
    input_bind(set, InputAction::gun_aux_c, mouse_button(InputMouseButton::x2));
}

// ---------------------------------------------------------------------------
// By device
// ---------------------------------------------------------------------------

void input_default_bindings(InputDeviceKind kind, InputBindingSet* set)
{
    if (kind == InputDeviceKind::keyboard)
    {
        input_default_keyboard_bindings(set);
    }
    else if (kind == InputDeviceKind::mouse)
    {
        input_default_mouse_bindings(set);
    }
    else
    {
        input_default_gamepad_bindings(set);
    }
}

void input_default_bindings_for(const InputDevice* device, InputBindingSet* set)
{
    input_default_bindings(device->kind, set);
    if (device->kind != InputDeviceKind::gamepad || device->has_dpad)
    {
        return;
    }
    // Its d-pad comes as the left stick: the RetroPad's and the interface's
    // directions there.
    static const InputAction DIRECTIONS[8] = {
        InputAction::pad_up, InputAction::pad_down, InputAction::pad_left, InputAction::pad_right,
        InputAction::ui_up,  InputAction::ui_down,  InputAction::ui_left,  InputAction::ui_right,
    };
    for (uint32_t d = 0; d < 8; d++)
    {
        input_unbind_all(set, DIRECTIONS[d]);
        uint32_t way = d % 4;   // up, down, left, right
        input_bind(set, DIRECTIONS[d], pad_axis(way < 2 ? InputAxis::left_y : InputAxis::left_x, way == 1 || way == 3));
    }
}
