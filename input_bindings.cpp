#include "input_bindings.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

// A digital action counts as pressed past this (keys and buttons are 0 or 1).
constexpr float PRESSED_THRESHOLD = 0.5f;
// HOLD: how long the modifier must be held before the HOTKEY layer is on
// (unless a hotkey is pressed with it).
constexpr uint64_t HOTKEY_BLOCK_DELAY_MS = 80;
// ONE HOTKEY / STAYS ON: two presses of the modifier this close turn it on;
// ONE HOTKEY turns itself off after this long without a hotkey.
constexpr uint64_t DOUBLE_TAP_MS = 300;
constexpr uint64_t ARMED_TIMEOUT_MS = 3000;

static const char* const ACTION_NAMES[INPUT_ACTION_COUNT] = {
    "pad.b", "pad.y", "pad.select", "pad.start", "pad.up", "pad.down", "pad.left", "pad.right",
    "pad.a", "pad.x", "pad.l", "pad.r", "pad.l2", "pad.r2", "pad.l3", "pad.r3",
    "pad.left_x+", "pad.left_x-", "pad.left_y+", "pad.left_y-",
    "pad.right_x+", "pad.right_x-", "pad.right_y+", "pad.right_y-", "pad.turbo",
    "cursor.right", "cursor.left", "cursor.down", "cursor.up", "mouse.left", "mouse.right", "mouse.middle",
    "mouse.wheel_up", "mouse.wheel_down", "gun.reload", "gun.aux_a", "gun.aux_b", "gun.aux_c", "gun.start", "gun.select",
    "ui.up", "ui.down", "ui.left", "ui.right", "ui.accept", "ui.back", "ui.page_left", "ui.page_right", "ui.open_menu",
    "hotkey.enable", "hotkey.menu", "hotkey.quick_menu", "hotkey.save_state", "hotkey.load_state",
    "hotkey.fast_forward", "hotkey.grab_mouse", "hotkey.ports", "hotkey.pause", "hotkey.dvr",
    "hotkey.remap", "hotkey.screenshot", "hotkey.reset", "hotkey.undo_save_state", "hotkey.undo_load_state",
};

static uint32_t input_action_index(InputAction action)
{
    return static_cast<uint32_t>(action);
}

const char* input_hotkey_mode_name(InputHotkeyMode mode)
{
    switch (mode)
    {
    case InputHotkeyMode::one_hotkey: return "one_hotkey";
    case InputHotkeyMode::stays_on:   return "stays_on";
    case InputHotkeyMode::hold:       break;
    }
    return "hold";
}

bool input_hotkey_mode_parse(const char* name, InputHotkeyMode* mode)
{
    static const InputHotkeyMode MODES[] = {InputHotkeyMode::hold, InputHotkeyMode::one_hotkey, InputHotkeyMode::stays_on};
    for (int m = 0; m < 3; m++)
    {
        if (std::strcmp(input_hotkey_mode_name(MODES[m]), name) == 0)
        {
            *mode = MODES[m];
            return true;
        }
    }
    return false;
}

const char* input_action_name(InputAction action)
{
    uint32_t index = input_action_index(action);
    return index < INPUT_ACTION_COUNT ? ACTION_NAMES[index] : "";
}

bool input_action_parse(const char* name, InputAction* action)
{
    for (uint32_t i = 0; i < INPUT_ACTION_COUNT; i++)
    {
        if (std::strcmp(ACTION_NAMES[i], name) == 0)
        {
            *action = static_cast<InputAction>(i);
            return true;
        }
    }
    return false;
}

bool input_action_is_pad(InputAction action)
{
    return input_action_index(action) <= input_action_index(InputAction::gun_select);   // (the port's: RetroPad, turbo, cursor, lightgun)
}

bool input_action_is_hotkey(InputAction action)
{
    return input_action_index(action) >= input_action_index(InputAction::hotkey_enable) && input_action_index(action) < INPUT_ACTION_COUNT;
}

bool input_action_is_fired_hotkey(InputAction action)
{
    return input_action_is_hotkey(action) && action != InputAction::hotkey_enable && action != InputAction::hotkey_remap;
}

static bool is_interface(InputAction action)
{
    return input_action_index(action) >= input_action_index(InputAction::ui_up) && input_action_index(action) <= input_action_index(InputAction::ui_open_menu);
}

// Would `a` and `b` fire together if bound to one control? (input_binding_conflicts)
static bool fire_together(InputAction a, InputAction b)
{
    if (input_action_is_fired_hotkey(a) && input_action_is_fired_hotkey(b))
    {
        return true;
    }
    if (a == InputAction::hotkey_enable || b == InputAction::hotkey_enable)
    {
        InputAction other = a == InputAction::hotkey_enable ? b : a;
        return input_action_is_hotkey(other) && other != InputAction::hotkey_enable;
    }
    return is_interface(a) && is_interface(b);
}

// The control `a` and `b` share, if they may not share one.
static bool conflict_between(const InputBindingSet* set, InputAction a, InputAction b, InputSource* shared)
{
    if (a == b || !fire_together(a, b))
    {
        return false;
    }
    const InputSource* sources_a = set->sources[input_action_index(a)];
    const InputSource* sources_b = set->sources[input_action_index(b)];
    for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
    {
        if (sources_a[s].type == InputSourceType::none)
        {
            continue;
        }
        for (uint32_t t = 0; t < INPUT_SOURCES_PER_ACTION; t++)
        {
            if (sources_b[t].type != InputSourceType::none && input_source_equal(sources_a[s], sources_b[t]))
            {
                *shared = sources_a[s];
                return true;
            }
        }
    }
    return false;
}

uint32_t input_binding_conflicts(const InputBindingSet* set, InputConflict* out, uint32_t max)
{
    uint32_t found = 0;
    for (uint32_t a = input_action_index(InputAction::ui_up); a < INPUT_ACTION_COUNT; a++)
    {
        for (uint32_t b = a + 1; b < INPUT_ACTION_COUNT; b++)
        {
            InputSource shared = {};
            if (!conflict_between(set, static_cast<InputAction>(a), static_cast<InputAction>(b), &shared))
            {
                continue;
            }
            if (found < max)
            {
                out[found].first = static_cast<InputAction>(a);
                out[found].second = static_cast<InputAction>(b);
                out[found].source = shared;
            }
            found++;
        }
    }
    return found;
}

InputAction input_binding_conflict_with(const InputBindingSet* set, InputAction action)
{
    for (uint32_t b = input_action_index(InputAction::ui_up); b < INPUT_ACTION_COUNT; b++)
    {
        InputSource shared = {};
        if (conflict_between(set, action, static_cast<InputAction>(b), &shared))
        {
            return static_cast<InputAction>(b);
        }
    }
    return InputAction::count;
}

// ---------------------------------------------------------------------------
// Binding sets
// ---------------------------------------------------------------------------

bool input_bind(InputBindingSet* set, InputAction action, InputSource source)
{
    uint32_t index = input_action_index(action);
    if (index >= INPUT_ACTION_COUNT || source.type == InputSourceType::none)
    {
        return false;
    }
    InputSource* slots = set->sources[index];
    for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
    {
        if (input_source_equal(slots[s], source))
        {
            return true;
        }
    }
    for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
    {
        if (slots[s].type == InputSourceType::none)
        {
            slots[s] = source;
            return true;
        }
    }
    return false;
}

void input_unbind_all(InputBindingSet* set, InputAction action)
{
    uint32_t index = input_action_index(action);
    if (index >= INPUT_ACTION_COUNT)
    {
        return;
    }
    for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
    {
        set->sources[index][s] = InputSource{};
    }
}

// The sources in order, none after the last.
static void pack_sources(InputSource* sources)
{
    uint32_t kept = 0;
    for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
    {
        if (sources[s].type != InputSourceType::none)
        {
            sources[kept++] = sources[s];
        }
    }
    for (uint32_t s = kept; s < INPUT_SOURCES_PER_ACTION; s++)
    {
        sources[s] = InputSource{};
    }
}

uint32_t input_sources_count(const InputSource* sources)
{
    uint32_t count = 0;
    for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
    {
        count += sources[s].type != InputSourceType::none ? 1u : 0u;
    }
    return count;
}

void input_sources_remove(InputSource* sources, uint32_t row)
{
    pack_sources(sources);
    if (row < INPUT_SOURCES_PER_ACTION)
    {
        sources[row] = InputSource{};
    }
    pack_sources(sources);
}

void input_sources_set(InputSource* sources, uint32_t row, InputSource source)
{
    pack_sources(sources);
    if (source.type == InputSourceType::none)
    {
        input_sources_remove(sources, row);
        return;
    }
    // The same control elsewhere moves to this row.
    for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
    {
        if (s != row && sources[s].type != InputSourceType::none && input_source_equal(sources[s], source))
        {
            sources[s] = InputSource{};
            if (s < row)
            {
                row--;
            }
        }
    }
    pack_sources(sources);
    uint32_t count = input_sources_count(sources);
    if (row > count)
    {
        row = count;
    }
    if (row < INPUT_SOURCES_PER_ACTION)
    {
        sources[row] = source;
    }
}

bool input_is_bound(const InputBindingSet* set, InputAction action, InputSource source)
{
    uint32_t index = input_action_index(action);
    if (index >= INPUT_ACTION_COUNT)
    {
        return false;
    }
    for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
    {
        if (set->sources[index][s].type != InputSourceType::none && input_source_equal(set->sources[index][s], source))
        {
            return true;
        }
    }
    return false;
}

