#pragma once

// The input router's network backend (like input_sdl for local devices):
// gamepads of authorized network peers (net_access.h) become gamepads in the
// router, so everything local controllers have works for them too: START
// joins the first free port (N:N), profiles, remaps, turbo, combos. By
// default they are only for playing (InputDevice::game_only): they don't
// drive the interface, and on port 1 they have the game's hotkeys (save /
// load state, fast forward) when the frontend allows it
// (input_net_set_hotkeys). A peer set up with InputNetJoin::interface (the
// owner's own device, input_net_set_join) drives the menus as a local gamepad
// in GUI does.
//
// A remote pad's identity (its guid) is "net:<16 hex digits of the device
// key>:<pad>": the same phone's first pad is the same controller every time
// it connects, so it keeps its profile and comes back to its ports.
// When the peer leaves, its pads are unplugged (they leave every port and
// rejoin when it comes back, like a local pad). While it is silent (nothing
// heard for a second; Andrés, 2026-12-17: the session holds up to 60 s,
// multitap-net's NET_SESSION_*), its pads stay plugged in and on their ports
// but at rest (input_net_set_silent): nothing stays held while nobody can
// let go of it.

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

// A peer's pointer on the picture it is streamed (net_input.h, type 4). Not a
// device of the router's: its place is on that picture, not on the window, so
// the frontend takes it (input_net_take_pointer) for the port its pad plays on.
struct InputNetPointer
{
    NetPointerState now = {};       // the newest state applied
    NetPointerState tap = {};       // where the last press went down
    uint16_t        tapped = 0;     // went down since it was last taken (a tap inside one frame counts)
    float           motion_x = 0.0f;   // since it was last taken, in pictures
    float           motion_y = 0.0f;
};

// ...as the frontend takes it.
struct InputNetCursor
{
    int16_t  x = 0;         // -32767..32767 across the picture
    int16_t  y = 0;
    uint16_t buttons = 0;   // NetPointerButton bits
    int16_t  dx = 0;        // moved, in the picture's pixels
    int16_t  dy = 0;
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
    InputNetPointer pointers[NET_MAX_PEERS] = {};
    bool         hotkeys[NET_MAX_PEERS] = {};   // the peer's pads may use the game's hotkeys
    InputNetJoin join[NET_MAX_PEERS] = {};
    bool         silent[NET_MAX_PEERS] = {};    // nothing heard from it for a while: its pads at rest
};

// A packet on an authorized peer's input channel. `key` is its device key,
// `name` what it's called (the paired device's name).
void input_net_receive(InputNet* net, InputSystem* system, uint32_t peer, const uint8_t* key, const char* name,
                       const uint8_t* data, size_t size);

// The peer's pointer for this loop, on a picture of `width` x `height` pixels;
// its taps and motion are forgotten. False: it isn't on the picture.
bool input_net_take_pointer(InputNet* net, uint32_t peer, uint32_t width, uint32_t height, InputNetCursor* cursor);

// Whether this peer's pads may use the game's hotkeys on port 1 (SAVE / LOAD
// STATE, FAST FORWARD): the same actions need STREAM access as messages
// (Andrés, 2026-11-20), so a GAMEPAD device can't reach them by its pad
// either. Off until set; call it with each packet (levels change live).
void input_net_set_hotkeys(InputNet* net, InputSystem* system, uint32_t peer, bool allowed);

// Where this peer's pads go on START and whether they may drive the
// interface (Andrés, 2026-12-27): the owner's own devices on the first free
// port, as anybody here, one of them with the interface; invited guests from
// port 2, game only. The frontend decides who is who; this applies it to the peer's pads, now and as they plug in.
// Default (until set): the first free port from 1, game only.
void input_net_set_join(InputNet* net, InputSystem* system, uint32_t peer, const InputNetJoin* join);

// The port of the peer's first pad that's on one, or INPUT_NO_PORT (none
// joined yet, or no port was free: a guest that watches).
int32_t input_net_peer_port(const InputNet* net, const InputSystem* system, uint32_t peer);

// The newest state applied of the peer's first pad (net_input.h's counter; 0:
// no pad): what a frame run now has of it (net_service_submit_frame's inputs).
uint32_t input_net_peer_frame(const InputNet* net, uint32_t peer);

// Whether the peer is silent now (net_access_peer_silent_ms at least
// NET_SESSION_SILENT_MS; call it each frame). Going silent releases
// everything its pads hold; they keep their ports. A state from it (it
// speaks again) ends the silence and applies as usual.
void input_net_set_silent(InputNet* net, InputSystem* system, uint32_t peer, bool silent);

// The peer left (or networking stopped): its pads are unplugged.
void input_net_peer_gone(InputNet* net, InputSystem* system, uint32_t peer);

// The same device came back on another peer before its older session went
// (NetAccessEvent::replaced): its pads move to `to` as they are, on their
// ports (released: nothing stays held from before), with their hotkeys and
// join; `to`'s own (none, normally) are unplugged first. `from` is left empty.
void input_net_move(InputNet* net, InputSystem* system, uint32_t from, uint32_t to);
