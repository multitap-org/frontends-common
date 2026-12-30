// The input router's frame (input_update): reading actions, the hotkey
// modifier, the layers, the HOTKEY and INTERFACE layers, the cursors' end of
// frame. The GAME layer is in input_game_layer.cpp, ports in input_ports.cpp
// (part of input_bindings.h; the rest: input_bindings.cpp).

#include "input_bindings.h"
#include "input_bindings_internal.h"

// HOLD: how long the modifier must be held before the HOTKEY layer is on
// (unless a hotkey is pressed with it).
constexpr uint64_t HOTKEY_BLOCK_DELAY_MS = 80;
// ONE HOTKEY / STAYS ON: two presses of the modifier this close turn it on;
// ONE HOTKEY turns itself off after this long without a hotkey.
constexpr uint64_t DOUBLE_TAP_MS = 300;
constexpr uint64_t ARMED_TIMEOUT_MS = 3000;

// ---------------------------------------------------------------------------
// Reading actions
// ---------------------------------------------------------------------------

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
    case InputAction::ui_alternate:  return static_cast<uint16_t>(pad_bit(InputAction::pad_y) | pad_bit(InputAction::pad_start));
    case InputAction::ui_reset:      return pad_bit(InputAction::pad_x);
    default:                         return 0;
    }
}

static float action_value(const InputController* controller, const InputDevice* device, InputAction action)
{
    if (device->retropad)
    {
        // A RetroPad device has no bindings: its RetroPad buttons are its
        // own (START joins a port), and the interface's (retropad_ui_mask);
        // no hotkeys. (A game-only one, a remote pad's default, doesn't drive
        // the interface.)
        uint32_t index = input_action_index(action);
        uint16_t buttons = static_cast<uint16_t>(device->retropad_buttons | device->retropad_tapped);
        uint16_t mask = index < INPUT_PAD_BUTTON_COUNT ? static_cast<uint16_t>(1u << index) : retropad_ui_mask(action);
        return (buttons & mask) != 0 ? 1.0f : 0.0f;
    }
    return input_binding_value(&controller->bindings, device, action);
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

// ---------------------------------------------------------------------------
// Hotkeys
// ---------------------------------------------------------------------------

// The hotkeys a game-only (remote) device may use: the ones that act on the
// game. Not MENU / QUICK MENU (they open an interface it can't drive, and
// pause the game for everyone) nor GRAB MOUSE (this machine's mouse).
static bool game_only_hotkey(InputAction action)
{
    return action == InputAction::hotkey_save_state || action == InputAction::hotkey_load_state ||
           action == InputAction::hotkey_undo_save_state || action == InputAction::hotkey_undo_load_state ||
           action == InputAction::hotkey_slot_previous || action == InputAction::hotkey_slot_next ||
           action == InputAction::hotkey_fast_forward || action == InputAction::hotkey_slow_motion;
}

// A source that is also one of the controller's actions from `first` to
// `last`: its interface keys (Escape is both MENU and BACK by default; with
// keyboard_hotkeys_free the interface keeps it) or its game keys (Enter is
// both PAUSE and START: in the game, PAUSE takes the modifier).
static bool source_shared(const InputController* controller, InputSource source, InputAction first, InputAction last)
{
    for (uint32_t a = input_action_index(first); a <= input_action_index(last); a++)
    {
        const InputSource* other = controller->bindings.sources[a];
        for (uint32_t t = 0; t < INPUT_SOURCES_PER_ACTION; t++)
        {
            if (input_source_equal(source, other[t]))
            {
                return true;
            }
        }
    }
    return false;
}

// The hotkey held by one of its keys that isn't shared so (a MENU on Escape
// and F1 fires with F1 while Escape stays BACK). Each key is judged alone: one shared key
// doesn't take the hotkey's other keys away.
static bool held_by_own_source(const InputController* controller, const InputDevice* device, InputAction hotkey,
                               InputAction first, InputAction last)
{
    const InputSource* sources = controller->bindings.sources[input_action_index(hotkey)];
    for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
    {
        if (sources[s].type != InputSourceType::none && !source_shared(controller, sources[s], first, last) &&
            input_source_value(device, sources[s]) >= PRESSED_THRESHOLD)
        {
            return true;
        }
    }
    return false;
}

// The modifier, by the controller's mode (the keyboard's: always HOLD): is
// the HOTKEY layer on?
static bool modifier_active(InputController* controller, bool keyboard, const bool* held, const bool* pressed,
                            uint64_t now_ms)
{
    InputHotkeyMode mode = keyboard ? InputHotkeyMode::hold : controller->hotkey_mode;
    uint32_t modifier = input_action_index(InputAction::hotkey_enable);
    if (pressed[modifier])
    {
        controller->modifier_down_ms = now_ms;
        controller->modifier_used = false;
    }
    if (mode == InputHotkeyMode::hold)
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
            controller->modifier_on = mode == InputHotkeyMode::stays_on ? !controller->modifier_on : true;
            controller->modifier_on_ms = now_ms;
            controller->modifier_tap_ms = 0;
        }
        else
        {
            controller->modifier_tap_ms = now_ms;
        }
    }
    if (mode == InputHotkeyMode::one_hotkey && controller->modifier_on &&
        now_ms - controller->modifier_on_ms > ARMED_TIMEOUT_MS)
    {
        controller->modifier_on = false;
    }
    return controller->modifier_on;
}

