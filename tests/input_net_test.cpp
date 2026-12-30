// Checks remote pads (net_input packets, input_net into the router):
//   - packets round-trip, newest-first on the wire, oldest-first when read;
//     malformed ones are refused;
//   - a peer's first pad packet plugs in a gamepad with a guid from its key
//     and a controller for it; held buttons and axes arrive;
//   - a tap (press and release between two delivered packets, the packet in
//     between lost) still reaches the router as a tap;
//   - an old packet arriving late changes nothing;
//   - the peer leaving unplugs the pad; coming back reuses the same device;
//   - a remote pad only plays: on port 1 with the UI up it drives nothing
//     (a local pad on port 1 does); in a game its HOTKEY ENABLE + R fires
//     SAVE STATE only once its device may (STREAM: input_net_set_hotkeys),
//     and + START (QUICK MENU) and + Y (MENU) fire nothing;
//   - RetroPad packets (type 2): the phone's own mapping reaches the port as
//     it is, START joins, a tap counts;
//   - a sender's frame counter that jumps or starts over doesn't freeze its
//     pad (test_frame_counter);
//   - a guest with no free port watches and plays once one frees up
//     (test_guest_ports);
//   - pointer packets (type 4) round-trip and plug no pad in; a tap inside one
//     take counts, a finger landing elsewhere is no motion, a slow mouse adds
//     up, and silence or leaving takes the pointer off (test_pointer);
//   - the owner's device joins port 1 beside who is there and may drive the
//     interface; guests take the first free port from 2 (test_join_rule);
//   - the START that joins a port (piccoletto taps it for a few frames) never
//     reaches the core, for a RetroPad device and a mapped pad, in a game or
//     with the menus up as it joins; a later START does (test_join_start).
//
// Exit code 0 = all checks passed. Each failure is printed.

#include <cstdio>
#include <cstring>

#include "input_bindings.h"
#include "input_config.h"
#include "input_net.h"
#include "net_input.h"
#include "settings_file.h"
#include "test_check.h"

static uint32_t bit(InputButton button)
{
    return 1u << static_cast<uint32_t>(button);
}

// A sender whose counter jumps to a huge value, or starts over, must not
// freeze its pad: later states still arrive; late ones (a few frames old) don't.
static void test_frame_counter()
{
    InputSystem* system = new InputSystem{};
    InputNet* net = new InputNet{};
    uint8_t key[32] = {};
    key[0] = 9;
    NetPadSender sender;
    NetPadState state;
    uint8_t packet[NET_INPUT_MAX_PACKET];

    sender.next_frame = 100;
    state.buttons = bit(InputButton::south);
    size_t size = net_input_push(&sender, 0, &state, packet, sizeof(packet));
    input_net_receive(net, system, 0, key, "PHONE", packet, size);
    const InputDevice* device = input_devices_find_const(&system->devices, net->pads[0][0].device);
    uint32_t south = static_cast<uint32_t>(InputButton::south);
    check(device != nullptr && device->held[south], "counter: a state arrives");

    // A frame a few counts back is a late packet: ignored.
    sender = NetPadSender{};
    sender.next_frame = 90;
    state.buttons = 0;
    size = net_input_push(&sender, 0, &state, packet, sizeof(packet));
    input_net_receive(net, system, 0, key, "PHONE", packet, size);
    check(device != nullptr && device->held[south], "counter: a late state changes nothing");

    // One hostile value near the top of the range...
    sender = NetPadSender{};
    sender.next_frame = 0xFFFFFF00u;
    state.buttons = bit(InputButton::south);
    size = net_input_push(&sender, 0, &state, packet, sizeof(packet));
    input_net_receive(net, system, 0, key, "PHONE", packet, size);
    // ...must not make every later state look old: a sender that starts over works.
    sender = NetPadSender{};
    sender.next_frame = 1;
    state.buttons = 0;
    size = net_input_push(&sender, 0, &state, packet, sizeof(packet));
    input_net_receive(net, system, 0, key, "PHONE", packet, size);
    check(device != nullptr && !device->held[south], "counter: a restarted sender is heard (the pad doesn't freeze)");

    delete net;
    delete system;
}