static InputSource key(uint16_t code)
{
    InputSource source = {};
    source.type = InputSourceType::key;
    source.code = code;
    return source;
}

// HID usage ids for the defaults.
constexpr uint16_t HID_A = 4, HID_E = 8, HID_Q = 20, HID_R = 21, HID_S = 22, HID_W = 26, HID_X = 27, HID_Z = 29;
constexpr uint16_t HID_RETURN = 40, HID_ESCAPE = 41, HID_BACKSPACE = 42, HID_SPACE = 44;
constexpr uint16_t HID_F1 = 58, HID_F2 = 59, HID_F3 = 60, HID_F4 = 61, HID_F8 = 65, HID_F10 = 67, HID_F11 = 68;
constexpr uint16_t HID_PAGE_UP = 75, HID_PAGE_DOWN = 78;
constexpr uint16_t HID_RIGHT = 79, HID_LEFT = 80, HID_DOWN = 81, HID_UP = 82;
constexpr uint16_t HID_RIGHT_SHIFT = 229;
constexpr uint16_t HID_LEFT_SHIFT = 225;

void input_default_keyboard_bindings(InputBindingSet* set)
{
    *set = InputBindingSet{};
    input_bind(set, InputAction::pad_up, key(HID_UP));
    input_bind(set, InputAction::pad_down, key(HID_DOWN));
    input_bind(set, InputAction::pad_left, key(HID_LEFT));
    input_bind(set, InputAction::pad_right, key(HID_RIGHT));
    input_bind(set, InputAction::pad_a, key(HID_X));
    input_bind(set, InputAction::pad_b, key(HID_Z));
    input_bind(set, InputAction::pad_x, key(HID_S));
    input_bind(set, InputAction::pad_y, key(HID_A));
    input_bind(set, InputAction::pad_l, key(HID_Q));
    input_bind(set, InputAction::pad_r, key(HID_W));
    input_bind(set, InputAction::pad_l2, key(HID_E));
    input_bind(set, InputAction::pad_r2, key(HID_R));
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
    input_bind(set, InputAction::ui_open_menu, key(HID_F10));   // the usual menu bar key (F1 is the quick menu's)

    // The modifier: Left Shift ("shift" to the HOTKEY layer; Right Shift is SELECT).
    input_bind(set, InputAction::hotkey_enable, key(HID_LEFT_SHIFT));
    input_bind(set, InputAction::hotkey_menu, key(HID_ESCAPE));
    input_bind(set, InputAction::hotkey_quick_menu, key(HID_F1));
    input_bind(set, InputAction::hotkey_save_state, key(HID_F2));
    input_bind(set, InputAction::hotkey_load_state, key(HID_F4));
    input_bind(set, InputAction::hotkey_fast_forward, key(HID_SPACE));
    input_bind(set, InputAction::hotkey_grab_mouse, key(HID_F11));
    input_bind(set, InputAction::hotkey_ports, key(HID_F3));
    input_bind(set, InputAction::hotkey_pause, key(HID_RETURN));   // Shift + Enter (Enter alone is START)
    // The rewind DVR: Backspace (kept free for it, Andrés); gamepads get no
    // default button (decided 2026-11-21): bind one, or QUICK MENU > DVR.
    input_bind(set, InputAction::hotkey_dvr, key(HID_BACKSPACE));
    input_bind(set, InputAction::hotkey_screenshot, key(HID_F8));   // RetroArch's key for it
}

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
    // The main menu: the left face button (RetroPad Y) in the interface, and
    // HOTKEY ENABLE + the same button in a game (MAP CONTROLLER sets both).
    input_bind(set, InputAction::ui_open_menu, pad_button(InputButton::west));

    input_bind(set, InputAction::hotkey_enable, pad_button(InputButton::back));
    input_bind(set, InputAction::hotkey_quick_menu, pad_button(InputButton::start));
    input_bind(set, InputAction::hotkey_menu, pad_button(InputButton::west));
    // REMAP: held on a controller whose remap for the core isn't decided
    // (piccolo's card). START, as the old HOLD START TO REMAP.
    input_bind(set, InputAction::hotkey_remap, pad_button(InputButton::start));
    input_bind(set, InputAction::hotkey_save_state, pad_button(InputButton::right_shoulder));
    input_bind(set, InputAction::hotkey_load_state, pad_button(InputButton::left_shoulder));
    input_bind(set, InputAction::hotkey_fast_forward, pad_axis(InputAxis::right_trigger, true));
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
// Controllers and ports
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

const InputProfile* input_profile(const InputSystem* system, const std::string& id)
{
    for (size_t p = 0; p < system->profiles.size(); p++)
    {
        if (system->profiles[p].id == id)
        {
            return &system->profiles[p];
        }
    }
    return nullptr;
}

InputProfile* input_profile_for(InputSystem* system, const std::string& id)
{
    for (size_t p = 0; p < system->profiles.size(); p++)
    {
        if (system->profiles[p].id == id)
        {
            return &system->profiles[p];
        }
    }
    InputProfile profile = {};
    profile.id = id;
    system->profiles.push_back(profile);
    return &system->profiles.back();
}

static void add_from_profile(InputSystem* system, const InputDevice* device, const InputProfile* profile)
{
    InputBindingSet bindings = {};
    input_default_bindings_for(device, &bindings);
    std::string name = device->name;
    int32_t deadzone = -1;
    if (profile != nullptr)
    {
        for (size_t o = 0; o < profile->overrides.size(); o++)
        {
            const InputBindingOverride* change = &profile->overrides[o];
            input_unbind_all(&bindings, change->action);
            for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
            {
                input_bind(&bindings, change->action, change->sources[s]);
            }
        }
        name = profile->name.empty() ? name : profile->name;
        deadzone = profile->deadzone_percent;
    }
    uint32_t index = input_add_controller(system, device->id, name.c_str(), &bindings);
    if (profile != nullptr)
    {
        system->controllers[index].hotkey_mode = profile->hotkey_mode;
    }
    if (deadzone >= 0 && deadzone < 100)
    {
        system->controllers[index].deadzone = static_cast<float>(deadzone) / 100.0f;
    }
}

void input_add_controllers_for_device(InputSystem* system, uint32_t device_id)
{
    const InputDevice* device = input_devices_find_const(&system->devices, device_id);
    if (device == nullptr || input_first_controller(system, device_id) >= 0)
    {
        return;
    }
    if (device->kind == InputDeviceKind::gamepad)
    {
        const InputProfile* profile = input_profile(system, device->guid);
        InputDevice* writable = input_devices_find(&system->devices, device_id);
        if (profile != nullptr && writable != nullptr)
        {
            writable->ignore = profile->ignore;
        }
        add_from_profile(system, device, profile);
        return;
    }
    if (device->kind == InputDeviceKind::mouse)
    {
        add_from_profile(system, device, input_profile(system, "mouse"));   // (every mouse: one profile)
        return;
    }
    // The keyboard: "keyboard", then "keyboard.2", "keyboard.3"... while they exist.
    add_from_profile(system, device, input_profile(system, "keyboard"));
    for (uint32_t part = 2; part < 64; part++)
    {
        const InputProfile* profile = input_profile(system, "keyboard." + std::to_string(part));
        if (profile == nullptr)
        {
            break;
        }
        add_from_profile(system, device, profile);
    }
}

std::string input_controller_label(const InputSystem* system, uint32_t controller)
{
    if (controller >= system->controllers.size())
    {
        return "";
    }
    const std::string& name = system->controllers[controller].name;
    size_t space = name.find_last_of(' ');
    bool numbered = space != std::string::npos && space + 1 < name.size() &&
                    name.find_first_not_of("0123456789", space + 1) == std::string::npos;
    if (numbered)
    {
        return name;
    }
    uint32_t number = 1;
    for (uint32_t c = 0; c < controller; c++)
    {
        number += system->controllers[c].name == name ? 1u : 0u;
    }
    return name + " " + std::to_string(number);
}

std::string input_controller_profile_id(const InputSystem* system, uint32_t controller)
{
    if (controller >= system->controllers.size())
    {
        return "";
    }
    uint32_t device_id = system->controllers[controller].device_id;
    const InputDevice* device = input_devices_find_const(&system->devices, device_id);
    if (device == nullptr)
    {
        return "";
    }
    if (device->kind == InputDeviceKind::gamepad)
    {
        return device->guid;
    }
    if (device->kind == InputDeviceKind::mouse)
    {
        return "mouse";
    }
    uint32_t part = 1;
    for (uint32_t c = 0; c < controller; c++)
    {
        part += system->controllers[c].device_id == device_id ? 1u : 0u;
    }
    return part == 1 ? std::string("keyboard") : "keyboard." + std::to_string(part);
}

uint32_t input_add_controller(InputSystem* system, uint32_t device_id, const char* name, const InputBindingSet* bindings)
{
    InputController controller = {};
    controller.device_id = device_id;
    controller.name = name;
    controller.bindings = *bindings;
    system->controllers.push_back(controller);
    return static_cast<uint32_t>(system->controllers.size() - 1);
}

int32_t input_first_controller(const InputSystem* system, uint32_t device_id)
{
    for (size_t c = 0; c < system->controllers.size(); c++)
    {
        if (system->controllers[c].device_id == device_id)
        {
            return static_cast<int32_t>(c);
        }
    }
    return -1;
}

int32_t input_controller_port(const InputSystem* system, uint32_t controller)
{
    for (uint32_t p = 0; p < INPUT_PORT_COUNT; p++)
    {
        if (input_port_has(system, p, controller))
        {
            return static_cast<int32_t>(p);
        }
    }
    return INPUT_NO_PORT;
}

