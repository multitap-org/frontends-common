// The input router's ports: who is on which, joining with START, leaving,
// devices leaving and coming back (part of
// input_bindings.h; the rest: input_bindings.cpp).

#include "input_bindings.h"
#include "input_bindings_internal.h"

#include <algorithm>

// A controller's device (nullptr: no such controller, or its device is unknown).
static const InputDevice* controller_device(const InputSystem* system, uint32_t controller)
{
    if (controller >= system->controllers.size())
    {
        return nullptr;
    }
    return input_devices_find_const(&system->devices, system->controllers[controller].device_id);
}

static bool controller_connected(const InputSystem* system, uint32_t controller)
{
    const InputDevice* device = controller_device(system, controller);
    return device != nullptr && device->connected;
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

// The keyboard's first player, while it shares port 1 (keyboard_shares_port1).
static bool sharing_keyboard(const InputSystem* system, uint32_t controller)
{
    const InputDevice* device = controller_device(system, controller);
    return system->settings.keyboard_shares_port1 && device != nullptr && device->kind == InputDeviceKind::keyboard &&
           input_first_controller(system, device->id) == static_cast<int32_t>(controller);
}

// Where the first player here plays: port 1, or the only one that is ours.
static uint32_t first_port(const InputSystem* system)
{
    return system->only_port != INPUT_NO_PORT ? static_cast<uint32_t>(system->only_port) : 0u;
}

// Free for START: nobody on it but mice (each goes with whoever plays there),
// devices put aside and, on port 1, the keyboard that shares it.
static bool port_free(const InputSystem* system, uint32_t port)
{
    if (system->only_port != INPUT_NO_PORT && port != first_port(system))
    {
        return false;   // another device's player
    }
    const std::vector<uint32_t>* members = &system->ports[port];
    for (size_t m = 0; m < members->size(); m++)
    {
        const InputDevice* device = controller_device(system, (*members)[m]);
        bool leaves_it_free = device != nullptr && (device->kind == InputDeviceKind::mouse || device->aside ||
                                                    (port == first_port(system) && sharing_keyboard(system, (*members)[m])));
        if (!leaves_it_free)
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

// START (a mouse: its click): the first free port, if it is on none (from the
// device's join_from; join_beside, a mouse and the sharing keyboard: that port itself).
// INPUT_NO_PORT if none was free.
int32_t input_ports_join_free(InputSystem* system, uint32_t controller)
{
    if (input_controller_port(system, controller) != INPUT_NO_PORT)
    {
        return INPUT_NO_PORT;
    }
    const InputDevice* device = controller_device(system, controller);
    uint32_t from = device != nullptr ? device->join_from : 0;
    bool     sharing = sharing_keyboard(system, controller);
    if (device != nullptr && device->kind == InputDeviceKind::keyboard && system->settings.keyboard_shares_port1 && !sharing)
    {
        from = std::max(from, 1u);   // a split keyboard's other player: port 1 is the first one's
    }
    if (system->only_port != INPUT_NO_PORT)
    {
        from = first_port(system);
    }
    if (device != nullptr && (device->join_beside || device->kind == InputDeviceKind::mouse || sharing) && from < INPUT_PORT_COUNT)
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

void input_ports_only(InputSystem* system, int32_t port)
{
    if (port == system->only_port || port >= static_cast<int32_t>(INPUT_PORT_COUNT))
    {
        return;
    }
    if (system->only_port == INPUT_NO_PORT)
    {
        std::vector<uint32_t> players = system->ports[0];
        for (size_t c = 0; c < system->controllers.size(); c++)
        {
            uint32_t index = static_cast<uint32_t>(c);
            for (uint32_t p = 0; p < INPUT_PORT_COUNT; p++)
            {
                // One that is away has its place in last_ports only.
                InputController* controller = &system->controllers[c];
                controller->own_ports[p] = input_port_has(system, p, index) || controller->last_ports[p];
                controller->last_ports[p] = false;
            }
            input_leave(system, index);
        }
        system->only_port = port;
        system->ports[port] = players;
        return;
    }
    std::vector<uint32_t> players = system->ports[system->only_port];
    system->ports[system->only_port].clear();
    system->only_port = port;
    if (port != INPUT_NO_PORT)
    {
        system->ports[port] = players;
        return;
    }
    for (size_t c = 0; c < system->controllers.size(); c++)
    {
        InputController* controller = &system->controllers[c];
        bool connected = controller_connected(system, static_cast<uint32_t>(c));
        for (uint32_t p = 0; p < INPUT_PORT_COUNT; p++)
        {
            bool own = controller->own_ports[p] && !controller->disabled;
            if (own && connected)
            {
                input_port_add(system, p, static_cast<uint32_t>(c));
            }
            controller->own_ports[p] = false;
            controller->last_ports[p] = own && !connected;   // away: back there when it returns
        }
    }
    for (size_t m = 0; m < players.size(); m++)
    {
        if (controller_connected(system, players[m]))
        {
            input_ports_join_free(system, players[m]);   // (nothing for one that is on a port again)
        }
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
            system->controllers[c].own_ports[p] = false;
        }
    }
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
                    input_port_add(system, system->only_port != INPUT_NO_PORT ? first_port(system) : p, index);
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
    return device != nullptr && device->kind == InputDeviceKind::gamepad && !device->screen_pad && !device->game_only;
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
    bool always = device->kind == InputDeviceKind::keyboard || device->screen_pad;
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