// Guest links: a PLAY guest whose pad finds no free port watches
// (input_net_peer_port says so), and plays once a port frees up.
static void test_guest_ports()
{
    InputSystem* system = new InputSystem{};
    InputNet* net = new InputNet{};
    // Local pads take the ports past the guests' (more ports than peers), so
    // the guests find GUESTS - 1 free ones.
    constexpr uint32_t GUESTS = 5;
    for (uint32_t p = GUESTS - 1; p < INPUT_PORT_COUNT; p++)
    {
        char guid[16] = {};
        std::snprintf(guid, sizeof(guid), "local-%u", static_cast<unsigned>(p));
        uint32_t device = input_devices_add(&system->devices, InputDeviceKind::gamepad, guid, "Local Pad");
        input_add_controllers_for_device(system, device);
        input_port_add(system, p, static_cast<uint32_t>(input_first_controller(system, device)));
    }
    int32_t controllers[GUESTS] = {};
    for (uint32_t peer = 0; peer < GUESTS; peer++)
    {
        uint8_t key[32] = {};
        key[0] = static_cast<uint8_t>(peer + 1);
        NetPadSender sender;
        NetPadState none;
        uint8_t packet[NET_INPUT_MAX_PACKET];
        size_t size = net_input_push(&sender, 0, &none, packet, sizeof(packet));
        input_net_receive(net, system, peer, key, "GUEST", packet, size);
        check(input_net_peer_port(net, system, peer) == INPUT_NO_PORT, "a guest's pad has no port before it joins");
        controllers[peer] = input_first_controller(system, net->pads[peer][0].device);
    }
    for (uint32_t peer = 0; peer + 1 < GUESTS; peer++)
    {
        check(controllers[peer] >= 0 && input_join(system, static_cast<uint32_t>(controllers[peer])),
              "guests join while ports are free");
        check(input_net_peer_port(net, system, peer) == static_cast<int32_t>(peer), "each on its port");
    }
    uint32_t last = GUESTS - 1;
    check(controllers[last] >= 0 && !input_join(system, static_cast<uint32_t>(controllers[last])),
          "no free port: the last guest can't join");
    check(input_net_peer_port(net, system, last) == INPUT_NO_PORT, "it watches");
    input_net_peer_gone(net, system, 1);
    InputFrame frame;
    input_update(system, 16, &frame);   // the router takes the gone pad off its port
    check(input_join(system, static_cast<uint32_t>(controllers[last])), "a port freed: it joins");
    check(input_net_peer_port(net, system, last) == 1, "on the freed port");
    check(input_net_peer_port(net, system, NET_MAX_PEERS) == INPUT_NO_PORT, "a peer out of range has none");
    delete net;
    delete system;
}

// A peer's pad, plugged in by its first packet; its controller.
static int32_t plug_pad(InputNet* net, InputSystem* system, uint32_t peer, const char* name)
{
    uint8_t key[32] = {};
    key[0] = static_cast<uint8_t>(peer + 1);
    NetPadSender sender;
    NetPadState none;
    uint8_t packet[NET_INPUT_MAX_PACKET];
    size_t size = net_input_push(&sender, 0, &none, packet, sizeof(packet));
    input_net_receive(net, system, peer, key, name, packet, size);
    return input_first_controller(system, net->pads[peer][0].device);
}

// The join rule (Andrés, 2026-12-16): the owner's device on port 1 beside the
// local pad there, with the interface; invited guests on the first free port
// from 2, game only; a rule set after the pad plugged in applies to it too.
static void test_join_rule()
{
    InputSystem* system = new InputSystem{};
    InputNet* net = new InputNet{};
    uint32_t local = input_devices_add(&system->devices, InputDeviceKind::gamepad, "local", "Local Pad");
    input_add_controllers_for_device(system, local);
    input_port_add(system, 0, static_cast<uint32_t>(input_first_controller(system, local)));

    InputNetJoin owner;
    owner.from = 0;
    owner.beside = true;
    owner.interface = true;
    input_net_set_join(net, system, 0, &owner);
    int32_t owner_pad = plug_pad(net, system, 0, "OWNER");
    InputNetJoin guest;
    guest.from = 1;
    int32_t guest_a = plug_pad(net, system, 1, "GUEST A");
    input_net_set_join(net, system, 1, &guest);   // after it plugged in
    input_net_set_join(net, system, 2, &guest);
    int32_t guest_b = plug_pad(net, system, 2, "GUEST B");

    check(owner_pad >= 0 && input_join(system, static_cast<uint32_t>(owner_pad)), "the owner joins");
    check(input_net_peer_port(net, system, 0) == 0, "the owner is on port 1, beside the local pad");
    check(input_port_has(system, 0, static_cast<uint32_t>(input_first_controller(system, local))),
          "the local pad stays on port 1");
    check(input_gui_eligible(system, static_cast<uint32_t>(owner_pad)), "the owner's pad may drive the interface");
    check(guest_a >= 0 && input_join(system, static_cast<uint32_t>(guest_a)), "guest A joins");
    check(input_net_peer_port(net, system, 1) == 1, "guest A on port 2");
    check(guest_b >= 0 && input_join(system, static_cast<uint32_t>(guest_b)), "guest B joins");
    check(input_net_peer_port(net, system, 2) == 2, "guest B on port 3");
    check(!input_gui_eligible(system, static_cast<uint32_t>(guest_a)), "a guest's pad only plays");
    input_net_peer_gone(net, system, 1);
    check(net->join[1].from == 0 && !net->join[1].beside, "a gone peer's rule is cleared for the slot's next device");
    delete net;
    delete system;
}