bool input_port_has(const InputSystem* system, uint32_t port, uint32_t controller)
{
    if (port >= INPUT_PORT_COUNT)
    {
        return false;
    }
    const std::vector<uint32_t>* members = &system->ports[port];
    for (size_t m = 0; m < members->size(); m++)
    {
        if ((*members)[m] == controller)
        {
            return true;
        }
    }
    return false;
}

void input_port_add(InputSystem* system, uint32_t port, uint32_t controller)
{
    if (port < INPUT_PORT_COUNT && controller < system->controllers.size() && !input_port_has(system, port, controller))
    {
        system->ports[port].push_back(controller);
    }
}

void input_port_remove(InputSystem* system, uint32_t port, uint32_t controller)
{
    if (port >= INPUT_PORT_COUNT)
    {
        return;
    }
    std::vector<uint32_t>* members = &system->ports[port];
    for (size_t m = 0; m < members->size(); m++)
    {
        if ((*members)[m] == controller)
        {
            members->erase(members->begin() + static_cast<long>(m));
            return;
        }
    }
}

static bool is_keyboard(const InputSystem* system, int32_t controller)
{
    if (controller < 0 || static_cast<size_t>(controller) >= system->controllers.size())
    {
        return false;
    }
    const InputDevice* device = input_devices_find_const(&system->devices, system->controllers[static_cast<size_t>(controller)].device_id);
    return device != nullptr && device->kind == InputDeviceKind::keyboard;
}

// The keyboard's first player (the one keyboard_shares_port1 puts on port 1), or -1.
static int32_t keyboard_player(const InputSystem* system)
{
    for (size_t c = 0; c < system->controllers.size(); c++)
    {
        if (is_keyboard(system, static_cast<int32_t>(c)))
        {
            return static_cast<int32_t>(c);
        }
    }
    return -1;
}

// The first mouse's controller (put on port 1), or -1.
static int32_t first_mouse(const InputSystem* system)
{
    for (size_t c = 0; c < system->controllers.size(); c++)
    {
        const InputDevice* device = input_devices_find_const(&system->devices, system->controllers[c].device_id);
        if (device != nullptr && device->kind == InputDeviceKind::mouse)
        {
            return static_cast<int32_t>(c);
        }
    }
    return -1;
}

// A controller whose device shares port 1 (the touch pad).
static bool shares_port1(const InputSystem* system, uint32_t controller)
{
    if (controller >= system->controllers.size())
    {
        return false;
    }
    const InputDevice* device = input_devices_find_const(&system->devices, system->controllers[controller].device_id);
    return device != nullptr && device->shares_port1;
}

// Free for START: no members but the keyboard, the mouse and the devices that
// share port 1 put there.
static bool port_free(const InputSystem* system, uint32_t port)
{
    const std::vector<uint32_t>* members = &system->ports[port];
    int32_t keyboard = system->keyboard_seated ? keyboard_player(system) : -1;
    int32_t mouse = system->mouse_seated ? first_mouse(system) : -1;
    for (size_t m = 0; m < members->size(); m++)
    {
        uint32_t member = (*members)[m];
        if (static_cast<int32_t>(member) != keyboard && static_cast<int32_t>(member) != mouse &&
            !shares_port1(system, member))
        {
            return false;
        }
    }
    return true;
}

// START: the first free port, if it is on none. INPUT_NO_PORT if none was free.
static int32_t input_ports_join_free(InputSystem* system, uint32_t controller)
{
    if (input_controller_port(system, controller) != INPUT_NO_PORT)
    {
        return INPUT_NO_PORT;
    }
    for (uint32_t p = 0; p < INPUT_PORT_COUNT; p++)
    {
        if (port_free(system, p))
        {
            system->ports[p].push_back(controller);
            return static_cast<int32_t>(p);
        }
    }
    return INPUT_NO_PORT;
}

bool input_join(InputSystem* system, uint32_t controller)
{
    if (controller >= system->controllers.size())
    {
        return false;
    }
    return input_ports_join_free(system, controller) != INPUT_NO_PORT;
}

void input_leave(InputSystem* system, uint32_t controller)
{
    for (uint32_t p = 0; p < INPUT_PORT_COUNT; p++)
    {
        input_port_remove(system, p, controller);
    }
}

void input_leave_all(InputSystem* system)
{
    for (uint32_t p = 0; p < INPUT_PORT_COUNT; p++)
    {
        system->ports[p].clear();
    }
    for (size_t c = 0; c < system->controllers.size(); c++)
    {
        for (uint32_t p = 0; p < INPUT_PORT_COUNT; p++)
        {
            system->controllers[c].last_ports[p] = false;
        }
    }
    system->keyboard_seated = false;   // back on port 1 on the next update, if it shares it
    system->mouse_seated = false;
    for (size_t c = 0; c < system->controllers.size(); c++)
    {
        system->controllers[c].turbo_session.clear();   // a new game: no turbo from TURBO BUTTON
        system->controllers[c].turbo_states.clear();
        system->controllers[c].turbo_toggled.clear();
    }
}

// An action's value from only its axes (`analog`) or only its keys and buttons.
static float set_value_of(const InputBindingSet* set, const InputDevice* device, InputAction action, bool analog)
{
    float value = 0.0f;
    const InputSource* slots = set->sources[input_action_index(action)];
    for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
    {
        bool axis = slots[s].type == InputSourceType::axis_plus || slots[s].type == InputSourceType::axis_minus;
        if (axis != analog)
        {
            continue;
        }
        float v = input_source_value(device, slots[s]);
        value = v > value ? v : value;
    }
    return value;
}

static float action_value(const InputController* controller, const InputDevice* device, InputAction action);

const InputCoreProfile* input_core_profile(const InputSystem* system, const char* core, const char* game, uint32_t device,
                                           const std::string& profile_id)
{
    for (size_t p = 0; p < system->core_profiles.size(); p++)
    {
        const InputCoreProfile* profile = &system->core_profiles[p];
        if (profile->device == device && profile->core == core && profile->game == game && profile->profile_id == profile_id)
        {
            return profile;
        }
    }
    return nullptr;
}

InputCoreProfile* input_core_profile_for(InputSystem* system, const char* core, const char* game, uint32_t device,
                                         const std::string& profile_id)
{
    for (size_t p = 0; p < system->core_profiles.size(); p++)
    {
        InputCoreProfile* profile = &system->core_profiles[p];
        if (profile->device == device && profile->core == core && profile->game == game && profile->profile_id == profile_id)
        {
            return profile;
        }
    }
    InputCoreProfile profile = {};
    profile.core = core;
    profile.game = game;
    profile.device = device;
    profile.profile_id = profile_id;
    system->core_profiles.push_back(profile);
    return &system->core_profiles.back();
}

const InputCoreProfile* input_active_core_profile(const InputSystem* system, uint32_t controller, uint32_t port)
{
    if (system->core_name.empty() || port >= INPUT_PORT_COUNT || controller >= system->controllers.size())
    {
        return nullptr;
    }
    std::string id = input_controller_profile_id(system, controller);
    const InputCoreProfile* profile = nullptr;
    if (!system->game_name.empty())
    {
        profile = input_core_profile(system, system->core_name.c_str(), system->game_name.c_str(), system->port_devices[port], id);
    }
    if (profile == nullptr)
    {
        profile = input_core_profile(system, system->core_name.c_str(), "", system->port_devices[port], id);
    }
    return profile;
}

void input_core_profile_remove(InputSystem* system, const InputCoreProfile* profile)
{
    for (size_t p = 0; p < system->core_profiles.size(); p++)
    {
        if (&system->core_profiles[p] == profile)
        {
            system->core_profiles.erase(system->core_profiles.begin() + static_cast<long>(p));
            return;
        }
    }
}

const InputCombo* input_combo(const InputSystem* system, const char* core, const std::string& id)
{
    for (size_t c = 0; c < system->combos.size(); c++)
    {
        if (system->combos[c].core == core && system->combos[c].id == id)
        {
            return &system->combos[c];
        }
    }
    return nullptr;
}

InputCombo* input_combo_add(InputSystem* system, const char* core, const std::string& name, uint16_t buttons)
{
    // The next free "c<n>" of the core.
    unsigned long next = 1;
    for (size_t c = 0; c < system->combos.size(); c++)
    {
        const InputCombo* combo = &system->combos[c];
        if (combo->core == core && combo->id.size() > 1 && combo->id[0] == 'c')
        {
            unsigned long number = std::strtoul(combo->id.c_str() + 1, nullptr, 10);
            next = number >= next ? number + 1 : next;
        }
    }
    InputCombo combo = {};
    combo.core = core;
    combo.id = "c" + std::to_string(next);
    combo.name = name;
    combo.buttons = buttons;
    system->combos.push_back(combo);
    return &system->combos.back();
}

// A combo's or macro's bindings out of every remap of its core.
static void unbind_everywhere(InputSystem* system, const char* core, const std::string& id)
{
    for (size_t p = 0; p < system->core_profiles.size(); p++)
    {
        InputCoreProfile* profile = &system->core_profiles[p];
        if (profile->core != core)
        {
            continue;
        }
        for (size_t b = profile->combos.size(); b > 0; b--)
        {
            if (profile->combos[b - 1].combo == id)
            {
                profile->combos.erase(profile->combos.begin() + static_cast<long>(b - 1));
            }
        }
    }
}

