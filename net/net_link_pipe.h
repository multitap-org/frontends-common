#pragma once

// Netplay LINK mode's packets between the app and the network thread
// (net_guest.h, "Netplay rooms"): the cores' netpacket between piccolos. Each
// service has one (NetService::link on the host, NetClientService::link on a
// guest); the network thread carries the frames, the app only sees packets.
//
// App -> network: net_link_pipe_send puts (to, packet) in an outbox the
// network thread drains at each poll (about every millisecond while anyone is
// connected): on the host the guests the router picks get it, on a guest the
// host does. The outbox is two batches made at creation (one the app fills,
// one the thread sends from, swapped under `lock`): nothing allocates per
// packet. A packet that doesn't fit (more than NET_LINK_PIPE_PACKETS or
// NET_LINK_PIPE_BYTES since the last poll) is dropped and counted.
// net_link_pipe_send_fast is the same for a packet that is only worth
// something now (ROLLBACK's inputs): unreliable, it may be lost or overtaken
// (net_guest.h, NET_GUEST_NETPLAY_FAST_TYPE).
//
// Network -> app: the sink the app sets (net_link_pipe_set_sink).
// - deliver(user, from, data, size): a packet for our core from netpacket
//   client `from` (the host is 0, a guest its seat).
// - peer(user, seat, on): netpacket client `seat` can be reached now (on) or
//   not any more (off). On the host, a guest whose core passed the check, its
//   game stopping, it leaving (closed, kicked, refused); on a guest, the host
//   (seat 0), on when it takes our core and off when that ends or the
//   connection closes. A seat freed and taken again in one poll is off, then
//   on. A new sink is told the peers that are on, at the next poll.
//
// Threads and locks:
// - net_link_pipe_send: any thread, takes `lock` briefly (a leaf: it takes
//   nothing else), so a sink may call it too.
// - The sink runs ON THE NETWORK THREAD, with the service's lock held (and
//   `sink_lock`). It must be quick (copy the packet and return: the core gets
//   it on its own thread), takes its own lock if it needs one, and never calls
//   net_service_lock / net_client_service_lock or net_link_pipe_set_sink.
//   So the app never takes the service's lock while it holds the lock its
//   sink takes (the thread holds them in that order).
// - net_link_pipe_set_sink: the app's thread, never from the sink. It waits
//   for a call in flight, so once it returns the old sink is never called
//   again (set an empty sink before freeing what `user` points at). Don't hold
//   the lock the sink takes while calling it.

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

#include "net_guest.h"

constexpr uint32_t NET_LINK_PIPE_PACKETS = 128;          // packets between two polls
constexpr size_t   NET_LINK_PIPE_BYTES = 128 * 1024;     // their bytes (headers included), at least two of the largest
// The peers the service tracks: NET_MAX_PEERS on the host (by its peer
// slot), one on a guest (the host).
constexpr uint32_t NET_LINK_PIPE_PEERS = 32;
constexpr uint16_t NET_LINK_PIPE_OFF = 0xffff;           // a tracked peer that is off

struct NetLinkSink
{
    void (*deliver)(void* user, uint16_t from, const uint8_t* data, size_t size) = nullptr;
    void (*peer)(void* user, uint16_t seat, bool on) = nullptr;
    void* user = nullptr;
};

// One packet in a batch: a whole link frame ([u16 from][u16 to] + packet,
// `from` written by the thread) at `offset` in the batch's bytes, with
// NET_GUEST_NETPLAY_FAST_TYPE in front of a fast one.
struct NetLinkPipeEntry
{
    uint16_t to = 0;
    bool     fast = false;
    uint32_t offset = 0;
    uint32_t size = 0;
};

struct NetLinkPipeBatch
{
    NetLinkPipeEntry     entries[NET_LINK_PIPE_PACKETS];
    uint32_t             count = 0;
    std::vector<uint8_t> bytes;    // NET_LINK_PIPE_BYTES, sized at creation
    size_t               used = 0;
};

struct NetLinkPipeStats
{
    uint32_t sent = 0;       // packets the app handed over and the thread took
    uint32_t dropped = 0;    // didn't fit in the outbox (or the pipe isn't made)
    uint32_t delivered = 0;  // packets given to the sink
    uint32_t relayed = 0;    // host: frames from a guest passed on to other guests
    uint32_t unrouted = 0;   // frames that had nowhere to go (nobody in that seat, no room, not taken yet)
};

struct NetLinkPipe
{
    std::mutex       lock;          // the batches, `filling`, `made`, `stats` (its `delivered` is the one below)
    NetLinkPipeBatch batches[2];
    uint32_t         filling = 0;   // the batch the app fills; the other is the thread's
    bool             made = false;
    NetLinkPipeStats stats;
    std::mutex       sink_lock;     // the sink, `announced`, `delivered`
    NetLinkSink      sink;
    uint32_t         delivered = 0;
    uint16_t         announced[NET_LINK_PIPE_PEERS] = {};   // per tracked peer: the seat the sink was told is on
};

// Makes the batches (2 x NET_LINK_PIPE_BYTES) and starts the counts over.
// The services do it at their start (until then sends are dropped). True.
bool net_link_pipe_create(NetLinkPipe* pipe);
void net_link_pipe_destroy(NetLinkPipe* pipe);

// Any thread: a packet for netpacket client `to` (NET_GUEST_NETPLAY_BROADCAST:
// everybody else; on a guest anything goes to the host, which routes it).
// False (and counted) when it doesn't fit, is over
// NET_GUEST_NETPLAY_MAX_PACKET or the pipe isn't made.
bool net_link_pipe_send(NetLinkPipe* pipe, uint16_t to, const uint8_t* data, size_t size);
// The same, unreliable: at most NET_GUEST_NETPLAY_MAX_FAST bytes.
bool net_link_pipe_send_fast(NetLinkPipe* pipe, uint16_t to, const uint8_t* data, size_t size);

// The app's thread, never from the sink (above). An empty sink (all nullptr)
// stops the calls.
void net_link_pipe_set_sink(NetLinkPipe* pipe, const NetLinkSink* sink);

// Any thread: the counts so far.
void net_link_pipe_stats(NetLinkPipe* pipe, NetLinkPipeStats* stats);

// --- for the network threads (net_service.cpp, net_client_service.cpp) -------

// Swaps the batches: the app's becomes the thread's (returned, valid until
// the next take) and the app gets the other one, emptied. Counts them sent.
NetLinkPipeBatch* net_link_pipe_take(NetLinkPipe* pipe);
// Calls the sink's deliver (if any), counts it.
void net_link_pipe_deliver(NetLinkPipe* pipe, uint16_t from, const uint8_t* data, size_t size);
// What each tracked peer is now (`seats[i]`: its seat, NET_LINK_PIPE_OFF when
// it can't take link traffic), `count` <= NET_LINK_PIPE_PEERS of them: the sink
// is told what changed since the last call, every off before any on.
void net_link_pipe_reconcile(NetLinkPipe* pipe, const uint16_t* seats, uint32_t count);
void net_link_pipe_count_relayed(NetLinkPipe* pipe);
void net_link_pipe_count_unrouted(NetLinkPipe* pipe);
