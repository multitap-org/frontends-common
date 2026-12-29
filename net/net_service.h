#pragma once

// The host's network on its own thread (netcode milestone 6): ENet is polled
// there about every millisecond while a device is connected (NET_SERVICE_POLL_MS),
// not once per frame of the frontend's loop,
// so the round trip doesn't carry up to a frame of waiting, high rates get
// drained in time, and remote play's frames are coded and sent there
// (net_service_stream.cpp) without touching the frontend's loop: AUTO frame
// delay and run-ahead keep their time.
//
// What net_access_poll reports is copied into a queue the frontend drains
// once per loop (net_service_next). Everything else in NetAccess (sending,
// pairing, the device list, levels) is used as before, between
// net_service_lock and net_service_unlock: one mutex guards the whole
// NetAccess, the thread takes it only for its short polls.
//
// Threading: std::thread with a plain function, one std::mutex. The thread
// never calls the frontend or the core.

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "net_access.h"
#include "net_beacon_lookup.h"
#include "net_link_pipe.h"
#include "net_share_folders_lookup.h"
#include "net_share_host.h"
#include "net_stream.h"

constexpr uint32_t NET_SERVICE_QUEUE = 1024;     // events between two drains (input packets included)
// The last slots of the queue are kept for everything but messages (connect,
// disconnect, pairing): a flood of messages of any channel fills the queue
// only up to NET_SERVICE_QUEUE - NET_SERVICE_QUEUE_RESERVE.
constexpr uint32_t NET_SERVICE_QUEUE_RESERVE = 64;
// How long the thread waits between polls, on the host's socket (a packet
// wakes it at once: net_host_wait): NET_SERVICE_POLL_MS while any device is
// connected, since what the frontend sends and the stream's frames wake
// nothing and leave on the next poll (input answers, remote play);
// NET_SERVICE_IDLE_MS while nobody is (review 2026-11-29, transport A19's
// host side: 1000 lock rounds a second with nothing to do). Measured
// 2026-12-01 over loopback (Orange Pi 5 Plus, debug build): the thread idle
// 1.4-1.7 % -> 0.1-0.2 % of a core; with a quiet device connected 1.3 ->
// 1.6-1.7 % (its packets wake it); an app message's round trip client ->
// frontend -> client 2.2 -> 1.4 ms median (its packet wakes the thread
// instead of waiting out a 1 ms sleep).
// Nobody connected, a connection or a discovery request waits for nothing;
// a WebRTC guest's first packets (libdatachannel's threads) and a beacon
// lookup's answer wait at most NET_SERVICE_IDLE_MS.
constexpr uint32_t NET_SERVICE_POLL_MS = 1;
constexpr uint32_t NET_SERVICE_IDLE_MS = 20;

struct NetServiceSlot
{
    NetAccessEvent       event;
    std::vector<uint8_t> data;   // the event's payload, copied (reused: grows, never shrinks)
};

// Remote play (net_stream.h), done on the thread: the frontend hands over
// each frame it shows and the audio of the frames it ran, per source; the
// thread codes each source's frame once (frame_delta.h: one delta for every
// device on that source; a keyframe only for the ones that need it) and
// sends both to the devices streaming it.
//
// A source is one console (Andrés, 2026-12-16: a piccoletto guest plays the
// link cable console of its own port): source 0 is the game's own console,
// source N the link cable's console N + 1. Each streaming device watches one
// source (0 unless the frontend says otherwise); devices on the same source
// share its coding, so a source costs one encoder however many watch it, and
// a source nobody watches costs nothing.
constexpr uint32_t NET_SERVICE_MAX_SOURCES = 8;   // as many as the ports (INPUT_PORT_COUNT)

struct NetServiceSource
{
    // Handed over by the frontend (under `frame_lock`).
    std::vector<uint8_t> pixels;
    uint32_t             width = 0;
    uint32_t             height = 0;
    FramePixelFormat     format = FramePixelFormat::rgb565;
    uint32_t             frame = 0;          // the frontend's loop number
    uint32_t             inputs[NET_MAX_PEERS] = {};   // each peer's newest pad state in it (0: none)
    bool                 video_ready = false;
    std::vector<int16_t> audio;              // stereo pairs since the thread last took them
    uint32_t             audio_frame = 0;
    NetStreamInfo        info;
    NetStreamConsole     console;            // what stream_console says (net_service_set_console)
    uint32_t             console_serial = 0; // counts the changes of `console`
    size_t               reserve_pixels = 0; // room both sides' vectors keep (net_service_reserve_source)
    size_t               reserve_audio = 0;
    // The thread's own.
    std::vector<uint8_t> work_pixels;
    std::vector<int16_t> work_audio;
    FrameDeltaEncoder    encoder;            // the deltas everyone on this source gets
    FrameDeltaEncoder    key_encoder;        // keyframes, for who asks
    std::vector<uint8_t> coded;
    std::vector<uint8_t> key_coded;
    NetStreamInfo        sent_info;          // the last stream_info sent for it
    NetStreamConsole     work_console;       // `console` as the thread took it
    uint32_t             work_console_serial = 0;
};

