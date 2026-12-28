// The input router (input_bindings.h): actions and their names, hotkey modes,
// binding sets and their values, conflicts. The rest of the router:
// input_defaults, input_controllers, input_ports, input_remaps, input_capture,
// input_update, input_game_layer (.cpp); what they share is in
// input_bindings_internal.h.

#include "input_bindings.h"
#include "input_bindings_internal.h"

#include <cstring>

// ---------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------

static const char* const ACTION_NAMES[INPUT_ACTION_COUNT] = {
    "pad.b", "pad.y", "pad.select", "pad.start", "pad.up", "pad.down", "pad.left", "pad.right",
    "pad.a", "pad.x", "pad.l", "pad.r", "pad.l2", "pad.r2", "pad.l3", "pad.r3",
    "pad.left_x+", "pad.left_x-", "pad.left_y+", "pad.left_y-",
    "pad.right_x+", "pad.right_x-", "pad.right_y+", "pad.right_y-", "pad.turbo",
    "cursor.right", "cursor.left", "cursor.down", "cursor.up", "mouse.left", "mouse.right", "mouse.middle",
    "mouse.wheel_up", "mouse.wheel_down", "gun.reload", "gun.aux_a", "gun.aux_b", "gun.aux_c", "gun.start", "gun.select",
    "ui.up", "ui.down", "ui.left", "ui.right", "ui.accept", "ui.back", "ui.page_left", "ui.page_right", "ui.alternate", "ui.reset",
    "hotkey.enable", "hotkey.menu", "hotkey.save_state", "hotkey.load_state",
    "hotkey.fast_forward", "hotkey.grab_mouse", "hotkey.game_focus", "hotkey.ports", "hotkey.pause", "hotkey.rewind", "hotkey.dvr",
    "hotkey.remap", "hotkey.screenshot", "hotkey.reset", "hotkey.undo_save_state", "hotkey.undo_load_state",
    "hotkey.slots", "hotkey.slot_previous", "hotkey.slot_next", "hotkey.volume_up", "hotkey.volume_down",
    "hotkey.zoom_in", "hotkey.zoom_out", "hotkey.zoom_auto",
    "hotkey.screen_manager", "hotkey.quick_switch_previous", "hotkey.quick_switch_next", "hotkey.statistics", "hotkey.session",
    "hotkey.slow_motion", "hotkey.touch_controls", "hotkey.fullscreen", "hotkey.next_theme", "hotkey.help",
};

const char* input_action_name(InputAction action)
{
    uint32_t index = input_action_index(action);
    return index < INPUT_ACTION_COUNT ? ACTION_NAMES[index] : "";
}

bool input_action_parse(const char* name, InputAction* action)
{
    if (std::strcmp(name, "ui.open_menu") == 0)
    {
        *action = InputAction::ui_alternate;   // its name before ALTERNATE (input.cfg files from before 2026-12-04)
        return true;
    }
    if (std::strcmp(name, "hotkey.quick_menu") == 0)
    {
        *action = InputAction::hotkey_menu;   // QUICK MENU's own hotkey before 2026-12-21: MENU is the one menu key now
        return true;
    }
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
    return input_action_index(action) >= input_action_index(InputAction::ui_up) && input_action_index(action) <= input_action_index(InputAction::ui_reset);
}

// ---------------------------------------------------------------------------
// Hotkey modes
// ---------------------------------------------------------------------------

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
        if (s != row && input_source_equal(sources[s], source))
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

bool input_sources_same(const InputSource* a, const InputSource* b)
{
    for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
    {
        if (a[s].type == InputSourceType::none)
        {
            continue;
        }
        bool found = false;
        for (uint32_t t = 0; t < INPUT_SOURCES_PER_ACTION && !found; t++)
        {
            found = input_source_equal(a[s], b[t]);
        }
        if (!found)
        {
            return false;
        }
    }
    return input_sources_count(a) == input_sources_count(b);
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
        if (input_source_equal(set->sources[index][s], source))
        {
            return true;
        }
    }
    return false;
}

// The highest value of an action's sources (INPUT_SOURCES_PER_ACTION of them).
float input_sources_value(const InputSource* sources, const InputDevice* device)
{
    float value = 0.0f;
    for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
    {
        float v = input_source_value(device, sources[s]);
        value = v > value ? v : value;
    }
    return value;
}

float input_binding_value(const InputBindingSet* set, const InputDevice* device, InputAction action)
{
    return input_sources_value(set->sources[input_action_index(action)], device);
}

uint16_t input_keyboard_pad_buttons(const InputBindingSet* set, const bool* keys, uint32_t key_count)
{
    uint16_t buttons = 0;
    for (uint32_t b = 0; b < INPUT_PAD_BUTTON_COUNT; b++)
    {
        const InputSource* sources = set->sources[b];   // pad_b .. pad_r3 are the first actions, in bit order
        for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
        {
            if (sources[s].type == InputSourceType::key && sources[s].code < key_count && keys[sources[s].code])
            {
                buttons = static_cast<uint16_t>(buttons | (1u << b));
                break;
            }
        }
    }
    return buttons;
}

// ---------------------------------------------------------------------------
// Conflicts
// ---------------------------------------------------------------------------

InputAction input_action_undo_of(InputAction action)
{
    switch (action)
    {
    case InputAction::hotkey_save_state:
        return InputAction::hotkey_undo_save_state;
    case InputAction::hotkey_load_state:
        return InputAction::hotkey_undo_load_state;
    default:
        return InputAction::count;
    }
}

InputAction input_action_undone_by(InputAction action)
{
    switch (action)
    {
    case InputAction::hotkey_undo_save_state:
        return InputAction::hotkey_save_state;
    case InputAction::hotkey_undo_load_state:
        return InputAction::hotkey_load_state;
    default:
        return InputAction::count;
    }
}

// An action and its undo on one key: the key alone, and with the modifier.
static bool undo_pair(InputAction a, InputAction b, InputSource source)
{
    return source.type == InputSourceType::key && (input_action_undo_of(a) == b || input_action_undo_of(b) == a);
}

static bool has_source(const InputBindingSet* set, InputAction action, InputSource source)
{
    const InputSource* sources = set->sources[input_action_index(action)];
    for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
    {
        if (input_source_equal(sources[s], source))
        {
            return true;
        }
    }
    return false;
}

bool input_binding_takes_modifier(const InputBindingSet* set, InputAction action, InputSource source)
{
    if (source.type != InputSourceType::key || !input_action_is_fired_hotkey(action) || action == InputAction::hotkey_game_focus)
    {
        return false;   // (GAME FOCUS's key is never the game's: the frontend takes it first)
    }
    InputAction plain = input_action_undone_by(action);
    if (plain != InputAction::count && has_source(set, plain, source))
    {
        return true;
    }
    for (uint32_t a = input_action_index(InputAction::pad_b); a < input_action_index(InputAction::ui_up); a++)
    {
        if (has_source(set, static_cast<InputAction>(a), source))
        {
            return true;
        }
    }
    return false;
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
        for (uint32_t t = 0; t < INPUT_SOURCES_PER_ACTION; t++)
        {
            if (input_source_equal(sources_a[s], sources_b[t]) && !undo_pair(a, b, sources_a[s]))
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