// ---------------------------------------------------------------------------
// Layers
// ---------------------------------------------------------------------------

// The layer: HOTKEY > INTERFACE > GAME. Hotkeys and the interface are
// the GUI's and the keyboard's. A game-only device (remote) never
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

// What puts a device on a port, now (`count`: nothing): START; the keyboard's
// only while the game has the input (Enter picks things in the menus); a
// mouse's click, on the game's picture, or anywhere while the frontend has the
// mice grabbed, in the menus too (Andrés, 2026-12-27: "un clic cualquiera en
// cualquier momento"): each is known by itself then.
static InputAction join_action(const InputSystem* system, const InputDevice* device)
{
    if (device->kind == InputDeviceKind::gamepad)
    {
        return InputAction::pad_start;
    }
    if (device->kind == InputDeviceKind::mouse && system->settings.mouse_grabbed)
    {
        return InputAction::mouse_left;
    }
    if (system->settings.ui_active)
    {
        return InputAction::count;
    }
    if (device->kind == InputDeviceKind::keyboard)
    {
        return InputAction::pad_start;
    }
    bool on_picture = system->view_width > 1.0f && system->view_height > 1.0f;
    if (on_picture && device->has_position)
    {
        float x = device->position_x - system->view_x;
        float y = device->position_y - system->view_y;
        on_picture = x >= 0.0f && y >= 0.0f && x < system->view_width && y < system->view_height;
    }
    return on_picture ? InputAction::mouse_left : InputAction::count;
}