// What remote play did over the last few seconds, logged by the thread while
// a peer streams ("Stream (host): ..."): enough to tell a host that can't keep
// up (frames handed over, replaced before they were coded, the coding time)
// from a link that can't carry it (what WebRTC still holds to send).
// Counted for each source: a device is told its own console's (Andrés,
// 2026-12-25: with two linked consoles watched, HOST said 120 fps and the
// device THE HOST IS SLOW, since it was sent the 60 of one).
struct NetServiceSourceStats
{
    uint32_t handed = 0;           // frames the frontend handed over
    uint32_t replaced = 0;         // handed over before the thread took the one before
    uint32_t coded = 0;            // frames coded (deltas)
    uint64_t code_ns = 0;          // their coding time
    uint64_t code_max_ns = 0;
};

struct NetServiceStreamStats
{
    double   since = 0.0;          // seconds (steady clock) when this count began
    NetServiceSourceStats sources[NET_SERVICE_MAX_SOURCES];
    // Per peer:
    uint32_t sent[NET_MAX_PEERS] = {};         // frames sent
    uint32_t held[NET_MAX_PEERS] = {};         // not sent: waiting for a keyframe not made yet
    uint32_t too_big[NET_MAX_PEERS] = {};      // not sent: over the chunks a frame may have
    uint32_t send_failed[NET_MAX_PEERS] = {};  // packets the transport refused
    uint64_t bytes[NET_MAX_PEERS] = {};        // video and audio payload sent
    size_t   pending_max[NET_MAX_PEERS] = {};  // the most its stream channel held (WebRTC)
};

struct NetServiceStream
{
    NetServiceSource     sources[NET_SERVICE_MAX_SOURCES];
    // The thread's, but the sources' `handed` / `replaced`: under frame_lock. `stats`
    // for the log (every 5 s), `second` for stream_stats (every second).
    NetServiceStreamStats stats;
    NetServiceStreamStats second;
    std::vector<uint8_t> packet;             // the thread's
    // Per peer, guarded by the service's `lock` (set by the frontend from
    // stream_start / stream_stop / keyframe_request and the ports).
    uint8_t              flags[NET_MAX_PEERS] = {};      // NET_STREAM_WANT_*, 0 = not streaming
    uint8_t              source[NET_MAX_PEERS] = {};     // the source it watches
    bool                 keyframe_wanted[NET_MAX_PEERS] = {};
    bool                 info_wanted[NET_MAX_PEERS] = {};
    bool                 console_wanted[NET_MAX_PEERS] = {};      // stream_console owed (start, a new source)
    uint32_t             console_sent_serial[NET_MAX_PEERS] = {}; // the source's console_serial it was told
};

struct NetService
{
    NetAccess      access;               // guarded by `lock` once started
    std::mutex     lock;
    std::thread    thread;
    bool           running = false;      // read by the thread under `lock`
    NetServiceSlot queue[NET_SERVICE_QUEUE];
    uint32_t       head = 0;             // the oldest queued event
    uint32_t       count = 0;
    uint32_t       dropped = 0;          // messages lost to a full queue (logged once)
    uint32_t       lost_lifecycle = 0;   // other events lost because even the reserve was full (logged once as an error)
    std::vector<uint8_t> current;        // the payload of the event net_service_next last gave
    std::mutex     frame_lock;           // the frame and audio handed over (stream), apart from `lock`
    NetServiceStream stream;
    // The beacon (across the internet): its name's lookup, guarded by `lock`;
    // the service thread picks the answer up (net_service_beacon.cpp).
    NetBeaconLookup beacon_lookup;
    std::string    beacon_text;          // guarded by `lock`
    // piccolo-share: SHARE devices' listings and copies, handled on the
    // thread (never queued for the frontend); guarded by `lock`.
    NetShareHost   share;
    NetShareFoldersLookup share_lookup;  // the folders asked for (`lock`); the service thread picks them up
    // LAN discovery's shared port (net_host_listen_discovery): set before
    // net_service_start, NET_DISCOVERY_PORT in an app, 0 for none (tests,
    // which mustn't answer the real LAN). `discovery_failed`: it was asked
    // for and couldn't be opened (the rest runs; the frontend says so).
    // Written by net_service_start before the thread starts.
    uint16_t       discovery_port = 0;
    bool           discovery_failed = false;
    // Netplay LINK mode (net_link_pipe.h, "Netplay link" below): the host's
    // core's packets, and the sink for what reaches it. Its own locks.
    NetLinkPipe    link;
    double         link_checked = 0.0;   // when the guests' unsent link bytes were last looked at (net_seconds)
};

// Creates the NetAccess (as net_access_create, `info` = this device), opens
// `discovery_port` and starts the thread. Builds are checked with
// net_build_verify (net_build.h).
bool net_service_start(NetService* service, uint16_t port, const NetDeviceInfo* info, const NetKeypair* identity,
                       const char* trust_path);
// Stops the thread and destroys the NetAccess. Safe on a service that
// didn't start.
void net_service_stop(NetService* service);

void net_service_lock(NetService* service);
void net_service_unlock(NetService* service);

