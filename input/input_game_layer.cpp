// The input router's GAME layer: what a controller gives each port it is on
// (buttons with turbo, combos, macros, sticks, the cursor). Called by
// input_update (input_update.cpp); part of input_bindings.h.

#include "input_bindings.h"
#include "input_bindings_internal.h"

#include <cmath>

// ---------------------------------------------------------------------------
// Sticks
// ---------------------------------------------------------------------------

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

// ---------------------------------------------------------------------------
// Macros
// ---------------------------------------------------------------------------

// One frame of a macro on a port: starts when its input goes down, plays
// to the end (and again while held, if it repeats). Its buttons this frame.
// Plays left from another core or game are dropped first: ids repeat ("m1"
// in every core), so one playing as a game closed would go on in the next.
static uint16_t macro_step(const InputSystem* system, InputController* controller, uint32_t port, const InputMacro* macro,
                           bool down)
{
    for (size_t p = controller->macro_plays.size(); p > 0; p--)
    {
        const InputMacroPlay* old = &controller->macro_plays[p - 1];
        if (old->core != system->core_name || old->game != system->game_name)
        {
            controller->macro_plays.erase(controller->macro_plays.begin() + static_cast<long>(p - 1));
        }
    }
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
        fresh.core = system->core_name;
        fresh.game = system->game_name;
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

// ---------------------------------------------------------------------------
// Turbo
// ---------------------------------------------------------------------------

// `source`'s index among the `count` of `list`, or -1.
static int32_t find_source(const InputSource* list, size_t count, InputSource source)
{
    for (size_t i = 0; i < count; i++)
    {
        if (input_source_equal(list[i], source))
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
    int32_t at = find_source(controller->turbo_session.data(), controller->turbo_session.size(), source);
    return at >= 0 ? controller->turbo_session[static_cast<size_t>(at)].turbo : 0;
}

static InputTurboState* turbo_state(InputController* controller, uint32_t port, InputSource source)
{
    for (size_t i = 0; i < controller->turbo_states.size(); i++)
    {
        if (controller->turbo_states[i].port == port && input_source_equal(controller->turbo_states[i].source, source))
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
                if (input_source_equal(*row, source) && row->turbo > 0)
                {
                    row->turbo = turbo_step(row->turbo, faster);
                    changed = true;
                }
            }
        }
    }
    int32_t at = find_source(controller->turbo_session.data(), controller->turbo_session.size(), source);
    if (!changed && at >= 0)
    {
        InputSource* entry = &controller->turbo_session[static_cast<size_t>(at)];
        entry->turbo = turbo_step(entry->turbo, faster);
    }
    return changed;
}