// One frame of a peer's pad: its START held or not, sent as a RetroPad or a
// mapped pad's packet, then the router's update (the menus up or not). The
// RetroPad START bit the core gets on its port.
struct JoinSenders
{
    NetRetroPadSender retro;
    NetPadSender      pad;
};

static bool send_join_frame(InputNet* net, InputSystem* system, JoinSenders* senders, uint32_t peer, bool retropad, bool start,
                            bool ui, uint64_t now_ms, InputFrame* frame)
{
    uint8_t key[32] = {};
    key[0] = static_cast<uint8_t>(0x40 + peer);
    uint8_t packet[3 + NET_INPUT_HISTORY * NET_RETROPAD_STATE_SIZE + NET_INPUT_MAX_PACKET];
    size_t size = 0;
    if (retropad)
    {
        NetRetroPadState state;
        state.buttons = start ? (1u << 3) : 0u;   // RETRO_DEVICE_ID_JOYPAD_START
        size = net_input_push_retropad(&senders->retro, 0, &state, packet, sizeof(packet));
    }
    else
    {
        NetPadState state;
        state.buttons = start ? bit(InputButton::start) : 0u;
        size = net_input_push(&senders->pad, 0, &state, packet, sizeof(packet));
    }
    input_net_receive(net, system, peer, key, "PHONE", packet, size);
    system->settings.ui_active = ui;
    input_update(system, now_ms, frame);
    input_devices_end_frame(&system->devices);
    int32_t port = input_net_peer_port(net, system, peer);
    return port != INPUT_NO_PORT && (frame->pad_buttons[port] & (1u << 3)) != 0;
}

// The START that joins (Andrés, 2026-12-17: piccoletto's tap paused the
// game): piccoletto holds START a few frames to join; the core never sees
// it. Let go and pressed again, it does.
static void test_join_start()
{
    for (uint32_t variant = 0; variant < 4; variant++)
    {
        bool retropad = (variant & 1u) != 0;
        bool menus = (variant & 2u) != 0;   // the menus up as it joins, gone while START is still held
        InputSystem* system = new InputSystem{};
        InputNet* net = new InputNet{};
        JoinSenders senders;
        uint32_t peer = variant;
        uint64_t now = 1000;
        InputFrame frame;
        send_join_frame(net, system, &senders, peer, retropad, false, menus, now, &frame);
        check(input_net_peer_port(net, system, peer) == INPUT_NO_PORT, "join start: no port before START");
        bool seen = false;
        bool joined = false;
        for (int f = 0; f < 6; f++)
        {
            now += 16;
            bool ui = menus && f < 2;
            seen = send_join_frame(net, system, &senders, peer, retropad, true, ui, now, &frame) || seen;
            joined = joined || frame.joined_port != INPUT_NO_PORT;
        }
        check(joined, retropad ? "join start: a RetroPad's START joins" : "join start: a pad's START joins");
        check(!seen, retropad ? (menus ? "join start: the RetroPad START that joined (menus up) never reaches the core"
                                       : "join start: the RetroPad START that joined never reaches the core")
                              : (menus ? "join start: the pad START that joined (menus up) never reaches the core"
                                       : "join start: the pad START that joined never reaches the core"));
        now += 16;
        seen = send_join_frame(net, system, &senders, peer, retropad, false, false, now, &frame);
        check(!seen, "join start: let go, nothing");
        now += 16;
        seen = send_join_frame(net, system, &senders, peer, retropad, true, false, now, &frame);
        check(seen, retropad ? "join start: a later RetroPad START reaches the core"
                             : "join start: a later pad START reaches the core");
        delete net;
        delete system;
    }
}

