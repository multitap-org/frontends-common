#pragma once

// The input router's network backend (like input_sdl for local devices):
// gamepads of authorized network peers (net_access.h) become gamepads in the
// router, so everything local controllers have works for them too: START
// joins the first free port (N:N), profiles, remaps, turbo, combos. Only for
// playing (InputDevice::game_only): a remote pad never drives the interface,
// even on port 1; on port 1 it has the game's hotkeys (save / load state,
// fast forward). (Configuring the frontend from the remote app
// will be its own messages, later, not pad input.)
//
// A remote pad's identity (its guid) is "net:<16 hex digits of the device
// key>:<pad>": the same phone's first pad is the same controller every time
// it connects, so it keeps its profile and comes back to its ports.
// When the peer leaves, its pads are unplugged (they leave every port and
// rejoin when it comes back, like a local pad).

#include <cstddef>
#include <cstdint>

#include "input_bindings.h"
#include "net_host.h"
#include "net_input.h"
#include "net_noise.h"

struct InputNetPad
{
    bool     active = false;     // has a device in the router
    uint32_t device = 0;         // its id
    uint32_t last_frame = 0;     // the newest state applied
};

// Where a peer's pads join and what they may drive (input_net_set_join).
struct InputNetJoin
{
    uint8_t from = 0;          // START: the first free port from this one (0-based)
    bool    beside = false;    // ...or that port itself, beside whoever is there
    bool    interface = false; // may drive piccolo's menus (GUI), not only play
};

struct InputNet
{
    InputNetPad  pads[NET_MAX_PEERS][NET_INPUT_MAX_PADS];
    bool         hotkeys[NET_MAX_PEERS] = {};   // the peer's pads may use the game's hotkeys
    InputNetJoin join[NET_MAX_PEERS] = {};
};

// A packet on an authorized peer's input channel. `key` is its device key,
// `name` what it's called (the paired device's name).
void input_net_receive(InputNet* net, InputSystem* system, uint32_t peer, const uint8_t* key, const char* name,
                       const uint8_t* data, size_t size);

// Whether this peer's pads may use the game's hotkeys on port 1 (SAVE / LOAD
// STATE, FAST FORWARD): the same actions need STREAM access as messages
// (Andrés, 2026-11-20), so a GAMEPAD device can't reach them by its pad
// either. Off until set; call it with each packet (levels change live).
void input_net_set_hotkeys(InputNet* net, InputSystem* system, uint32_t peer, bool allowed);

// Where this peer's pads go on START and whether they may drive the
// interface (Andrés, 2026-12-16): the owner's own device on port 1 beside
// whoever plays there, with the interface; its other devices and invited
// guests on the first free port from 2, game only. The frontend decides who
// is who; this applies it to the peer's pads, now and as they plug in.
// Default (until set): the first free port from 1, game only.
void input_net_set_join(InputNet* net, InputSystem* system, uint32_t peer, const InputNetJoin* join);

// The port of the peer's first pad that's on one, or INPUT_NO_PORT (none
// joined yet, or no port was free: a guest that watches).
int32_t input_net_peer_port(const InputNet* net, const InputSystem* system, uint32_t peer);

// The peer left (or networking stopped): its pads are unplugged.
void input_net_peer_gone(InputNet* net, InputSystem* system, uint32_t peer);