void input_combo_remove(InputSystem* system, const char* core, const std::string& id)
{
    for (size_t c = 0; c < system->combos.size(); c++)
    {
        if (system->combos[c].core == core && system->combos[c].id == id)
        {
            system->combos.erase(system->combos.begin() + static_cast<long>(c));
            break;
        }
    }
    unbind_everywhere(system, core, id);
}

const InputMacro* input_macro(const InputSystem* system, const char* core, const std::string& id)
{
    for (size_t m = 0; m < system->macros.size(); m++)
    {
        if (system->macros[m].core == core && system->macros[m].id == id)
        {
            return &system->macros[m];
        }
    }
    return nullptr;
}

InputMacro* input_macro_add(InputSystem* system, const char* core, const std::string& name)
{
    // The next free "m<n>" of the core.
    unsigned long next = 1;
    for (size_t m = 0; m < system->macros.size(); m++)
    {
        const InputMacro* macro = &system->macros[m];
        if (macro->core == core && macro->id.size() > 1 && macro->id[0] == 'm')
        {
            unsigned long number = std::strtoul(macro->id.c_str() + 1, nullptr, 10);
            next = number >= next ? number + 1 : next;
        }
    }
    InputMacro macro = {};
    macro.core = core;
    macro.id = "m" + std::to_string(next);
    macro.name = name;
    system->macros.push_back(macro);
    return &system->macros.back();
}

void input_macro_remove(InputSystem* system, const char* core, const std::string& id)
{
    for (size_t m = 0; m < system->macros.size(); m++)
    {
        if (system->macros[m].core == core && system->macros[m].id == id)
        {
            system->macros.erase(system->macros.begin() + static_cast<long>(m));
            break;
        }
    }
    unbind_everywhere(system, core, id);
}

uint32_t input_macro_frames(const InputMacro* macro)
{
    uint32_t total = 0;
    for (size_t s = 0; s < macro->steps.size(); s++)
    {
        total += macro->steps[s].frames;
    }
    return total;
}

void input_effective_bindings(const InputSystem* system, uint32_t controller, uint32_t port, InputBindingSet* out)
{
    if (controller >= system->controllers.size())
    {
        *out = InputBindingSet{};
        return;
    }
    *out = system->controllers[controller].bindings;
    const InputCoreProfile* profile = input_active_core_profile(system, controller, port);
    if (profile == nullptr || !profile->custom)
    {
        return;
    }
    for (size_t o = 0; o < profile->overrides.size(); o++)
    {
        const InputBindingOverride* change = &profile->overrides[o];
        if (!input_action_is_pad(change->action))
        {
            continue;
        }
        input_unbind_all(out, change->action);
        for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
        {
            input_bind(out, change->action, change->sources[s]);
        }
    }
}

bool input_controller_action_held(const InputSystem* system, uint32_t controller, InputAction action)
{
    if (controller >= system->controllers.size())
    {
        return false;
    }
    const InputDevice* device = input_devices_find_const(&system->devices, system->controllers[controller].device_id);
    return device != nullptr && device->connected &&
           action_value(&system->controllers[controller], device, action) >= PRESSED_THRESHOLD;
}

void input_remove_controller(InputSystem* system, uint32_t controller)
{
    if (controller >= system->controllers.size())
    {
        return;
    }
    input_leave(system, controller);
    system->controllers.erase(system->controllers.begin() + static_cast<long>(controller));
    for (uint32_t p = 0; p < INPUT_PORT_COUNT; p++)
    {
        for (size_t m = 0; m < system->ports[p].size(); m++)
        {
            if (system->ports[p][m] > controller)
            {
                system->ports[p][m]--;
            }
        }
    }
}

void input_capture_begin(InputSystem* system, uint32_t device_id)
{
    InputCapture* capture = &system->capture;
    *capture = InputCapture{};
    const InputDevice* device = input_devices_find_const(&system->devices, device_id);
    if (device == nullptr)
    {
        return;
    }
    capture->active = true;
    capture->device_id = device_id;
    for (uint32_t code = 0; code < INPUT_KEY_COUNT; code++)
    {
        capture->held_at_start[code] = device->held[code];
    }
    for (uint32_t a = 0; a < INPUT_AXIS_COUNT; a++)
    {
        capture->plus_at_start[a] = device->axes[a] > 0.5f;
        capture->minus_at_start[a] = device->axes[a] < -0.5f;
    }
}

// The first control pressed since the capture started (nothing taken yet).
static bool capture_pressed(InputCapture* capture, const InputDevice* device, InputSource* source)
{
    for (uint32_t code = 0; code < INPUT_KEY_COUNT; code++)
    {
        if (device->held[code] == 0 && device->tapped[code] == 0)
        {
            capture->held_at_start[code] = 0;   // let go: a new press of it counts
            continue;
        }
        if (capture->held_at_start[code] == 0)
        {
            source->type = device->kind == InputDeviceKind::keyboard ? InputSourceType::key
                           : device->kind == InputDeviceKind::mouse  ? InputSourceType::mouse
                                                                     : InputSourceType::button;
            source->code = static_cast<uint16_t>(code);
            return true;
        }
    }
    for (uint32_t a = 0; a < INPUT_AXIS_COUNT; a++)
    {
        float value = device->axes[a];
        capture->plus_at_start[a] = capture->plus_at_start[a] && value > 0.5f;     // let go: counts again
        capture->minus_at_start[a] = capture->minus_at_start[a] && value < -0.5f;
        bool plus = value > 0.5f && !capture->plus_at_start[a];
        bool minus = value < -0.5f && !capture->minus_at_start[a];
        if (plus || minus)
        {
            source->type = plus ? InputSourceType::axis_plus : InputSourceType::axis_minus;
            source->code = static_cast<uint16_t>(a);
            return true;
        }
    }
    return false;
}

bool input_capture_poll(InputSystem* system, uint64_t now_ms, InputSource* source)
{
    InputCapture* capture = &system->capture;
    const InputDevice* device = input_devices_find_const(&system->devices, capture->device_id);
    if (!capture->active || device == nullptr || !device->connected)
    {
        return false;
    }
    InputSource found = {};
    if (!capture_pressed(capture, device, &found))
    {
        capture->candidate = InputSource{};   // let go before it was taken
        return false;
    }
    // A gamepad's or mouse's control once held (a click mustn't bind at
    // once: it may be for the window); a key, or a wheel notch, at once.
    bool wheel = found.type == InputSourceType::mouse && found.code >= static_cast<uint16_t>(InputMouseButton::wheel_up);
    if (device->kind != InputDeviceKind::keyboard && !wheel)
    {
        if (capture->candidate.type == InputSourceType::none || !input_source_equal(capture->candidate, found))
        {
            capture->candidate = found;
            capture->candidate_since_ms = now_ms;
            return false;
        }
        if (now_ms - capture->candidate_since_ms < system->settings.hold_ms)
        {
            return false;
        }
    }
    *source = found;
    capture->candidate = InputSource{};
    capture->active = false;
    return true;
}

bool input_capture_candidate(const InputSystem* system, InputSource* source)
{
    const InputCapture* capture = &system->capture;
    if (!capture->active || capture->candidate.type == InputSourceType::none)
    {
        return false;
    }
    *source = capture->candidate;
    return true;
}

float input_capture_hold_progress(const InputSystem* system, uint64_t now_ms)
{
    const InputCapture* capture = &system->capture;
    if (!capture->active || capture->candidate.type == InputSourceType::none)
    {
        return 0.0f;
    }
    uint64_t held = now_ms - capture->candidate_since_ms;
    uint64_t needed = system->settings.hold_ms > 0 ? system->settings.hold_ms : 1;
    return held >= needed ? 1.0f : static_cast<float>(held) / static_cast<float>(needed);
}

void input_capture_cancel(InputSystem* system)
{
    system->capture.active = false;
}

void input_swap_ports(InputSystem* system, uint32_t a, uint32_t b)
{
    if (a < INPUT_PORT_COUNT && b < INPUT_PORT_COUNT)
    {
        system->ports[a].swap(system->ports[b]);
    }
}

// ---------------------------------------------------------------------------
// One frame
// ---------------------------------------------------------------------------

// The highest value of an action's sources (INPUT_SOURCES_PER_ACTION of them).
static float input_sources_value(const InputSource* sources, const InputDevice* device)
{
    float value = 0.0f;
    for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
    {
        float v = input_source_value(device, sources[s]);
        value = v > value ? v : value;
    }
    return value;
}

static float input_binding_value(const InputBindingSet* set, const InputDevice* device, InputAction action)
{
    return input_sources_value(set->sources[input_action_index(action)], device);
}

// A RetroPad button's bit (bit N = RETRO_DEVICE_ID_JOYPAD_N).
static uint16_t pad_bit(InputAction pad)
{
    return static_cast<uint16_t>(1u << input_action_index(pad));
}

// A RetroPad device's interface: the default bindings' buttons (the D-pad
// moves, B accepts, A goes back, L / R page, Y opens the menu), and START
// opens the menu too (a screen pad has no other way to reach it).
static uint16_t retropad_ui_mask(InputAction action)
{
    switch (action)
    {
    case InputAction::ui_up:         return pad_bit(InputAction::pad_up);
    case InputAction::ui_down:       return pad_bit(InputAction::pad_down);
    case InputAction::ui_left:       return pad_bit(InputAction::pad_left);
    case InputAction::ui_right:      return pad_bit(InputAction::pad_right);
    case InputAction::ui_accept:     return pad_bit(InputAction::pad_b);
    case InputAction::ui_back:       return pad_bit(InputAction::pad_a);
    case InputAction::ui_page_left:  return pad_bit(InputAction::pad_l);
    case InputAction::ui_page_right: return pad_bit(InputAction::pad_r);
    case InputAction::ui_open_menu:  return static_cast<uint16_t>(pad_bit(InputAction::pad_y) | pad_bit(InputAction::pad_start));
    default:                         return 0;
    }
}