// The same device back on another peer before its older session went
// (review 2026-12-17 (2), 2): its pad moves there, on its port, the same
// device, with its join rule; the new session's first state applies.
static void test_move()
{
    InputSystem* system = new InputSystem{};
    InputNet* net = new InputNet{};
    InputNetJoin guest;
    guest.from = 1;
    input_net_set_join(net, system, 3, &guest);
    input_net_set_hotkeys(net, system, 3, true);
    int32_t controller = plug_pad(net, system, 3, "BACK");
    check(controller >= 0 && input_join(system, static_cast<uint32_t>(controller)), "move: the pad joins");
    int32_t port = input_net_peer_port(net, system, 3);
    uint32_t device_id = net->pads[3][0].device;
    check(port == 1, "move: on port 2");
    input_net_set_silent(net, system, 3, true);
    input_net_move(net, system, 3, 6);
    check(!net->pads[3][0].active && net->pads[6][0].active && net->pads[6][0].device == device_id,
          "move: the same pad, on the new peer");
    check(input_net_peer_port(net, system, 6) == port && input_net_peer_port(net, system, 3) == INPUT_NO_PORT,
          "move: on the same port");
    check(net->join[6].from == 1 && net->hotkeys[6] && !net->silent[6] && net->join[3].from == 0 && !net->hotkeys[3],
          "move: its rule and hotkeys go with it");
    const InputDevice* device = input_devices_find_const(&system->devices, device_id);
    check(device != nullptr && device->connected, "move: still plugged in");
    uint8_t key[32] = {};
    key[0] = 4;
    NetPadSender sender;   // the new session counts from its start
    NetPadState held;
    held.buttons = bit(InputButton::start);
    uint8_t packet[NET_INPUT_MAX_PACKET];
    size_t size = net_input_push(&sender, 0, &held, packet, sizeof(packet));
    input_net_receive(net, system, 6, key, "BACK", packet, size);
    device = input_devices_find_const(&system->devices, device_id);
    check(net->pads[6][0].device == device_id && device != nullptr &&
              device->held[static_cast<uint32_t>(InputButton::start)],
          "move: the new session's state applies to it");
    input_net_peer_gone(net, system, 3);   // the older one's forget: nothing left to unplug
    device = input_devices_find_const(&system->devices, device_id);
    check(device != nullptr && device->connected, "move: the older peer's end leaves it plugged in");
    delete net;
    delete system;
}

// Packets: a round trip, newest first on the wire and oldest first when
// read; malformed ones refused.
static void test_packets()
{
    NetPadSender sender;
    uint8_t packet[NET_INPUT_MAX_PACKET];
    NetPadState state;
    state.buttons = bit(InputButton::south);
    state.axes[0] = 16000;
    size_t size = net_input_push(&sender, 1, &state, packet, sizeof(packet));
    check(size == 3 + NET_INPUT_STATE_SIZE, "first packet holds one state");
    for (int i = 0; i < 5; i++)
    {
        size = net_input_push(&sender, 1, &state, packet, sizeof(packet));
    }
    check(size == NET_INPUT_MAX_PACKET, "later packets hold the full history");
    uint8_t pad = 0;
    NetPadState read[NET_INPUT_HISTORY];
    uint32_t count = 0;
    check(net_input_read(packet, size, &pad, read, &count) && pad == 1 && count == NET_INPUT_HISTORY, "packet read");
    check(read[0].frame == 3 && read[3].frame == 6, "states come out oldest first");
    check(read[3].buttons == bit(InputButton::south) && read[3].axes[0] == 16000, "state fields");
    check(!net_input_read(packet, size - 1, &pad, read, &count), "short packet refused");
    packet[1] = NET_INPUT_MAX_PADS;
    check(!net_input_read(packet, size, &pad, read, &count), "bad pad index refused");
}

