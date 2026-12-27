// Remote pads (net_input packets from network peers) into the input router.

#include "input_net.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "host_log.h"

static void set_retropad(InputSystem* system, uint32_t id, bool retropad)
{
    InputDevice* device = input_devices_find(&system->devices, id);
    if (device != nullptr && device->retropad != retropad)
    {
        input_devices_release_all(&system->devices, id);   // nothing stays held across the switch
        device->retropad = retropad;
    }
}

static uint32_t pad_device(InputNet* net, InputSystem* system, uint32_t peer, uint8_t pad, const uint8_t* key,
                           const char* name, bool retropad)
{
    InputNetPad* entry = &net->pads[peer][pad];
    if (entry->active)
    {
        const InputDevice* device = input_devices_find_const(&system->devices, entry->device);
        if (device != nullptr && device->retropad != retropad)
        {
            entry->last_frame = 0;   // the other kind of packet has its own counter
        }
        set_retropad(system, entry->device, retropad);
        return entry->device;
    }
    char guid[48];
    std::snprintf(guid, sizeof(guid), "net:%02x%02x%02x%02x%02x%02x%02x%02x:%u", key[0], key[1], key[2], key[3], key[4],
                  key[5], key[6], key[7], static_cast<unsigned>(pad));
    char label[96];
    if (pad == 0)
    {
        std::snprintf(label, sizeof(label), "%s", name);
    }
    else
    {
        std::snprintf(label, sizeof(label), "%s %u", name, static_cast<unsigned>(pad + 1));
    }
    entry->device = input_devices_add(&system->devices, InputDeviceKind::gamepad, guid, label);
    InputDevice* device = input_devices_find(&system->devices, entry->device);
    if (device != nullptr)
    {
        device->game_only = !net->join[peer].interface;   // plays (and the game's hotkeys); the menus only if let
        device->game_hotkeys = net->hotkeys[peer];
        device->join_from = net->join[peer].from;
        device->join_beside = net->join[peer].beside;
        // Never "looks fake": a phone's stick may be held at an edge when its
        // first state arrives, which the router would take for a stuck receiver.
        device->ignore = InputIgnore::no;
    }
    entry->active = true;
    entry->last_frame = 0;
    set_retropad(system, entry->device, retropad);
    input_add_controllers_for_device(system, entry->device);
    host_log(LogLevel::info, "Network: pad \"%s\" (%s) plugged in", label, guid);
    return entry->device;
}

static void apply(InputSystem* system, uint32_t device, const NetPadState* state)
{
    for (uint32_t b = 0; b < INPUT_BUTTON_COUNT; b++)
    {
        input_devices_set_code(&system->devices, device, b, (state->buttons & (1u << b)) != 0);
    }
    for (uint32_t a = 0; a < NET_INPUT_AXES && a < INPUT_AXIS_COUNT; a++)
    {
        input_devices_set_axis(&system->devices, device, static_cast<InputAxis>(a),
                               static_cast<float>(state->axes[a]) / 32767.0f);
    }
}

// A counter that goes back by more than this is a sender that started over
// (or a hostile value), not a late packet. A late or repeated state is at most
// a few packets old; 256 frames is several seconds.
constexpr int32_t NET_FRAME_RESTART_WINDOW = 256;

// Is `frame` newer than `last`? The signed difference copes with the counter
// wrapping; a big step back counts as a restart so the pad cannot stay
// frozen on one huge value (an unsigned compare would drop everything after
// frame 0xFFFFFFFF, or after the sender restarted its counter).
static bool frame_is_new(uint32_t last, uint32_t frame)
{
    int32_t difference = static_cast<int32_t>(frame - last);
    return difference > 0 || difference < -NET_FRAME_RESTART_WINDOW;
}

// Oldest first, only what's new, as the pads' states.
static void pointer_receive(InputNetPointer* pointer, const NetPointerState* states, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++)
    {
        const NetPointerState* state = &states[i];
        if (!frame_is_new(pointer->now.frame, state->frame))
        {
            continue;
        }
        // A finger that lands somewhere else didn't move there.
        if (state->on && pointer->now.on)
        {
            pointer->motion_x += static_cast<float>(state->x - pointer->now.x) / 65534.0f;
            pointer->motion_y += static_cast<float>(state->y - pointer->now.y) / 65534.0f;
        }
        uint16_t pressed = static_cast<uint16_t>(state->buttons & ~pointer->now.buttons);
        if (pressed != 0)
        {
            pointer->tapped = static_cast<uint16_t>(pointer->tapped | pressed);
            pointer->tap = *state;
        }
        pointer->now = *state;
    }
}

