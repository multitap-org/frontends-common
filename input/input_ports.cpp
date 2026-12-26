// The input router's ports: who is on which, joining with START, leaving,
// seating on port 1, devices leaving and coming back (part of
// input_bindings.h; the rest: input_bindings.cpp).

#include "input_bindings.h"
#include "input_bindings_internal.h"

// A controller's device (nullptr: no such controller, or its device is unknown).
static const InputDevice* controller_device(const InputSystem* system, uint32_t controller)
{
    if (controller >= system->controllers.size())
    {
        return nullptr;
    }
    return input_devices_find_const(&system->devices, system->controllers[controller].device_id);
}

// ---------------------------------------------------------------------------
// Members
// ---------------------------------------------------------------------------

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

void input_port_add(InputSystem* system, uint32_t port, uint32_t controller)
{
    if (port < INPUT_PORT_COUNT && controller < system->controllers.size() && !input_port_has(system, port, controller))
    {
        system->ports[port].push_back(controller);
    }
    if (port < INPUT_PORT_COUNT && controller < system->controllers.size())
    {
        system->controllers[controller].disabled = false;   // on a port again: START joins it as before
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

void input_swap_ports(InputSystem* system, uint32_t a, uint32_t b)
{
    if (a < INPUT_PORT_COUNT && b < INPUT_PORT_COUNT)
    {
        system->ports[a].swap(system->ports[b]);
    }
}

// ---------------------------------------------------------------------------
// Joining and leaving
// ---------------------------------------------------------------------------

static bool is_keyboard(const InputSystem* system, uint32_t controller)
{
    const InputDevice* device = controller_device(system, controller);
    return device != nullptr && device->kind == InputDeviceKind::keyboard;
}

// The keyboard's first player (the one keyboard_shares_port1 puts on port 1), or -1.
static int32_t keyboard_player(const InputSystem* system)
{
    for (size_t c = 0; c < system->controllers.size(); c++)
    {
        if (is_keyboard(system, static_cast<uint32_t>(c)))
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
        const InputDevice* device = controller_device(system, static_cast<uint32_t>(c));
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
    const InputDevice* device = controller_device(system, controller);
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

int32_t input_ports_next_free(const InputSystem* system, uint32_t from)
{
    for (uint32_t p = from; p < INPUT_PORT_COUNT; p++)
    {
        if (port_free(system, p))
        {
            return static_cast<int32_t>(p);
        }
    }
    return INPUT_NO_PORT;
}

// START: the first free port, if it is on none (from the device's
// join_from; join_beside: that port itself). INPUT_NO_PORT if none was free.
int32_t input_ports_join_free(InputSystem* system, uint32_t controller)
{
    if (input_controller_port(system, controller) != INPUT_NO_PORT)
    {
        return INPUT_NO_PORT;
    }
    const InputDevice* device = controller_device(system, controller);
    uint32_t from = device != nullptr ? device->join_from : 0;
    if (device != nullptr && device->join_beside && from < INPUT_PORT_COUNT)
    {
        system->ports[from].push_back(controller);
        return static_cast<int32_t>(from);
    }
    int32_t port = input_ports_next_free(system, from);
    if (port != INPUT_NO_PORT)
    {
        system->ports[static_cast<uint32_t>(port)].push_back(controller);
    }
    return port;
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

void input_controller_disable(InputSystem* system, uint32_t controller)
{
    if (controller >= system->controllers.size())
    {
        return;
    }
    input_leave(system, controller);
    system->controllers[controller].disabled = true;
}

// What TURBO BUTTON turned on, on every controller. A button still held from
// that press stays in turbo_toggled until let go: it doesn't turn it on again.
void input_ports_forget_turbos(InputSystem* system)
{
    for (size_t c = 0; c < system->controllers.size(); c++)
    {
        system->controllers[c].turbo_session.clear();
        system->controllers[c].turbo_states.clear();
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
        system->controllers[c].turbo_toggled.clear();
        system->controllers[c].macro_plays.clear();   // a new game: no macro left playing
    }
    input_ports_forget_turbos(system);
}

// ---------------------------------------------------------------------------
// Each frame (input_update)
// ---------------------------------------------------------------------------

// The keyboard, the first mouse and the devices that share port 1 put on it.
void input_ports_seat(InputSystem* system)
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
void input_ports_follow_devices(InputSystem* system, InputFrame* frame)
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

// ---------------------------------------------------------------------------
// GUI: who drives the UI
// ---------------------------------------------------------------------------

bool input_gui_eligible(const InputSystem* system, uint32_t controller)
{
    const InputDevice* device = controller_device(system, controller);
    return device != nullptr && device->kind == InputDeviceKind::gamepad && !device->shares_port1 && !device->game_only;
}

bool input_controller_in_gui(const InputSystem* system, uint32_t controller)
{
    const InputDevice* device = controller_device(system, controller);
    return input_gui_eligible(system, controller) && device->connected && system->controllers[controller].gui;
}

bool input_controller_drives_ui(const InputSystem* system, uint32_t controller)
{
    const InputDevice* device = controller_device(system, controller);
    if (device == nullptr || !device->connected || device->game_only)
    {
        return false;
    }
    bool always = device->kind == InputDeviceKind::keyboard || device->shares_port1;
    return always || input_controller_in_gui(system, controller);
}

uint32_t input_gui_count(const InputSystem* system)
{
    uint32_t count = 0;
    for (size_t c = 0; c < system->controllers.size(); c++)
    {
        count += input_controller_in_gui(system, static_cast<uint32_t>(c)) ? 1u : 0u;
    }
    return count;
}

bool input_gui_set(InputSystem* system, uint32_t controller, bool in)
{
    if (!input_gui_eligible(system, controller) || system->controllers[controller].gui == in)
    {
        return false;
    }
    // Never the last one out: the UI would have no gamepad left.
    if (!in && input_controller_in_gui(system, controller) && input_gui_count(system) <= 1)
    {
        return false;
    }
    system->controllers[controller].gui = in;
    return true;
}