// Into the router: a remote pad plugged in, taps, late packets, the peer
// leaving and coming back, game-only, RetroPad packets (one system, peer
// slots used in sequence).
static void test_remote_pads()
{
    uint8_t packet[NET_INPUT_MAX_PACKET];
    size_t size = 0;
    uint8_t pad = 0;
    NetPadState read[NET_INPUT_HISTORY];
    uint32_t count = 0;
    InputSystem* system = new InputSystem{};
    InputNet* net = new InputNet{};
    uint8_t key[32];
    for (uint32_t i = 0; i < 32; i++)
    {
        key[i] = static_cast<uint8_t>(0xA0 + i);
    }
    NetPadSender phone;
    NetPadState held;
    held.buttons = bit(InputButton::start) | bit(InputButton::dpad_left);
    held.axes[static_cast<uint32_t>(InputAxis::left_x)] = -32767;
    size = net_input_push(&phone, 0, &held, packet, sizeof(packet));
    input_net_receive(net, system, 2, key, "ANA'S PHONE", packet, size);
    check(net->pads[2][0].active, "pad plugged in");
    uint32_t device_id = net->pads[2][0].device;
    const InputDevice* device = input_devices_find_const(&system->devices, device_id);
    check(device != nullptr && device->kind == InputDeviceKind::gamepad && device->connected, "it's a connected gamepad");
    check(device != nullptr && device->guid == "net:a0a1a2a3a4a5a6a7:0", "guid from the device key");
    check(device != nullptr && device->name == "ANA'S PHONE", "named after the device");
    check(input_first_controller(system, device_id) >= 0, "it got a controller");
    check(device != nullptr && device->held[static_cast<uint32_t>(InputButton::start)] &&
              device->held[static_cast<uint32_t>(InputButton::dpad_left)],
          "held buttons arrived");
    check(device != nullptr && device->axes[static_cast<uint32_t>(InputAxis::left_x)] < -0.99f, "axis arrived");

    // A tap: press A in one state, let go in the next; the packet with the
    // press is lost, the next one (which repeats it) arrives.
    input_devices_end_frame(&system->devices);
    NetPadState press = held;
    press.buttons |= bit(InputButton::south);
    uint8_t lost[NET_INPUT_MAX_PACKET];
    size_t lost_size = net_input_push(&phone, 0, &press, lost, sizeof(lost));
    size = net_input_push(&phone, 0, &held, packet, sizeof(packet));
    input_net_receive(net, system, 2, key, "ANA'S PHONE", packet, size);
    device = input_devices_find_const(&system->devices, device_id);
    uint32_t south = static_cast<uint32_t>(InputButton::south);
    check(device != nullptr && !device->held[south] && device->tapped[south], "a tap inside a lost packet still counts");

    // The lost packet arrives late: older than what's applied, nothing changes.
    input_devices_end_frame(&system->devices);
    input_net_receive(net, system, 2, key, "ANA'S PHONE", lost, lost_size);
    device = input_devices_find_const(&system->devices, device_id);
    check(device != nullptr && !device->held[south] && !device->tapped[south], "a late packet changes nothing");

    input_net_receive(net, system, 2, key, "ANA'S PHONE", packet, 2);

    // Silent (Andrés, 2026-12-17): its pads are released and stay plugged
    // in, on their port; its next state applies again.
    int32_t controller = input_first_controller(system, device_id);
    int32_t port_before = controller >= 0 ? input_controller_port(system, static_cast<uint32_t>(controller)) : -1;
    input_net_set_silent(net, system, 2, true);
    device = input_devices_find_const(&system->devices, device_id);
    check(device != nullptr && device->connected && !device->held[static_cast<uint32_t>(InputButton::start)] &&
              device->axes[static_cast<uint32_t>(InputAxis::left_x)] == 0.0f,
          "silent: its pads at rest, still plugged in");
    check(net->pads[2][0].active && controller >= 0 &&
              input_controller_port(system, static_cast<uint32_t>(controller)) == port_before,
          "silent: it keeps its place");
    size = net_input_push(&phone, 0, &held, packet, sizeof(packet));
    input_net_receive(net, system, 2, key, "ANA'S PHONE", packet, size);
    device = input_devices_find_const(&system->devices, device_id);
    check(!net->silent[2] && device != nullptr && device->held[static_cast<uint32_t>(InputButton::start)],
          "heard again: its state applies");

    input_net_peer_gone(net, system, 2);
    device = input_devices_find_const(&system->devices, device_id);
    check(device != nullptr && !device->connected && !device->held[static_cast<uint32_t>(InputButton::start)],
          "peer gone: pad unplugged and released");
    check(!net->pads[2][0].active, "slot freed");

    // Back (maybe on another peer slot): the same device comes back.
    NetPadSender again;
    size = net_input_push(&again, 0, &held, packet, sizeof(packet));
    input_net_receive(net, system, 5, key, "ANA'S PHONE", packet, size);
    check(net->pads[5][0].active && net->pads[5][0].device == device_id, "the same device comes back");

    // Only for playing. A local pad and the remote one, both on port 1.
    device = input_devices_find_const(&system->devices, net->pads[5][0].device);
    check(device != nullptr && device->game_only, "remote pads are game-only");
    check(device != nullptr && !input_devices_ignored(device), "a stick held at plug-in doesn't make it look fake");
    uint32_t local = input_devices_add(&system->devices, InputDeviceKind::gamepad, "local-pad", "LOCAL PAD");
    input_add_controllers_for_device(system, local);
    int32_t local_controller = input_first_controller(system, local);
    int32_t remote_controller = input_first_controller(system, net->pads[5][0].device);
    check(local_controller >= 0 && remote_controller >= 0, "both have controllers");
    if (local_controller >= 0 && remote_controller >= 0)
    {
        input_port_add(system, 0, static_cast<uint32_t>(remote_controller));
        system->settings.ui_active = true;
        uint32_t down = static_cast<uint32_t>(InputButton::dpad_down);
        NetPadState pressing;
        pressing.buttons = bit(InputButton::dpad_down);
        size = net_input_push(&again, 0, &pressing, packet, sizeof(packet));
        input_net_receive(net, system, 5, key, "ANA'S PHONE", packet, size);
        InputFrame frame;
        input_update(system, 1000, &frame);
        bool any_ui = false;
        for (uint32_t a = 0; a < INPUT_ACTION_COUNT; a++)
        {
            any_ui = any_ui || frame.held[a] || frame.pressed[a] || frame.gamepad_held[a];
        }
        check(!any_ui, "a remote pad on port 1 doesn't drive the interface");

        // The same press on a local pad on port 1 does.
        input_port_add(system, 0, static_cast<uint32_t>(local_controller));
        input_devices_set_code(&system->devices, local, down, true);
        InputFrame local_frame;
        input_update(system, 1016, &local_frame);
        bool local_ui = false;
        for (uint32_t a = 0; a < INPUT_ACTION_COUNT; a++)
        {
            local_ui = local_ui || local_frame.held[a];
        }
        check(local_ui, "a local pad on port 1 does (the check itself works)");

        // In a game: the local pad leaves port 1, the remote one holds SELECT
        // (HOTKEY ENABLE) and presses R (SAVE STATE), START (QUICK MENU) and
        // Y (MENU) at once.
        input_devices_set_code(&system->devices, local, down, false);
        input_port_remove(system, 0, static_cast<uint32_t>(local_controller));
        system->settings.ui_active = false;
        NetPadState idle;
        size = net_input_push(&again, 0, &idle, packet, sizeof(packet));
        input_net_receive(net, system, 5, key, "ANA'S PHONE", packet, size);
        InputFrame settle;
        input_update(system, 1100, &settle);
        NetPadState enable;
        enable.buttons = bit(InputButton::back);
        size = net_input_push(&again, 0, &enable, packet, sizeof(packet));
        input_net_receive(net, system, 5, key, "ANA'S PHONE", packet, size);
        input_update(system, 1116, &settle);
        NetPadState hotkey = enable;
        hotkey.buttons |= bit(InputButton::right_shoulder) | bit(InputButton::start) | bit(InputButton::west);
        // A GAMEPAD device (hotkeys not allowed: the default) can't.
        size = net_input_push(&again, 0, &hotkey, packet, sizeof(packet));
        input_net_receive(net, system, 5, key, "ANA'S PHONE", packet, size);
        InputFrame denied_frame;
        input_update(system, 1132, &denied_frame);
        check(!denied_frame.pressed[static_cast<uint32_t>(InputAction::hotkey_save_state)],
              "a GAMEPAD device's pad can't SAVE STATE");
        input_devices_end_frame(&system->devices);   // as the frontend does after each update: taps clear
        // STREAM and up: it can (everything let go, then the same again).
        input_net_set_hotkeys(net, system, 5, true);
        size = net_input_push(&again, 0, &idle, packet, sizeof(packet));
        input_net_receive(net, system, 5, key, "ANA'S PHONE", packet, size);
        input_update(system, 1500, &settle);
        input_devices_end_frame(&system->devices);
        size = net_input_push(&again, 0, &enable, packet, sizeof(packet));
        input_net_receive(net, system, 5, key, "ANA'S PHONE", packet, size);
        input_update(system, 1900, &settle);
        input_devices_end_frame(&system->devices);
        size = net_input_push(&again, 0, &hotkey, packet, sizeof(packet));
        input_net_receive(net, system, 5, key, "ANA'S PHONE", packet, size);
        InputFrame hotkey_frame;
        input_update(system, 1916, &hotkey_frame);
        check(hotkey_frame.pressed[static_cast<uint32_t>(InputAction::hotkey_save_state)],
              "a remote pad on port 1 can SAVE STATE");
        check(!hotkey_frame.pressed[static_cast<uint32_t>(InputAction::hotkey_menu)], "but not open the menu");
    }

    // RetroPad packets (type 2): the phone mapped its controls itself; the
    // router passes them to the port as they are.
    NetRetroPadSender retro;
    NetRetroPadState start_state;
    start_state.buttons = 1u << 3;   // RETRO_DEVICE_ID_JOYPAD_START
    uint8_t retro_packet[3 + NET_INPUT_HISTORY * NET_RETROPAD_STATE_SIZE];
    size_t retro_size = net_input_push_retropad(&retro, 1, &start_state, retro_packet, sizeof(retro_packet));
    uint8_t retro_pad = 0;
    NetRetroPadState retro_read[NET_INPUT_HISTORY];
    uint32_t retro_count = 0;
    check(net_input_read_retropad(retro_packet, retro_size, &retro_pad, retro_read, &retro_count) && retro_pad == 1 &&
              retro_count == 1 && retro_read[0].buttons == (1u << 3),
          "RetroPad packet read");
    check(!net_input_read(retro_packet, retro_size, &pad, read, &count), "a RetroPad packet isn't a pad packet");
    uint8_t key2[32];
    for (uint32_t i = 0; i < 32; i++)
    {
        key2[i] = static_cast<uint8_t>(0x10 + i);
    }
    input_net_receive(net, system, 6, key2, "BEN'S PHONE", retro_packet, retro_size);
    check(net->pads[6][1].active, "RetroPad device plugged in");
    uint32_t retro_device = net->pads[6][1].device;
    device = input_devices_find_const(&system->devices, retro_device);
    check(device != nullptr && device->retropad && device->game_only, "it's a game-only RetroPad device");
    InputFrame join_frame;
    input_update(system, 2000, &join_frame);
    int32_t retro_port = join_frame.joined_port;
    check(retro_port != INPUT_NO_PORT, "START on the RetroPad joins a port");
    input_devices_end_frame(&system->devices);
    if (retro_port != INPUT_NO_PORT)
    {
        uint32_t p = static_cast<uint32_t>(retro_port);
        NetRetroPadState playing;
        playing.buttons = (1u << 0) | (1u << 8);   // B and A
        playing.analog[0][0] = 12345;
        playing.analog[1][1] = -20000;
        retro_size = net_input_push_retropad(&retro, 1, &playing, retro_packet, sizeof(retro_packet));
        input_net_receive(net, system, 6, key2, "BEN'S PHONE", retro_packet, retro_size);
        InputFrame play_frame;
        input_update(system, 2016, &play_frame);
        check(play_frame.pad_buttons[p] == ((1u << 0) | (1u << 8)), "its RetroPad buttons reach the port as they are");
        check(play_frame.analog[p][0][0] == 12345 && play_frame.analog[p][1][1] == -20000, "and its sticks");
        input_devices_end_frame(&system->devices);

        // A tap between two frames: pressed and let go in two states that
        // arrive together.
        NetRetroPadState none;
        NetRetroPadState tap;
        tap.buttons = 1u << 9;   // X
        retro_size = net_input_push_retropad(&retro, 1, &none, retro_packet, sizeof(retro_packet));
        input_net_receive(net, system, 6, key2, "BEN'S PHONE", retro_packet, retro_size);
        InputFrame idle_frame;
        input_update(system, 2032, &idle_frame);
        input_devices_end_frame(&system->devices);
        net_input_push_retropad(&retro, 1, &tap, retro_packet, sizeof(retro_packet));
        retro_size = net_input_push_retropad(&retro, 1, &none, retro_packet, sizeof(retro_packet));
        input_net_receive(net, system, 6, key2, "BEN'S PHONE", retro_packet, retro_size);
        InputFrame tap_frame;
        input_update(system, 2048, &tap_frame);
        check((tap_frame.pad_buttons[p] & (1u << 9)) != 0, "a tap between frames reaches the core for a frame");
        input_devices_end_frame(&system->devices);
        InputFrame after_tap;
        input_update(system, 2064, &after_tap);
        check((after_tap.pad_buttons[p] & (1u << 9)) == 0, "and is let go after it");
    }
    input_net_peer_gone(net, system, 6);
    device = input_devices_find_const(&system->devices, retro_device);
    check(device != nullptr && !device->connected && device->retropad_buttons == 0, "RetroPad device unplugged");

    delete net;
    delete system;
}