// The whole pixels moved; the rest waits (a slow mouse adds up).
static int16_t take_motion(float* pictures, uint32_t size)
{
    float pixels = std::clamp(std::trunc(*pictures * static_cast<float>(size)), -32767.0f, 32767.0f);
    if (size > 0)
    {
        *pictures -= pixels / static_cast<float>(size);
    }
    return static_cast<int16_t>(pixels);
}

bool input_net_take_pointer(InputNet* net, uint32_t peer, uint32_t width, uint32_t height, InputNetCursor* cursor)
{
    *cursor = InputNetCursor{};
    if (peer >= NET_MAX_PEERS)
    {
        return false;
    }
    InputNetPointer* pointer = &net->pointers[peer];
    bool on = pointer->now.on || pointer->tapped != 0;
    if (on)
    {
        const NetPointerState* place = pointer->now.on ? &pointer->now : &pointer->tap;
        cursor->x = place->x;
        cursor->y = place->y;
        cursor->buttons = static_cast<uint16_t>(pointer->now.buttons | pointer->tapped);
        cursor->dx = take_motion(&pointer->motion_x, width);
        cursor->dy = take_motion(&pointer->motion_y, height);
    }
    else
    {
        pointer->motion_x = 0.0f;
        pointer->motion_y = 0.0f;
    }
    pointer->tapped = 0;
    return on;
}

void input_net_receive(InputNet* net, InputSystem* system, uint32_t peer, const uint8_t* key, const char* name,
                       const uint8_t* data, size_t size)
{
    if (peer < NET_MAX_PEERS && net->silent[peer])
    {
        input_net_set_silent(net, system, peer, false);   // a state from it: heard again
    }
    uint32_t count = 0;
    NetPointerState pointer[NET_INPUT_HISTORY];
    if (peer < NET_MAX_PEERS && net_input_read_pointer(data, size, pointer, &count))
    {
        pointer_receive(&net->pointers[peer], pointer, count);
        return;
    }
    uint8_t pad = 0;
    NetPadState states[NET_INPUT_HISTORY];
    NetRetroPadState retropads[NET_INPUT_HISTORY];
    if (peer < NET_MAX_PEERS && net_input_read_retropad(data, size, &pad, retropads, &count))
    {
        uint32_t device = pad_device(net, system, peer, pad, key, name, true);
        InputNetPad* entry = &net->pads[peer][pad];
        for (uint32_t i = 0; i < count; i++)
        {
            if (frame_is_new(entry->last_frame, retropads[i].frame))
            {
                input_devices_set_retropad(&system->devices, device, retropads[i].buttons, retropads[i].analog);
                entry->last_frame = retropads[i].frame;
            }
        }
        return;
    }
    if (peer >= NET_MAX_PEERS || !net_input_read(data, size, &pad, states, &count))
    {
        return;
    }
    uint32_t device = pad_device(net, system, peer, pad, key, name, false);
    InputNetPad* entry = &net->pads[peer][pad];
    // Oldest first, only what's new: a press and release that came in one
    // packet (the one before it was lost) both happen, and the router counts
    // the tap.
    for (uint32_t i = 0; i < count; i++)
    {
        if (frame_is_new(entry->last_frame, states[i].frame))
        {
            apply(system, device, &states[i]);
            entry->last_frame = states[i].frame;
        }
    }
}

void input_net_set_hotkeys(InputNet* net, InputSystem* system, uint32_t peer, bool allowed)
{
    if (peer >= NET_MAX_PEERS || net->hotkeys[peer] == allowed)
    {
        return;
    }
    net->hotkeys[peer] = allowed;
    for (uint32_t pad = 0; pad < NET_INPUT_MAX_PADS; pad++)
    {
        if (net->pads[peer][pad].active)
        {
            InputDevice* device = input_devices_find(&system->devices, net->pads[peer][pad].device);
            if (device != nullptr)
            {
                device->game_hotkeys = allowed;
            }
        }
    }
}