static float action_value(const InputController* controller, const InputDevice* device, InputAction action)
{
    if (device->retropad)
    {
        // A RetroPad device has no bindings: its RetroPad buttons are its
        // own (START joins a port), and the interface's (retropad_ui_mask);
        // no hotkeys. (A remote one is game-only: it never drives the interface.)
        uint32_t index = input_action_index(action);
        uint16_t buttons = static_cast<uint16_t>(device->retropad_buttons | device->retropad_tapped);
        uint16_t mask = index < INPUT_PAD_BUTTON_COUNT ? static_cast<uint16_t>(1u << index) : retropad_ui_mask(action);
        return (buttons & mask) != 0 ? 1.0f : 0.0f;
    }
    return input_binding_value(&controller->bindings, device, action);
}

static int16_t to_axis(float value)
{
    float scaled = value * 32767.0f;
    scaled = scaled > 32767.0f ? 32767.0f : (scaled < -32767.0f ? -32767.0f : scaled);
    return static_cast<int16_t>(scaled);
}

// A RetroPad stick from its four directions. The deadzone is the real
// stick's (the rest rescaled so movement starts at 0 past it): it applies to
// the axes bound to it, on their own; keys and buttons
// (at their percent) are added after it, untouched. (Applied to the sum, a
// D-pad press would push the vector past the deadzone and let the resting
// stick's drift through on the other axis.)
static void stick(const InputController* controller, const InputBindingSet* set, const InputDevice* device,
                  InputAction x_plus, int16_t* out)
{
    uint32_t base = input_action_index(x_plus);
    InputAction x_minus = static_cast<InputAction>(base + 1);
    InputAction y_plus = static_cast<InputAction>(base + 2);
    InputAction y_minus = static_cast<InputAction>(base + 3);
    float x = set_value_of(set, device, x_plus, true) - set_value_of(set, device, x_minus, true);
    float y = set_value_of(set, device, y_plus, true) - set_value_of(set, device, y_minus, true);
    float length = std::sqrt(x * x + y * y);
    float deadzone = controller->deadzone;
    if (length <= deadzone || length <= 0.0f)
    {
        x = 0.0f;
        y = 0.0f;
    }
    else
    {
        float clamped = length > 1.0f ? 1.0f : length;
        float scale = (clamped - deadzone) / (1.0f - deadzone) / length;
        x *= scale;
        y *= scale;
    }
    x += set_value_of(set, device, x_plus, false) - set_value_of(set, device, x_minus, false);
    y += set_value_of(set, device, y_plus, false) - set_value_of(set, device, y_minus, false);
    x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
    y = y > 1.0f ? 1.0f : (y < -1.0f ? -1.0f : y);
    out[0] = to_axis(x);
    out[1] = to_axis(y);
}

// A member's stick on a port: it wins if it pushes further than the port's
// so far (reach = x * x / 2 + y * y / 2).
static void stick_keep_furthest(const int16_t* axes, int32_t* port_reach, int16_t* port_axes)
{
    int32_t reach = static_cast<int32_t>(axes[0]) * axes[0] / 2 + static_cast<int32_t>(axes[1]) * axes[1] / 2;
    if (reach > *port_reach)
    {
        *port_reach = reach;
        port_axes[0] = axes[0];
        port_axes[1] = axes[1];
    }
}

// The hotkeys a game-only (remote) device may use: the ones that act on the
// game. Not MENU / QUICK MENU (they open an interface it can't drive, and
// pause the game for everyone) nor GRAB MOUSE (this machine's mouse).
static bool game_only_hotkey(InputAction action)
{
    return action == InputAction::hotkey_save_state || action == InputAction::hotkey_load_state ||
           action == InputAction::hotkey_undo_save_state || action == InputAction::hotkey_undo_load_state ||
           action == InputAction::hotkey_fast_forward;
}

// One of the hotkey's keys is also one of the controller's interface keys
// (Escape is both MENU and BACK by default): with keyboard_hotkeys_free the
// interface keeps it.
static bool shares_interface_source(const InputController* controller, InputAction hotkey)
{
    const InputSource* sources = controller->bindings.sources[input_action_index(hotkey)];
    for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
    {
        if (sources[s].type == InputSourceType::none)
        {
            continue;
        }
        for (uint32_t a = input_action_index(InputAction::ui_up); a <= input_action_index(InputAction::ui_open_menu); a++)
        {
            const InputSource* ui = controller->bindings.sources[a];
            for (uint32_t t = 0; t < INPUT_SOURCES_PER_ACTION; t++)
            {
                if (ui[t].type != InputSourceType::none && input_source_equal(sources[s], ui[t]))
                {
                    return true;
                }
            }
        }
    }
    return false;
}

// The modifier, by the controller's mode: is the HOTKEY layer on?
static bool modifier_active(InputController* controller, const bool* held, const bool* pressed, uint64_t now_ms)
{
    uint32_t modifier = input_action_index(InputAction::hotkey_enable);
    if (pressed[modifier])
    {
        controller->modifier_down_ms = now_ms;
        controller->modifier_used = false;
    }
    if (controller->hotkey_mode == InputHotkeyMode::hold)
    {
        if (!held[modifier])
        {
            return false;
        }
        // At once with a hotkey; otherwise after a short delay, so a quick
        // tap of the modifier (SELECT on a pad) still reaches the game.
        bool hotkey_pressed = false;
        for (uint32_t a = input_action_index(InputAction::hotkey_enable) + 1; a < INPUT_ACTION_COUNT; a++)
        {
            hotkey_pressed = hotkey_pressed || (pressed[a] && input_action_is_fired_hotkey(static_cast<InputAction>(a)));
        }
        return hotkey_pressed || controller->layer == InputLayer::hotkey ||
               now_ms - controller->modifier_down_ms >= HOTKEY_BLOCK_DELAY_MS;
    }
    // ONE HOTKEY / STAYS ON: a double tap of the modifier.
    if (pressed[modifier])
    {
        if (controller->modifier_tap_ms != 0 && now_ms - controller->modifier_tap_ms <= DOUBLE_TAP_MS)
        {
            controller->modifier_on = controller->hotkey_mode == InputHotkeyMode::stays_on ? !controller->modifier_on : true;
            controller->modifier_on_ms = now_ms;
            controller->modifier_tap_ms = 0;
        }
        else
        {
            controller->modifier_tap_ms = now_ms;
        }
    }
    if (controller->hotkey_mode == InputHotkeyMode::one_hotkey && controller->modifier_on &&
        now_ms - controller->modifier_on_ms > ARMED_TIMEOUT_MS)
    {
        controller->modifier_on = false;
    }
    return controller->modifier_on;
}

// One frame of a macro on a port: starts when its input goes down, plays
// to the end (and again while held, if it repeats). Its buttons this frame.
static uint16_t macro_step(InputController* controller, uint32_t port, const InputMacro* macro, bool down)
{
    InputMacroPlay* play = nullptr;
    for (size_t p = 0; p < controller->macro_plays.size(); p++)
    {
        if (controller->macro_plays[p].port == port && controller->macro_plays[p].macro == macro->id)
        {
            play = &controller->macro_plays[p];
        }
    }
    if (play == nullptr)
    {
        InputMacroPlay fresh = {};
        fresh.port = port;
        fresh.macro = macro->id;
        controller->macro_plays.push_back(fresh);
        play = &controller->macro_plays.back();
    }
    bool pressed = down && !play->held_last;
    play->held_last = down;
    uint32_t total = input_macro_frames(macro);
    if (!play->playing && pressed && total > 0)
    {
        play->playing = true;
        play->frame = 0;
    }
    if (!play->playing)
    {
        return 0;
    }
    if (play->frame >= total)
    {
        if (macro->repeat && down)
        {
            play->frame = 0;   // again, while held
        }
        else
        {
            play->playing = false;
            return 0;
        }
    }
    uint32_t at = 0;
    uint16_t buttons = 0;
    for (size_t s = 0; s < macro->steps.size(); s++)
    {
        if (play->frame < at + macro->steps[s].frames)
        {
            buttons = macro->steps[s].buttons;
            break;
        }
        at += macro->steps[s].frames;
    }
    play->frame++;
    return buttons;
}

static bool same_control(InputSource a, InputSource b)
{
    return a.type == b.type && a.code == b.code && a.type != InputSourceType::none;
}