static void send_pointer(InputNet* net, InputSystem* system, NetRetroPadSender* sender, bool on, int16_t x, int16_t y,
                         uint16_t buttons, bool lost)
{
    uint8_t key[32] = {};
    NetPointerState state;
    state.on = on;
    state.x = x;
    state.y = y;
    state.buttons = buttons;
    uint8_t packet[NET_INPUT_MAX_PACKET];
    size_t size = net_input_push_pointer(sender, &state, packet, sizeof(packet));
    if (!lost)
    {
        input_net_receive(net, system, 3, key, "PHONE", packet, size);
    }
}

// A guest's pad leaves nothing in input.cfg unless something was chosen for
// it, and what an older build left there goes.
static void test_nothing_saved()
{
    InputSystem* system = new InputSystem{};
    InputNet* net = new InputNet();
    uint8_t key[NET_KEY_SIZE];
    std::memset(key, 0xB0, sizeof(key));
    SettingsFile old;
    settings_file_set(&old, "controller/net:0101010101010101:0", "ignore", "no");
    settings_file_set(&old, "controller/net:0202020202020202:0", "ignore", "yes");
    settings_file_set(&old, "controller/some-pad", "ignore", "no");
    input_config_read(system, &old);
    NetPadSender sender;
    NetPadState state;
    uint8_t packet[NET_INPUT_MAX_PACKET];
    size_t size = net_input_push(&sender, 0, &state, packet, sizeof(packet));
    input_net_receive(net, system, 1, key, "GUEST", packet, size);
    check(net->pads[1][0].active, "saved: the guest's pad is in");
    SettingsFile file;
    input_config_write(system, &file);
    check(settings_file_get(&file, "controller/net:b0b0b0b0b0b0b0b0:0", "ignore") == nullptr,
          "saved: nothing of a guest's pad");
    check(settings_file_get(&file, "controller/net:0101010101010101:0", "ignore") == nullptr,
          "saved: what an older build left is gone");
    check(settings_file_get(&file, "controller/net:0202020202020202:0", "ignore") != nullptr,
          "saved: IGNORE chosen for one stays");
    check(settings_file_get(&file, "controller/some-pad", "ignore") != nullptr, "saved: a local pad's stays");
    delete net;
    delete system;
}