// Keys and buttons of the RetroPad buttons, once each: TURBO
// BUTTON's toggles, and the turbo ones' phase and taps.
static void turbo_update(InputSystem* system, InputController* controller, uint32_t index, uint32_t play_port,
                         const InputDevice* device, const InputBindingSet* effective, bool turbo_held, uint64_t now_ms,
                         InputFrame* frame)
{
    InputSource seen[INPUT_PAD_BUTTON_COUNT * INPUT_SOURCES_PER_ACTION] = {};
    size_t seen_count = 0;
    for (uint32_t b = 0; b < INPUT_PAD_BUTTON_COUNT; b++)
    {
        for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
        {
            InputSource source = effective->sources[b][s];
            bool digital = source.type == InputSourceType::key || source.type == InputSourceType::button ||
                           source.type == InputSourceType::mouse;
            if (!digital || find_source(seen, seen_count, source) >= 0)
            {
                continue;
            }
            seen[seen_count] = source;
            seen_count++;
            bool down = input_source_value(device, source) >= PRESSED_THRESHOLD;
            int32_t toggled = find_source(controller->turbo_toggled.data(), controller->turbo_toggled.size(), source);
            if (toggled >= 0 && !down)
            {
                controller->turbo_toggled.erase(controller->turbo_toggled.begin() + toggled);
            }
            else if (turbo_held && down && toggled < 0)
            {
                // TURBO BUTTON + this: its turbo on / off for the session.
                int32_t at = find_source(controller->turbo_session.data(), controller->turbo_session.size(), source);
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

// ---------------------------------------------------------------------------
// Cursor
// ---------------------------------------------------------------------------

// A controller's part of a port's cursor this frame: a mouse's motion (and
// position, if it is the only mouse, or the pointer is free and it is the one
// that moved: outside a grab several are one to the system), the cursor actions (a stick: full
// push crosses the image in about a second, slower near the center), and the
// mouse / lightgun buttons.
static void cursor_step(const InputSystem* system, const InputController* controller, const InputDevice* device,
                        const InputBindingSet* effective, uint32_t mice, float view_width, uint32_t port, InputFrame* frame,
                        float* dx, float* dy, bool* absolute, float* ax, float* ay)
{
    if (device->kind == InputDeviceKind::mouse)
    {
        *dx += device->motion_x;
        *dy += device->motion_y;
        bool moved = device->motion_x != 0.0f || device->motion_y != 0.0f;
        bool placed = mice == 1 || (!system->settings.mouse_grabbed && moved);
        if (placed && device->has_position && system->view_width > 1.0f && system->view_height > 1.0f)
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

// ---------------------------------------------------------------------------
// Buttons
// ---------------------------------------------------------------------------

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

// A RetroPad device on a port: already the core's RetroPad (the remote app
// mapped it). What it held as it entered the layer (the START that joined)
// stays out until let go, as a bound pad's buttons do (held_buttons).
static void retropad_to_port(const InputController* controller, const InputDevice* device, uint32_t play_port,
                             InputFrameSums* sums, InputFrame* frame)
{
    uint16_t buttons = static_cast<uint16_t>(device->retropad_buttons | device->retropad_tapped);
    for (uint32_t b = 0; b < INPUT_PAD_BUTTON_COUNT; b++)
    {
        if (controller->held_at_switch[b])
        {
            buttons = static_cast<uint16_t>(buttons & ~(1u << b));
        }
    }
    frame->pad_buttons[play_port] = static_cast<uint16_t>(frame->pad_buttons[play_port] | buttons);
    for (int s = 0; s < 2; s++)
    {
        const int16_t* axes = device->retropad_analog[s];
        stick_keep_furthest(axes, &sums->stick_reach[play_port][s], frame->analog[play_port][s]);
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
                find_source(controller->turbo_toggled.data(), controller->turbo_toggled.size(), source) >= 0)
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

// Whether `source` is a control that was held as the controller entered its
// layer: bound to an action still in held_at_switch (the ACCEPT that closed
// the menu, the START that joined).
static bool source_held_at_switch(const InputController* controller, InputSource source)
{
    if (source.type == InputSourceType::none)
    {
        return false;
    }
    for (uint32_t a = 0; a < INPUT_ACTION_COUNT; a++)
    {
        if (controller->held_at_switch[a] && input_is_bound(&controller->bindings, static_cast<InputAction>(a), source))
        {
            return true;
        }
    }
    return false;
}

// Its combos (any of a combo's inputs presses all its buttons)
// and macros (an input plays its steps, a frame per update). An input held
// as the layer was entered waits until let go, as the buttons do.
static void combos_and_macros(const InputSystem* system, InputController* controller, uint32_t index, uint32_t play_port,
                              const InputDevice* device, uint16_t* buttons)
{
    const InputCoreProfile* profile = input_active_core_profile(system, index, play_port);
    for (size_t k = 0; profile != nullptr && k < profile->combos.size(); k++)
    {
        const InputComboBinding* binding = &profile->combos[k];
        const InputCombo* combo = input_combo(system, system->core_name.c_str(), binding->combo.c_str());
        const InputMacro* macro = input_macro(system, system->core_name.c_str(), binding->combo.c_str());
        InputSource sources[INPUT_SOURCES_PER_ACTION] = {};
        for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
        {
            if (!source_held_at_switch(controller, binding->sources[s]))
            {
                sources[s] = binding->sources[s];
            }
        }
        float value = combo != nullptr || macro != nullptr ? input_sources_value(sources, device) : 0.0f;
        bool down = value >= PRESSED_THRESHOLD;
        uint16_t adds = 0;
        if (combo != nullptr && down)
        {
            adds = combo->buttons;
        }
        if (macro != nullptr)
        {
            adds = macro_step(system, controller, play_port, macro, down);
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

// ---------------------------------------------------------------------------
// The GAME layer
// ---------------------------------------------------------------------------

// The GAME layer: the RetroPad of each port it is on: the controller's
// bindings for the running core and the port's device (its own, unless a
// custom core profile), together with the port's other members.
void input_game_layer(InputSystem* system, InputController* controller, uint32_t index, const InputDevice* device,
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
            retropad_to_port(controller, device, play_port, sums, frame);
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