int32_t input_net_peer_port(const InputNet* net, const InputSystem* system, uint32_t peer)
{
    if (peer >= NET_MAX_PEERS)
    {
        return INPUT_NO_PORT;
    }
    for (uint32_t pad = 0; pad < NET_INPUT_MAX_PADS; pad++)
    {
        const InputNetPad* entry = &net->pads[peer][pad];
        if (!entry->active)
        {
            continue;
        }
        int32_t controller = input_first_controller(system, entry->device);
        if (controller < 0)
        {
            continue;
        }
        int32_t port = input_controller_port(system, static_cast<uint32_t>(controller));
        if (port != INPUT_NO_PORT)
        {
            return port;
        }
    }
    return INPUT_NO_PORT;
}

uint32_t input_net_peer_frame(const InputNet* net, uint32_t peer)
{
    return peer < NET_MAX_PEERS && net->pads[peer][0].active ? net->pads[peer][0].last_frame : 0;
}

void input_net_set_join(InputNet* net, InputSystem* system, uint32_t peer, const InputNetJoin* join)
{
    if (peer >= NET_MAX_PEERS)
    {
        return;
    }
    InputNetJoin* now = &net->join[peer];
    if (now->from == join->from && now->beside == join->beside && now->interface == join->interface)
    {
        return;
    }
    *now = *join;
    for (uint32_t pad = 0; pad < NET_INPUT_MAX_PADS; pad++)
    {
        if (!net->pads[peer][pad].active)
        {
            continue;
        }
        InputDevice* device = input_devices_find(&system->devices, net->pads[peer][pad].device);
        if (device != nullptr)
        {
            device->game_only = !join->interface;
            device->join_from = join->from;
            device->join_beside = join->beside;
        }
    }
}

void input_net_set_silent(InputNet* net, InputSystem* system, uint32_t peer, bool silent)
{
    if (peer >= NET_MAX_PEERS || net->silent[peer] == silent)
    {
        return;
    }
    net->silent[peer] = silent;
    if (!silent)
    {
        host_log(LogLevel::info, "Network: peer %u is heard again: its pads play", static_cast<unsigned>(peer));
        return;
    }
    host_log(LogLevel::info, "Network: peer %u went silent: its pads are at rest (kept on their ports)",
             static_cast<unsigned>(peer));
    uint32_t frame = net->pointers[peer].now.frame;
    net->pointers[peer] = InputNetPointer{};
    net->pointers[peer].now.frame = frame;   // (a late packet stays old)
    for (uint32_t pad = 0; pad < NET_INPUT_MAX_PADS; pad++)
    {
        if (net->pads[peer][pad].active)
        {
            input_devices_release_all(&system->devices, net->pads[peer][pad].device);
        }
    }
}

void input_net_move(InputNet* net, InputSystem* system, uint32_t from, uint32_t to)
{
    if (from >= NET_MAX_PEERS || to >= NET_MAX_PEERS || from == to)
    {
        return;
    }
    input_net_peer_gone(net, system, to);
    for (uint32_t pad = 0; pad < NET_INPUT_MAX_PADS; pad++)
    {
        InputNetPad* entry = &net->pads[from][pad];
        if (entry->active)
        {
            input_devices_release_all(&system->devices, entry->device);
        }
        net->pads[to][pad] = *entry;
        net->pads[to][pad].last_frame = 0;   // the new session counts its frames from its start
        *entry = {};
    }
    net->pointers[to] = InputNetPointer{};
    net->pointers[from] = InputNetPointer{};
    net->hotkeys[to] = net->hotkeys[from];
    net->join[to] = net->join[from];
    net->silent[to] = false;
    net->hotkeys[from] = false;
    net->join[from] = InputNetJoin{};
    net->silent[from] = false;
    host_log(LogLevel::info, "Network: peer %u's pads moved to peer %u (the same device, back)",
             static_cast<unsigned>(from), static_cast<unsigned>(to));
}

void input_net_peer_gone(InputNet* net, InputSystem* system, uint32_t peer)
{
    if (peer >= NET_MAX_PEERS)
    {
        return;
    }
    net->silent[peer] = false;
    net->hotkeys[peer] = false;   // the slot may go to another device
    net->join[peer] = InputNetJoin{};
    net->pointers[peer] = InputNetPointer{};
    for (uint32_t pad = 0; pad < NET_INPUT_MAX_PADS; pad++)
    {
        InputNetPad* entry = &net->pads[peer][pad];
        if (entry->active)
        {
            input_devices_release_all(&system->devices, entry->device);
            input_devices_disconnect(&system->devices, entry->device);
            host_log(LogLevel::info, "Network: pad unplugged");
        }
        *entry = {};
    }
}