static void test_pointer()
{
    constexpr uint16_t LEFT = 1u << static_cast<uint32_t>(NetPointerButton::left);
    InputSystem* system = new InputSystem{};
    InputNet* net = new InputNet{};
    NetRetroPadSender sender;
    InputNetCursor cursor;
    check(!input_net_take_pointer(net, 3, 256, 384, &cursor), "pointer: none at first");

    uint8_t packet[NET_INPUT_MAX_PACKET];
    NetRetroPadSender other;
    NetPointerState state;
    state.on = true;
    state.x = -32768;
    state.y = 1234;
    state.buttons = 0xFFFF;
    size_t size = net_input_push_pointer(&other, &state, packet, sizeof(packet));
    NetPointerState read[NET_INPUT_HISTORY];
    NetRetroPadState pads[NET_INPUT_HISTORY];
    uint32_t count = 0;
    uint8_t pad = 0;
    check(net_input_read_pointer(packet, size, read, &count) && count == 1 && read[0].on && read[0].x == -32767 &&
              read[0].y == 1234 && read[0].buttons == 7,
          "pointer: read, kept on the picture, only its buttons");
    check(!net_input_read_retropad(packet, size, &pad, pads, &count), "pointer: not a RetroPad packet");
    check(!net_input_read_pointer(packet, size - 1, read, &count), "pointer: a short packet refused");

    // A tap whose packets were lost but the last.
    send_pointer(net, system, &sender, true, 1000, -2000, LEFT, true);
    send_pointer(net, system, &sender, false, 0, 0, 0, false);
    check(input_net_take_pointer(net, 3, 256, 384, &cursor) && cursor.x == 1000 && cursor.y == -2000 && cursor.buttons == LEFT &&
              cursor.dx == 0 && cursor.dy == 0,
          "pointer: a tap counts, where it was");
    check(!input_net_take_pointer(net, 3, 256, 384, &cursor), "pointer: once");
    check(system->devices.devices.empty(), "pointer: no pad is plugged in for it");

    // Down somewhere else: no motion; then dragged half a picture.
    send_pointer(net, system, &sender, true, -16384, 0, LEFT, false);
    check(input_net_take_pointer(net, 3, 256, 384, &cursor) && cursor.dx == 0, "pointer: landing isn't moving");
    send_pointer(net, system, &sender, true, 16384, 0, LEFT, false);
    check(input_net_take_pointer(net, 3, 256, 384, &cursor) && cursor.dx == 128 && cursor.dy == 0 && cursor.buttons == LEFT,
          "pointer: a drag, in the picture's pixels");
    int32_t moved = 0;
    for (int16_t i = 1; i <= 8; i++)
    {
        send_pointer(net, system, &sender, true, static_cast<int16_t>(16384 + 64 * i), 0, LEFT, false);   // a quarter of a pixel
        input_net_take_pointer(net, 3, 256, 384, &cursor);
        moved += cursor.dx;
    }
    check(moved == 1 || moved == 2, "pointer: a slow mouse adds up");

    input_net_set_silent(net, system, 3, true);
    check(!input_net_take_pointer(net, 3, 256, 384, &cursor), "pointer: silence lets go");
    send_pointer(net, system, &sender, true, 5, 5, LEFT, false);
    check(input_net_take_pointer(net, 3, 256, 384, &cursor), "pointer: heard again");
    input_net_peer_gone(net, system, 3);
    check(!input_net_take_pointer(net, 3, 256, 384, &cursor), "pointer: gone with its device");
    delete net;
    delete system;
}

int main()
{
    test_pointer();
    test_nothing_saved();
    test_guest_ports();
    test_join_rule();
    test_join_start();
    test_move();
    test_frame_counter();
    test_packets();
    test_remote_pads();
    return test_result("input net");
}