static int32_t find_source(const std::vector<InputSource>* list, InputSource source)
{
    for (size_t i = 0; i < list->size(); i++)
    {
        if (same_control((*list)[i], source))
        {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

// A turbo one step faster (fewer frames) or slower.
static uint8_t turbo_step(uint8_t frames, bool faster)
{
    uint32_t count = sizeof(INPUT_TURBO_STEPS) / sizeof(INPUT_TURBO_STEPS[0]);
    uint32_t at = 0;
    while (at + 1 < count && INPUT_TURBO_STEPS[at] < frames)
    {
        at++;
    }
    if (faster)
    {
        return INPUT_TURBO_STEPS[at > 0 ? at - 1 : 0];
    }
    return INPUT_TURBO_STEPS[at + 1 < count ? at + 1 : at];
}

// The turbo frames of a key or button bound on a port now: its row's in the
// remap, else TURBO BUTTON's for the session, else 0.
static uint8_t turbo_of(const InputController* controller, InputSource source)
{
    if (source.turbo > 0)
    {
        return source.turbo;
    }
    int32_t at = find_source(&controller->turbo_session, source);
    return at >= 0 ? controller->turbo_session[static_cast<size_t>(at)].turbo : 0;
}

static InputTurboState* turbo_state(InputController* controller, uint32_t port, InputSource source)
{
    for (size_t i = 0; i < controller->turbo_states.size(); i++)
    {
        if (controller->turbo_states[i].port == port && same_control(controller->turbo_states[i].source, source))
        {
            return &controller->turbo_states[i];
        }
    }
    InputTurboState fresh = {};
    fresh.port = port;
    fresh.source = source;
    controller->turbo_states.push_back(fresh);
    return &controller->turbo_states.back();
}

// A double tap (faster) or triple tap (slower) on a key or button with
// turbo: into its remap row (every row with it, in the profile playing on
// the port) or its TURBO BUTTON entry. True if a remap changed.
static bool turbo_retime(InputSystem* system, InputController* controller, uint32_t controller_index, uint32_t port,
                         InputSource source, bool faster)
{
    bool changed = false;
    const InputCoreProfile* active = input_active_core_profile(system, controller_index, port);
    for (size_t p = 0; active != nullptr && p < system->core_profiles.size(); p++)
    {
        InputCoreProfile* profile = &system->core_profiles[p];
        if (profile != active)
        {
            continue;
        }
        for (size_t o = 0; o < profile->overrides.size(); o++)
        {
            for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
            {
                InputSource* row = &profile->overrides[o].sources[s];
                if (same_control(*row, source) && row->turbo > 0)
                {
                    row->turbo = turbo_step(row->turbo, faster);
                    changed = true;
                }
            }
        }
    }
    int32_t at = find_source(&controller->turbo_session, source);
    if (!changed && at >= 0)
    {
        InputSource* entry = &controller->turbo_session[static_cast<size_t>(at)];
        entry->turbo = turbo_step(entry->turbo, faster);
    }
    return changed;
}

// A controller's part of a port's cursor this frame: a mouse's motion (and
// position, if it is the only mouse), the cursor actions (a stick: full
// push crosses the image in about a second, slower near the center), and the
// mouse / lightgun buttons.
static void cursor_step(const InputSystem* system, const InputController* controller, const InputDevice* device,
                        const InputBindingSet* effective, uint32_t mice, float view_width, uint32_t port, InputFrame* frame,
                        float* dx, float* dy, bool* absolute, float* ax, float* ay)
{
    if (device->kind == InputDeviceKind::mouse)
    {
        bool moved = device->motion_x != 0.0f || device->motion_y != 0.0f;
        *dx += device->motion_x;
        *dy += device->motion_y;
        frame->mouse_moved[port] = frame->mouse_moved[port] || moved;
        if (mice == 1 && device->has_position && system->view_width > 1.0f && system->view_height > 1.0f)
        {
            *absolute = true;
            *ax = (device->position_x - system->view_x) / system->view_width * 2.0f - 1.0f;
            *ay = (device->position_y - system->view_y) / system->view_height * 2.0f - 1.0f;
        }
    }
    float x = input_binding_value(effective, device, InputAction::cursor_right) - input_binding_value(effective, device, InputAction::cursor_left);
    float y = input_binding_value(effective, device, InputAction::cursor_down) - input_binding_value(effective, device, InputAction::cursor_up);
    float length = std::sqrt(x * x + y * y);
    float deadzone = controller->deadzone;
    if (length > deadzone && length > 0.0f)
    {
        float clamped = length > 1.0f ? 1.0f : length;
        float push = (clamped - deadzone) / (1.0f - deadzone);
        float speed = push * push * view_width / 60.0f;   // pixels a frame
        *dx += x / length * speed;
        *dy += y / length * speed;
        *absolute = false;   // the stick moves it from where it is
    }
    static const InputAction BUTTONS[11] = {InputAction::mouse_left,   InputAction::mouse_right,      InputAction::mouse_middle,
                                            InputAction::mouse_wheel_up, InputAction::mouse_wheel_down, InputAction::gun_reload,
                                            InputAction::gun_aux_a,    InputAction::gun_aux_b,        InputAction::gun_aux_c,
                                            InputAction::gun_start,    InputAction::gun_select};
    for (uint32_t b = 0; b < 11; b++)
    {
        uint32_t action = input_action_index(BUTTONS[b]);
        if (input_binding_value(effective, device, BUTTONS[b]) >= PRESSED_THRESHOLD && !controller->held_at_switch[action])
        {
            frame->mouse_buttons[port] = static_cast<uint16_t>(frame->mouse_buttons[port] | (1u << b));
        }
    }
}

uint16_t input_controller_pad_buttons(const InputSystem* system, uint32_t controller, uint32_t port)
{
    if (controller >= system->controllers.size())
    {
        return 0;
    }
    const InputDevice* device = input_devices_find_const(&system->devices, system->controllers[controller].device_id);
    if (device == nullptr || !device->connected)
    {
        return 0;
    }
    InputBindingSet effective = {};
    input_effective_bindings(system, controller, port, &effective);
    uint16_t buttons = 0;
    for (uint32_t b = 0; b < INPUT_PAD_BUTTON_COUNT; b++)
    {
        if (input_binding_value(&effective, device, static_cast<InputAction>(b)) >= PRESSED_THRESHOLD)
        {
            buttons = static_cast<uint16_t>(buttons | (1u << b));
        }
    }
    return buttons;
}

// What input_update adds up over the controllers of one frame, per port.
struct InputFrameSums
{
    // Sticks so far, per port: the member pushing furthest wins.
    int32_t  stick_reach[INPUT_PORT_COUNT][2] = {};
    // The cursors: each port's members' motion (window pixels), and a mouse's
    // position when there is one mouse only (several share the system's).
    float    cursor_dx[INPUT_PORT_COUNT] = {};
    float    cursor_dy[INPUT_PORT_COUNT] = {};
    bool     cursor_absolute[INPUT_PORT_COUNT] = {};
    float    cursor_ax[INPUT_PORT_COUNT] = {};
    float    cursor_ay[INPUT_PORT_COUNT] = {};
    uint32_t mice = 0;                // connected mice
    float    view_width = 0.0f;       // the image's size (640 x 480 when not shown)
    float    view_height = 0.0f;
};

// The keyboard, the first mouse and the devices that share port 1 put on it.
static void input_ports_seat(InputSystem* system)
{
    // The keyboard on port 1 when it shares it (once it is there to put),
    // off it when that's turned off.
    int32_t keyboard_shared = keyboard_player(system);
    if (system->settings.keyboard_shares_port1 && !system->keyboard_seated && keyboard_shared >= 0)
    {
        input_port_add(system, 0, static_cast<uint32_t>(keyboard_shared));
        system->keyboard_seated = true;
    }
    else if (!system->settings.keyboard_shares_port1 && system->keyboard_seated)
    {
        if (keyboard_shared >= 0)
        {
            input_port_remove(system, 0, static_cast<uint32_t>(keyboard_shared));
        }
        system->keyboard_seated = false;
    }

    // The first mouse on port 1, once it is there to put.
    int32_t mouse_player = first_mouse(system);
    if (!system->mouse_seated && mouse_player >= 0)
    {
        input_port_add(system, 0, static_cast<uint32_t>(mouse_player));
        system->mouse_seated = true;
    }

    // Devices that share port 1 (the touch pad) on it, once each: moved
    // elsewhere later (DEVICES), they stay where they were moved.
    for (size_t c = 0; c < system->controllers.size(); c++)
    {
        uint32_t index = static_cast<uint32_t>(c);
        const InputDevice* device = input_devices_find_const(&system->devices, system->controllers[c].device_id);
        if (device != nullptr && device->connected && device->shares_port1 && !system->controllers[c].shared_seated &&
            input_controller_port(system, index) == INPUT_NO_PORT)
        {
            input_port_add(system, 0, index);
            system->controllers[c].shared_seated = true;
        }
    }
}

// Devices that went away leave their ports; back on all of them when they return.
static void input_ports_follow_devices(InputSystem* system, InputFrame* frame)
{
    for (size_t c = 0; c < system->controllers.size(); c++)
    {
        InputController* controller = &system->controllers[c];
        uint32_t index = static_cast<uint32_t>(c);
        const InputDevice* device = input_devices_find_const(&system->devices, controller->device_id);
        int32_t port = input_controller_port(system, index);
        bool connected = device != nullptr && device->connected;
        if (!connected && port != INPUT_NO_PORT)
        {
            for (uint32_t p = 0; p < INPUT_PORT_COUNT; p++)
            {
                controller->last_ports[p] = input_port_has(system, p, index);
            }
            input_leave(system, index);
            frame->left_port = port;
            frame->left_controller = static_cast<int32_t>(c);
        }
        else if (connected && port == INPUT_NO_PORT)
        {
            for (uint32_t p = 0; p < INPUT_PORT_COUNT; p++)
            {
                if (controller->last_ports[p])
                {
                    input_port_add(system, p, index);
                }
                controller->last_ports[p] = false;
            }
        }
    }
}

// Each action held, and pressed (went down since the last frame).
static void read_actions(InputController* controller, const InputDevice* device, bool* held, bool* pressed)
{
    for (uint32_t a = 0; a < INPUT_ACTION_COUNT; a++)
    {
        held[a] = action_value(controller, device, static_cast<InputAction>(a)) >= PRESSED_THRESHOLD;
        pressed[a] = held[a] && !controller->held_last[a];
        controller->held_last[a] = held[a];
    }
}

// The layer: HOTKEY > INTERFACE > GAME. Hotkeys and the interface are
// port 1's and the keyboard's. A game-only device (remote) never
// drives the interface, and of the hotkeys gets only the game's
// (game_only_hotkey).
static InputLayer pick_layer(const InputSystem* system, bool hotkeys, bool drives_ui, bool joined)
{
    InputLayer layer = InputLayer::none;
    if (hotkeys)
    {
        layer = InputLayer::hotkey;
    }
    else if (system->settings.ui_active)
    {
        layer = drives_ui ? InputLayer::interface : InputLayer::none;
    }
    else if (joined)
    {
        layer = InputLayer::game;
    }
    return layer;
}

// The controller in `layer` this frame: what it held from before stays out
// (held and pressed false) until let go.
static void enter_layer(InputController* controller, uint32_t index, InputLayer layer, const InputFrame* frame, bool* held,
                        bool* pressed)
{
    if (layer != controller->layer)
    {
        // What's held as it enters a layer stays out of it until let go:
        // all of it coming from another layer, only the START that joined
        // when it comes in from nothing. (Into HOTKEY: nothing; the press
        // that turned it on is the hotkey.)
        // (After binding or mapping, as from a layer: the control just
        // bound may still be held, and mustn't act, e.g. close the window.)
        bool from_layer = controller->layer != InputLayer::none || controller->paused;
        controller->paused = false;
        bool joined_now = frame->joined_controller == static_cast<int32_t>(index);
        for (uint32_t a = 0; a < INPUT_ACTION_COUNT; a++)
        {
            bool hold = layer != InputLayer::hotkey && held[a] &&
                        (from_layer || (joined_now && a == input_action_index(InputAction::pad_start)));
            controller->held_at_switch[a] = hold;
        }
        controller->layer = layer;
    }
    for (uint32_t a = 0; a < INPUT_ACTION_COUNT; a++)
    {
        controller->held_at_switch[a] = controller->held_at_switch[a] && held[a];
        if (controller->held_at_switch[a])
        {
            held[a] = false;
            pressed[a] = false;
        }
    }
}

// The HOTKEY layer: the hotkeys it fires.
static void layer_hotkey(InputController* controller, uint32_t index, const InputDevice* device, bool keyboard, bool local,
                         const bool* held, const bool* pressed, InputFrame* frame)
{
    uint32_t modifier = input_action_index(InputAction::hotkey_enable);
    bool fired = false;
    for (uint32_t a = modifier + 1; a < INPUT_ACTION_COUNT; a++)
    {
        if (!input_action_is_fired_hotkey(static_cast<InputAction>(a)))
        {
            continue;   // REMAP: the frontend watches it
        }
        if (!local && (!device->game_hotkeys || !game_only_hotkey(static_cast<InputAction>(a))))
        {
            continue;
        }
        frame->held[a] = frame->held[a] || held[a];
        frame->pressed[a] = frame->pressed[a] || pressed[a];
        frame->keyboard_pressed[a] = frame->keyboard_pressed[a] || (keyboard && pressed[a]);
        fired = fired || pressed[a];
    }
    if (fired && !keyboard)
    {
        frame->ui_gamepad = static_cast<int32_t>(index);
    }
    if (fired)
    {
        controller->modifier_used = true;
        if (controller->hotkey_mode == InputHotkeyMode::one_hotkey)
        {
            controller->modifier_on = false;   // one hotkey, then back
        }
    }
}

// The INTERFACE layer: its actions, and the keyboard's hotkeys where they are free.
static void layer_interface(const InputSystem* system, const InputController* controller, uint32_t index, bool keyboard,
                            const bool* held, const bool* pressed, InputFrame* frame)
{
    uint32_t modifier = input_action_index(InputAction::hotkey_enable);
    for (uint32_t a = input_action_index(InputAction::ui_up); a <= input_action_index(InputAction::ui_open_menu); a++)
    {
        frame->held[a] = frame->held[a] || held[a];
        frame->pressed[a] = frame->pressed[a] || pressed[a];
        frame->keyboard_pressed[a] = frame->keyboard_pressed[a] || (keyboard && pressed[a]);
        if (!keyboard)
        {
            frame->gamepad_held[a] = frame->gamepad_held[a] || held[a];
            if (pressed[a])
            {
                frame->ui_gamepad = static_cast<int32_t>(index);
            }
        }
    }
    // The keyboard's hotkeys without the modifier, where the frontend
    // allows it; never a key the interface uses.
    if (keyboard && system->settings.keyboard_hotkeys_free)
    {
        for (uint32_t a = modifier + 1; a < INPUT_ACTION_COUNT; a++)
        {
            if (shares_interface_source(controller, static_cast<InputAction>(a)))
            {
                continue;
            }
            frame->held[a] = frame->held[a] || held[a];
            frame->pressed[a] = frame->pressed[a] || pressed[a];
            frame->keyboard_pressed[a] = frame->keyboard_pressed[a] || pressed[a];
        }
    }
}

// A RetroPad device on a port: already the core's RetroPad (the remote app mapped it).
static void retropad_to_port(const InputDevice* device, uint32_t play_port, InputFrameSums* sums, InputFrame* frame)
{
    uint16_t buttons = static_cast<uint16_t>(device->retropad_buttons | device->retropad_tapped);
    frame->pad_buttons[play_port] = static_cast<uint16_t>(frame->pad_buttons[play_port] | buttons);
    for (int s = 0; s < 2; s++)
    {
        const int16_t* axes = device->retropad_analog[s];
        stick_keep_furthest(axes, &sums->stick_reach[play_port][s], frame->analog[play_port][s]);
    }
}

// Keys and buttons of the RetroPad buttons, once each: TURBO
// BUTTON's toggles, and the turbo ones' phase and taps.
static void turbo_update(InputSystem* system, InputController* controller, uint32_t index, uint32_t play_port,
                         const InputDevice* device, const InputBindingSet* effective, bool turbo_held, uint64_t now_ms,
                         InputFrame* frame)
{
    std::vector<InputSource> seen;
    for (uint32_t b = 0; b < INPUT_PAD_BUTTON_COUNT; b++)
    {
        for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
        {
            InputSource source = effective->sources[b][s];
            bool digital = source.type == InputSourceType::key || source.type == InputSourceType::button ||
                           source.type == InputSourceType::mouse;
            if (!digital || find_source(&seen, source) >= 0)
            {
                continue;
            }
            seen.push_back(source);
            bool down = input_source_value(device, source) >= PRESSED_THRESHOLD;
            int32_t toggled = find_source(&controller->turbo_toggled, source);
            if (toggled >= 0 && !down)
            {
                controller->turbo_toggled.erase(controller->turbo_toggled.begin() + toggled);
            }
            else if (turbo_held && down && toggled < 0)
            {
                // TURBO BUTTON + this: its turbo on / off for the session.
                int32_t at = find_source(&controller->turbo_session, source);
                if (at >= 0)
                {
                    controller->turbo_session.erase(controller->turbo_session.begin() + at);
                }
                else
                {
                    InputSource entry = source;
                    entry.turbo = INPUT_TURBO_DEFAULT;
                    controller->turbo_session.push_back(entry);
                }
                controller->turbo_toggled.push_back(source);
            }
            if (turbo_of(controller, source) == 0)
            {
                continue;
            }
            InputTurboState* state = turbo_state(controller, play_port, source);
            if (down && !state->held)
            {
                state->held_frames = 0;
                state->taps = now_ms - state->last_press_ms <= INPUT_TURBO_TAP_MS ? state->taps + 1 : 1;
                state->last_press_ms = now_ms;
            }
            else if (down)
            {
                state->held_frames++;
            }
            state->held = down;
            if (state->taps > 0 && !down && now_ms - state->last_press_ms > INPUT_TURBO_TAP_MS)
            {
                if (state->taps >= 2)
                {
                    frame->profiles_changed =
                        turbo_retime(system, controller, index, play_port, source, state->taps == 2) ||
                        frame->profiles_changed;
                }
                state->taps = 0;
            }
        }
    }
}

// The RetroPad buttons its bindings hold (none while TURBO BUTTON is held;
// a turbo one only in its pressed frames).
static uint16_t held_buttons(InputController* controller, uint32_t play_port, const InputDevice* device,
                             const InputBindingSet* effective, bool turbo_held)
{
    uint16_t buttons = 0;
    for (uint32_t b = 0; b < INPUT_PAD_BUTTON_COUNT && !turbo_held; b++)
    {
        if (controller->held_at_switch[b])
        {
            continue;   // still held from another layer
        }
        for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
        {
            InputSource source = effective->sources[b][s];
            if (input_source_value(device, source) < PRESSED_THRESHOLD ||
                find_source(&controller->turbo_toggled, source) >= 0)
            {
                continue;
            }
            uint8_t turbo = turbo_of(controller, source);
            if (turbo > 0)
            {
                // Pressed `turbo` frames, let go as many (pressed from its first frame).
                const InputTurboState* state = turbo_state(controller, play_port, source);
                if ((state->held_frames / turbo) % 2 != 0)
                {
                    continue;
                }
            }
            buttons = static_cast<uint16_t>(buttons | (1u << b));
            break;
        }
    }
    return buttons;
}

// Its combos (any of a combo's inputs presses all its buttons)
// and macros (an input plays its steps, a frame per update).
static void combos_and_macros(const InputSystem* system, InputController* controller, uint32_t index, uint32_t play_port,
                              const InputDevice* device, uint16_t* buttons)
{
    const InputCoreProfile* profile = input_active_core_profile(system, index, play_port);
    for (size_t k = 0; profile != nullptr && k < profile->combos.size(); k++)
    {
        const InputComboBinding* binding = &profile->combos[k];
        const InputCombo* combo = input_combo(system, system->core_name.c_str(), binding->combo);
        const InputMacro* macro = input_macro(system, system->core_name.c_str(), binding->combo);
        float value = combo != nullptr || macro != nullptr ? input_sources_value(binding->sources, device) : 0.0f;
        bool down = value >= PRESSED_THRESHOLD;
        uint16_t adds = 0;
        if (combo != nullptr && down)
        {
            adds = combo->buttons;
        }
        if (macro != nullptr)
        {
            adds = macro_step(controller, play_port, macro, down);
        }
        for (uint32_t b = 0; b < INPUT_PAD_BUTTON_COUNT; b++)
        {
            if ((adds & (1u << b)) != 0 && !controller->held_at_switch[b])
            {
                *buttons = static_cast<uint16_t>(*buttons | (1u << b));
            }
        }
    }
}

// The GAME layer: the RetroPad of each port it is on: the controller's
// bindings for the running core and the port's device (its own, unless a
// custom core profile), together with the port's other members.
static void input_game_layer(InputSystem* system, InputController* controller, uint32_t index, const InputDevice* device,
                             uint64_t now_ms, InputFrameSums* sums, InputFrame* frame)
{
    for (uint32_t play_port = 0; play_port < INPUT_PORT_COUNT; play_port++)
    {
        if (!input_port_has(system, play_port, index))
        {
            continue;
        }
        if (device->retropad)
        {
            retropad_to_port(device, play_port, sums, frame);
            continue;
        }
        InputBindingSet effective = {};
        input_effective_bindings(system, index, play_port, &effective);
        bool turbo_held = input_binding_value(&effective, device, InputAction::pad_turbo) >= PRESSED_THRESHOLD;
        turbo_update(system, controller, index, play_port, device, &effective, turbo_held, now_ms, frame);
        uint16_t buttons = held_buttons(controller, play_port, device, &effective, turbo_held);
        combos_and_macros(system, controller, index, play_port, device, &buttons);
        frame->pad_buttons[play_port] = static_cast<uint16_t>(frame->pad_buttons[play_port] | buttons);
        cursor_step(system, controller, device, &effective, sums->mice, sums->view_width, play_port, frame,
                    &sums->cursor_dx[play_port], &sums->cursor_dy[play_port], &sums->cursor_absolute[play_port],
                    &sums->cursor_ax[play_port], &sums->cursor_ay[play_port]);
        for (int s = 0; s < 2; s++)
        {
            uint32_t first = input_action_index(s == 0 ? InputAction::pad_left_x_plus : InputAction::pad_right_x_plus);
            bool stuck = controller->held_at_switch[first] || controller->held_at_switch[first + 1] ||
                         controller->held_at_switch[first + 2] || controller->held_at_switch[first + 3];
            if (stuck)
            {
                continue;
            }
            int16_t axes[2] = {};
            stick(controller, &effective, device, static_cast<InputAction>(first), axes);
            stick_keep_furthest(axes, &sums->stick_reach[play_port][s], frame->analog[play_port][s]);
        }
    }
}

// The cursors: placed by a lone mouse, else moved; kept on the image
// when moved (a mouse outside it puts it off: a lightgun's reload).
static void cursors_end_frame(InputSystem* system, const InputFrameSums* sums, InputFrame* frame)
{
    float view_width = sums->view_width;
    float view_height = sums->view_height;
    for (uint32_t p = 0; p < INPUT_PORT_COUNT; p++)
    {
        if (sums->cursor_absolute[p])
        {
            system->cursor_x[p] = sums->cursor_ax[p];
            system->cursor_y[p] = sums->cursor_ay[p];
            system->cursor_off[p] = sums->cursor_ax[p] < -1.0f || sums->cursor_ax[p] > 1.0f || sums->cursor_ay[p] < -1.0f ||
                                    sums->cursor_ay[p] > 1.0f;
        }
        else if (sums->cursor_dx[p] != 0.0f || sums->cursor_dy[p] != 0.0f)
        {
            float x = system->cursor_x[p] + sums->cursor_dx[p] / (view_width * 0.5f);
            float y = system->cursor_y[p] + sums->cursor_dy[p] / (view_height * 0.5f);
            system->cursor_x[p] = x < -1.0f ? -1.0f : (x > 1.0f ? 1.0f : x);
            system->cursor_y[p] = y < -1.0f ? -1.0f : (y > 1.0f ? 1.0f : y);
            system->cursor_off[p] = false;
        }
        float cx = system->cursor_x[p] < -1.0f ? -1.0f : (system->cursor_x[p] > 1.0f ? 1.0f : system->cursor_x[p]);
        float cy = system->cursor_y[p] < -1.0f ? -1.0f : (system->cursor_y[p] > 1.0f ? 1.0f : system->cursor_y[p]);
        frame->cursor_x[p] = static_cast<int16_t>(cx * 32767.0f);
        frame->cursor_y[p] = static_cast<int16_t>(cy * 32767.0f);
        frame->cursor_off[p] = system->cursor_off[p];
        float mdx = sums->cursor_dx[p] < -32767.0f ? -32767.0f : (sums->cursor_dx[p] > 32767.0f ? 32767.0f : sums->cursor_dx[p]);
        float mdy = sums->cursor_dy[p] < -32767.0f ? -32767.0f : (sums->cursor_dy[p] > 32767.0f ? 32767.0f : sums->cursor_dy[p]);
        frame->mouse_dx[p] = static_cast<int16_t>(mdx);
        frame->mouse_dy[p] = static_cast<int16_t>(mdy);
    }
}

void input_update(InputSystem* system, uint64_t now_ms, InputFrame* frame)
{
    *frame = InputFrame{};

    input_ports_seat(system);
    input_ports_follow_devices(system, frame);

    InputFrameSums sums = {};
    for (size_t d = 0; d < system->devices.devices.size(); d++)
    {
        const InputDevice* device = &system->devices.devices[d];
        sums.mice += device->kind == InputDeviceKind::mouse && device->connected ? 1u : 0u;
    }
    sums.view_width = system->view_width > 1.0f ? system->view_width : 640.0f;
    sums.view_height = system->view_height > 1.0f ? system->view_height : 480.0f;

    for (size_t c = 0; c < system->controllers.size(); c++)
    {
        InputController* controller = &system->controllers[c];
        const InputDevice* device = input_devices_find_const(&system->devices, controller->device_id);
        if (device == nullptr || !device->connected || input_devices_ignored(device))
        {
            controller->layer = InputLayer::none;
            continue;
        }
        uint32_t index = static_cast<uint32_t>(c);

        bool held[INPUT_ACTION_COUNT] = {};
        bool pressed[INPUT_ACTION_COUNT] = {};
        read_actions(controller, device, held, pressed);

        // Binding by pressing, or mapping: no layer at all.
        if (system->capture.active || system->suspended)
        {
            controller->layer = InputLayer::none;
            controller->paused = true;
            continue;
        }

        // Joining (any time: in the UI or in a game).
        bool keyboard = device->kind == InputDeviceKind::keyboard;
        int32_t port = input_controller_port(system, index);
        if (port == INPUT_NO_PORT && pressed[input_action_index(InputAction::pad_start)])
        {
            port = input_ports_join_free(system, index);
            if (port != INPUT_NO_PORT)
            {
                frame->joined_port = port;
                frame->joined_controller = static_cast<int32_t>(index);
            }
        }
        bool joined = port != INPUT_NO_PORT;
        bool on_port1 = input_port_has(system, 0, index);

        bool local = !device->game_only;
        bool hotkeys = (on_port1 || keyboard) && modifier_active(controller, held, pressed, now_ms);
        bool drives_ui = local && (keyboard || on_port1);
        InputLayer layer = pick_layer(system, hotkeys, drives_ui, joined);
        enter_layer(controller, index, layer, frame, held, pressed);
        uint32_t modifier = input_action_index(InputAction::hotkey_enable);

        switch (layer)
        {
        case InputLayer::hotkey:
            layer_hotkey(controller, index, device, keyboard, local, held, pressed, frame);
            break;
        case InputLayer::interface:
            layer_interface(system, controller, index, keyboard, held, pressed, frame);
            break;
        case InputLayer::game:
            input_game_layer(system, controller, index, device, now_ms, &sums, frame);
            break;
        case InputLayer::none:
            break;
        }

        // SELECT held by itself on port 1's gamepad (the UI may use it: hold to go back).
        if (local && !keyboard && on_port1 && controller->held_last[modifier] && !controller->modifier_used)
        {
            frame->gamepad_enable_alone = true;
        }
    }

    cursors_end_frame(system, &sums, frame);
}

void input_hold_until_released(InputSystem* system)
{
    for (size_t c = 0; c < system->controllers.size(); c++)
    {
        InputController* controller = &system->controllers[c];
        for (uint32_t a = 0; a < INPUT_ACTION_COUNT; a++)
        {
            controller->held_at_switch[a] = controller->held_at_switch[a] || controller->held_last[a];
        }
        controller->modifier_on = false;
    }
}