// The controller in `layer` this frame: what it held from before stays out
// (held and pressed false) until let go. `join`: what joins it (join_action).
static void enter_layer(InputController* controller, uint32_t index, bool keyboard, InputLayer layer, const InputFrame* frame,
                        InputAction join, bool* held, bool* pressed)
{
    uint32_t start = input_action_index(join);
    bool joined_now = frame->joined_controller == static_cast<int32_t>(index);   // (`join` is an action then)
    if (layer != controller->layer)
    {
        // What's held as it enters a layer stays out of it until let go:
        // all of it coming from another layer, only the START that joined
        // when it comes in from nothing (and what was already kept out
        // there: a START that joined with the menus up, the game coming
        // back before it was let go). Into HOTKEY: what a gamepad held for
        // the game (R2 there isn't FAST FORWARD), but not the modifier nor
        // what's pressed right now; nothing of the keyboard's, whose keys are
        // the same action with Shift or without.
        // (After binding or mapping, as from a layer: the control just
        // bound may still be held, and mustn't act, e.g. close the window.)
        bool from_layer = controller->layer != InputLayer::none || controller->paused;
        controller->paused = false;
        for (uint32_t a = 0; a < INPUT_ACTION_COUNT; a++)
        {
            bool joined_start = joined_now && a == start;
            bool hold = from_layer || joined_start || controller->held_at_switch[a];
            if (layer == InputLayer::hotkey)
            {
                hold = !keyboard && !pressed[a] && a != input_action_index(InputAction::hotkey_enable);
            }
            controller->held_at_switch[a] = hold && held[a];
        }
        controller->layer = layer;
    }
    // The press that joined a port never reaches the game: out until let
    // go, also when it joined in no layer (the menus up, a pad that doesn't
    // drive them) and the game comes back while it's still held. One rule
    // for every pad, local or remote (Andrés, 2026-12-17).
    if (joined_now && layer == InputLayer::none && held[start])
    {
        controller->held_at_switch[start] = true;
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

// An action and its undo on one key of the keyboard: alone, the action; with
// the modifier, the undo. Is this one the other's turn?
static bool gives_way(const InputController* controller, const InputDevice* device, InputAction hotkey, bool modifier)
{
    InputAction other = modifier ? input_action_undo_of(hotkey) : input_action_undone_by(hotkey);
    return other != InputAction::count && !held_by_own_source(controller, device, hotkey, other, other);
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
        if (keyboard && gives_way(controller, device, static_cast<InputAction>(a), true))
        {
            continue;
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
        if (!keyboard && controller->hotkey_mode == InputHotkeyMode::one_hotkey)
        {
            controller->modifier_on = false;   // one hotkey, then back
        }
    }
}

// The INTERFACE layer: its actions, and the keyboard's hotkeys where they are free.
static void layer_interface(const InputSystem* system, const InputController* controller, uint32_t index,
                            const InputDevice* device, bool keyboard, const bool* held, const bool* pressed, InputFrame* frame)
{
    uint32_t modifier = input_action_index(InputAction::hotkey_enable);
    for (uint32_t a = input_action_index(InputAction::ui_up); a <= input_action_index(InputAction::ui_reset); a++)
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
    // allows it (FULLSCREEN, MOUSE GRAB, NEXT THEME and HELP always); never a key the interface uses.
    if (keyboard && !system->suspended)
    {
        for (uint32_t a = modifier + 1; a < INPUT_ACTION_COUNT; a++)
        {
            InputAction hotkey = static_cast<InputAction>(a);
            bool always = hotkey == InputAction::hotkey_fullscreen || hotkey == InputAction::hotkey_grab_mouse ||
                          hotkey == InputAction::hotkey_next_theme || hotkey == InputAction::hotkey_help;
            if (!system->settings.keyboard_hotkeys_free && !always)
            {
                continue;
            }
            if (!held_by_own_source(controller, device, hotkey, InputAction::ui_up, InputAction::ui_reset) ||
                gives_way(controller, device, hotkey, false))
            {
                continue;
            }
            frame->held[a] = frame->held[a] || held[a];
            frame->pressed[a] = frame->pressed[a] || pressed[a];
            frame->keyboard_pressed[a] = frame->keyboard_pressed[a] || pressed[a];
        }
    }
}

// The keyboard in the game (or joined to nothing), without GAME FOCUS: its
// hotkeys fire by themselves, except one whose key is also one of its game
// keys (PAUSE on Enter, START: that one takes the modifier).
static void keyboard_direct_hotkeys(const InputController* controller, const InputDevice* device, const bool* held,
                                    const bool* pressed, InputFrame* frame)
{
    uint32_t modifier = input_action_index(InputAction::hotkey_enable);
    for (uint32_t a = modifier + 1; a < INPUT_ACTION_COUNT; a++)
    {
        InputAction hotkey = static_cast<InputAction>(a);
        if (!input_action_is_fired_hotkey(hotkey) ||
            !held_by_own_source(controller, device, hotkey, InputAction::pad_b,
                                static_cast<InputAction>(input_action_index(InputAction::ui_up) - 1)) ||
            gives_way(controller, device, hotkey, false))
        {
            continue;
        }
        frame->held[a] = frame->held[a] || held[a];
        frame->pressed[a] = frame->pressed[a] || pressed[a];
        frame->keyboard_pressed[a] = frame->keyboard_pressed[a] || pressed[a];
    }
}

// ---------------------------------------------------------------------------
// Cursors
// ---------------------------------------------------------------------------

// The cursors: placed by a mouse with a place on the window, else moved; kept on the image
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
            const InputCursorArea* area = &system->cursor_area[p];
            system->cursor_x[p] = x < area->left ? area->left : (x > area->right ? area->right : x);
            system->cursor_y[p] = y < area->top ? area->top : (y > area->bottom ? area->bottom : y);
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

// ---------------------------------------------------------------------------
// One frame
// ---------------------------------------------------------------------------

void input_update(InputSystem* system, uint64_t now_ms, InputFrame* frame)
{
    *frame = InputFrame{};

    // Another game or core (or none): TURBO BUTTON's turbos were the last one's.
    if (system->turbo_core != system->core_name || system->turbo_game != system->game_name)
    {
        input_ports_forget_turbos(system);
        system->turbo_core = system->core_name;
        system->turbo_game = system->game_name;
    }
    input_ports_follow_devices(system, frame);
    input_devices_note_activity(&system->devices, now_ms);

    // GUI is never left without a gamepad: with none connected in it, the
    // next gamepad used joins (the first one, at the start).
    bool gui_there = input_gui_count(system) > 0;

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
        bool others = system->suspended && system->suspended_one;   // only one device is suspended
        if (system->capture.active || (system->suspended && (!others || device->id == system->suspended_device)))
        {
            controller->layer = InputLayer::none;
            controller->paused = true;
            continue;
        }

        // Joining (a gamepad any time: in the UI or in a game).
        bool keyboard = device->kind == InputDeviceKind::keyboard;
        int32_t port = input_controller_port(system, index);
        InputAction join = join_action(system, device);
        if (!others && port == INPUT_NO_PORT && !controller->disabled && join != InputAction::count && pressed[input_action_index(join)])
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

        if (!gui_there && input_gui_eligible(system, index))
        {
            bool used = false;
            for (uint32_t a = 0; a < INPUT_ACTION_COUNT; a++)
            {
                used = used || pressed[a];
            }
            if (used)
            {
                controller->gui = true;
                gui_there = true;
            }
        }

        bool local = !device->game_only;
        bool gui = input_controller_drives_ui(system, index);   // (the keyboard and the touch pad: always)
        bool focus = keyboard && system->settings.keyboard_game_focus;   // GAME FOCUS: no hotkey at all
        // A remote pad's game hotkeys stay port 1's (it is never in GUI).
        bool hotkey_seat = local ? gui : on_port1;
        bool hotkeys = !others && !focus && hotkey_seat && modifier_active(controller, keyboard, held, pressed, now_ms);
        bool drives_ui = local && (gui || others);
        InputLayer layer = pick_layer(system, hotkeys, drives_ui, joined);
        if (others)
        {
            layer = drives_ui ? InputLayer::interface : InputLayer::none;
        }
        enter_layer(controller, index, keyboard, layer, frame, join, held, pressed);
        uint32_t modifier = input_action_index(InputAction::hotkey_enable);

        switch (layer)
        {
        case InputLayer::hotkey:
            layer_hotkey(controller, index, device, keyboard, local, held, pressed, frame);
            break;
        case InputLayer::interface:
            layer_interface(system, controller, index, device, keyboard, held, pressed, frame);
            break;
        case InputLayer::game:
            input_game_layer(system, controller, index, device, now_ms, &sums, frame);
            break;
        case InputLayer::none:
            break;
        }
        if (keyboard && !others && !focus && !system->settings.ui_active &&
            (layer == InputLayer::game || layer == InputLayer::none))
        {
            keyboard_direct_hotkeys(controller, device, held, pressed, frame);
        }

        // SELECT held by itself on a GUI gamepad (the UI may use it: hold to go back).
        if (!others && local && !keyboard && gui && controller->held_last[modifier] && !controller->modifier_used)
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