// Not locked (net_service_beacon.cpp): across the internet through the beacon `server` ("name",
// "name:port", "[v6]:port"), or off with nullptr / "". Resolved on its own
// thread; the access gets the addresses when it's done (net_access_beacon_status
// says how it goes). Never waits: a lookup still running from an earlier call
// is let go and its answer ignored.
// The same beacon's WebRTC signaling (browsers) starts at once, where the
// build has WebRTC (net_access_signal_status).
void net_service_set_beacon(NetService* service, const char* server);

// Locked: the next queued event, oldest first; its `data` stays valid until
// the next call. False when the queue is empty.
bool net_service_next(NetService* service, NetAccessEvent* event);

// Locked: the shared folders for devices with FILE TRANSFER (piccolo-share):
// the game folders, then SAVES, STATES, SCREENSHOTS, RECORDINGS and CONFIG
// ("" = not shared). Never waits for the disk (a network drive may hang):
// they are looked at on their own thread, and none is shared until then.
void net_service_set_share_folders(NetService* service, const NetShareFolderPaths* paths);

// --- remote play (net_service_stream.cpp) -------------------------------------

// Locked: a peer starts (flags NET_STREAM_WANT_*) or stops (0) streaming. A
// start gets stream_info, stream_console and a keyframe first.
void net_service_set_stream(NetService* service, uint32_t peer, uint8_t flags);
// Locked: the source a peer watches (0 = the game's own console). A change
// sends it that source's stream_info and stream_console, then a keyframe.
// Kept across stream_stop / stream_start; cleared when the peer goes.
void net_service_set_stream_source(NetService* service, uint32_t peer, uint32_t source);
// Locked: the peer lost a frame and needs a keyframe.
void net_service_request_keyframe(NetService* service, uint32_t peer);
// Locked: is any peer streaming? (The frontend hands frames over only then.)
bool net_service_streaming(const NetService* service);

// Not locked (takes `frame_lock` briefly): room for a source's pictures (the
// core's largest, in bytes) and for the audio of a few frames, so handing them
// over in the frame loop doesn't allocate. Only makes room, nothing is filled.
// Cheap when there's enough already: call it before each frame handed over.
void net_service_reserve_source(NetService* service, uint32_t source, size_t picture_bytes, size_t audio_pairs);

// Not locked (takes `frame_lock` briefly): the frame `source` shows now,
// tightly packed in `format`, with its loop number and the stream's info. A
// frame not taken yet is replaced (the thread codes the newest). `inputs`
// (NET_MAX_PEERS of them, or nullptr): each peer's pad state the frame ran
// with, 0 for none (input_net_peer_frame); the device measures its latency
// with it (net_stream.h's input packet).
void net_service_submit_frame(NetService* service, uint32_t source, const uint8_t* pixels, uint32_t width,
                              uint32_t height, FramePixelFormat format, uint32_t frame, const NetStreamInfo* info,
                              const uint32_t* inputs = nullptr);
// Not locked: the audio `source` made in this loop (stereo pairs), added to
// what the thread hasn't sent yet.
void net_service_submit_audio(NetService* service, uint32_t source, const int16_t* samples, size_t count,
                              uint32_t frame);
// Not locked: what stream_console says for `source` (its number and names);
// the peers on it are told when it changes. Call it when it changes, not
// every frame (the names are strings).
void net_service_set_console(NetService* service, uint32_t source, const NetStreamConsole* console);

// --- netplay link ------------------------------------------------------------
//
// A netplay room (net_access_guest_set_netplay, locked, with the link) makes
// the thread a relay (net_guest.h, "Netplay rooms"): each link frame a guest
// sends is routed (net_guest_netplay_route, its `from` already its seat) to
// our core through `link`'s sink and to the other seated guests, sent on from
// the thread (never queued for the frontend). What our core sends
// (net_link_pipe_send(&service->link, to, ...), from any thread, no lock) goes
// out at the next poll, from netpacket client 0. Link frames never come out of
// net_service_next; the room's other events (guest_joined, netplay_core_ok,
// netplay_stopped, netplay_refused, closed) still do, for the screens. The
// sink's peer(seat, on/off) follows what net_access_guest_netplay_ready says
// for each guest, checked at every event and every poll: on once its core
// passed, off when its game stops, it is kicked or refused, or it leaves.
// net_service_stop says no offs: the app forgets its peers itself.
// While a guest is connected the thread polls every NET_SERVICE_POLL_MS and
// a guest's packet wakes it at once, so a packet waits at most about a
// millisecond either way; with nobody there it waits NET_SERVICE_IDLE_MS.

// --- between net_service*.cpp (not for frontends) ---------------------------

// net_service_stream.cpp: a slot's stream state goes with its device; and the
// remote play pass the thread runs after each poll (codes the frame, sends
// video, audio and info per peer).
void net_service_stream_peer_clear(NetServiceStream* stream, uint32_t peer);
void net_service_stream_send(NetService* service);

// net_service_beacon.cpp: with the service's `lock` held, applies a
// finished beacon lookup.
void net_service_beacon_pick_up(NetService* service);
