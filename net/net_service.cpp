// The host's network thread: polls the network, queues the events, starts and
// stops it, the lock (net_service.h). Remote play is net_service_stream.cpp,
// the beacon lookup net_service_beacon.cpp.

#include "net_service.h"

#include <cstring>

#include "host_log.h"
#include "net_build.h"

// --- netplay link (net_service.h), with the lock held -------------------------

static_assert(NET_LINK_PIPE_PEERS >= NET_MAX_PEERS, "the link pipe tracks every peer slot");

// Tells the sink which guests can take link traffic now (by peer slot: a seat
// may already be another guest's, net_access.h).
static void link_reconcile(NetService* service)
{
    uint16_t seats[NET_MAX_PEERS];
    for (uint32_t i = 0; i < NET_MAX_PEERS; i++)
    {
        seats[i] = net_access_guest_netplay_ready(&service->access, i)
                       ? static_cast<uint16_t>(net_access_guest_netplay_seat(&service->access, i))
                       : NET_LINK_PIPE_OFF;
    }
    net_link_pipe_reconcile(&service->link, seats, NET_MAX_PEERS);
}

// The link channel is reliable, so what a guest doesn't take waits here, and
// a silent one is held for NET_SESSION_HOLD_MS: its queue would only grow,
// and arrive late in one burst that no core can use. A core sends a few KB a
// second: past LINK_PENDING_MAX the guest is let go. Looked at a few times a
// second (counting the queue isn't free).
constexpr size_t LINK_PENDING_MAX = 256 * 1024;
constexpr double LINK_CHECK_SECONDS = 0.25;

static void link_drop_stalled(NetService* service)
{
    double now = net_seconds();
    if (!service->access.netplay || now - service->link_checked < LINK_CHECK_SECONDS)
    {
        return;
    }
    service->link_checked = now;
    for (uint32_t i = 0; i < NET_MAX_PEERS; i++)
    {
        if (net_access_guest_netplay_ready(&service->access, i) &&
            net_access_peer_pending(&service->access, i) > LINK_PENDING_MAX)
        {
            net_access_guest_drop_stalled(&service->access, i);
        }
    }
}

// Sends `frame` as it is to the guests in `route`'s seats, on the channel it
// is written for (input for a fast one).
static void link_send_seats(NetService* service, const NetGuestNetplayRoute* route, bool fast, const uint8_t* frame,
                            size_t size)
{
    NetChannel channel = fast ? NetChannel::input : NetChannel::link;
    for (uint32_t i = 0; i < route->count; i++)
    {
        uint32_t peer = net_access_guest_netplay_peer(&service->access, route->seats[i]);
        if (peer != NET_NO_PEER)
        {
            net_access_send(&service->access, peer, channel, frame, size);
        }
    }
}

// A frame, reliable (link) or fast (input). A fast one only from a seated
// guest, whose seat NetAccess wrote in it: from any other device it's a pad
// packet of no kind we know.
static bool is_link_frame(const NetAccessEvent* event)
{
    return event->type == NetAccessEventType::message &&
           (event->channel == NetChannel::link ||
            (event->channel == NetChannel::input && event->netplay_seat != 0 && event->size > 0 &&
             event->data[0] == NET_GUEST_NETPLAY_FAST_TYPE));
}

// A guest's frame (its `from` already its seat): to our core and to the
// other guests the router picks, straight from here.
static void link_relay(NetService* service, const NetAccessEvent* event)
{
    uint16_t from = 0;
    uint16_t to = 0;
    const uint8_t* packet = nullptr;
    size_t packet_size = 0;
    bool fast = event->channel == NetChannel::input;
    bool read = fast ? net_guest_read_netplay_fast(event->data, event->size, &from, &to, &packet, &packet_size)
                     : net_guest_read_netplay_frame(event->data, event->size, &from, &to, &packet, &packet_size);
    if (!service->access.netplay || !read)
    {
        net_link_pipe_count_unrouted(&service->link);
        return;
    }
    uint16_t seated[NET_GUEST_NETPLAY_MAX_SEATS];
    uint32_t count = net_access_guest_netplay_seated(&service->access, seated);
    NetGuestNetplayRoute route;
    net_guest_netplay_route(from, to, seated, count, &route);
    if (route.local)
    {
        net_link_pipe_deliver(&service->link, from, packet, packet_size);
    }
    link_send_seats(service, &route, fast, event->data, event->size);
    for (uint32_t i = 0; i < route.count; i++)
    {
        net_link_pipe_count_relayed(&service->link);
    }
    if (!route.local && route.count == 0)
    {
        net_link_pipe_count_unrouted(&service->link);
    }
}

// What our core sent since the last poll, from netpacket client 0 (the
// pipe wrote it in the frames).
static void link_drain(NetService* service)
{
    NetLinkPipeBatch* batch = net_link_pipe_take(&service->link);
    if (batch->count == 0)
    {
        return;
    }
    uint16_t seated[NET_GUEST_NETPLAY_MAX_SEATS];
    uint32_t count = service->access.netplay ? net_access_guest_netplay_seated(&service->access, seated) : 0;
    for (uint32_t i = 0; i < batch->count; i++)
    {
        const NetLinkPipeEntry* entry = &batch->entries[i];
        NetGuestNetplayRoute route;
        net_guest_netplay_route(NET_GUEST_NETPLAY_HOST, entry->to, seated, count, &route);
        if (route.count == 0)
        {
            net_link_pipe_count_unrouted(&service->link);
            continue;
        }
        link_send_seats(service, &route, entry->fast, batch->bytes.data() + entry->offset, entry->size);
    }
}

// One poll: everything NetAccess has for us, copied into the queue (link
// frames relayed here instead).
static void poll_once(NetService* service)
{
    NetAccessEvent event;
    while (net_access_poll(&service->access, &event))
    {
        if (is_link_frame(&event))
        {
            link_relay(service, &event);
            continue;
        }
        if (event.type != NetAccessEventType::message)
        {
            // A guest's core passing, its game stopping, a refusal, a close:
            // before any frame that comes after it.
            link_reconcile(service);
        }
        if (net_share_host_handle(&service->share, &service->access, &event))
        {
            continue;   // piccolo-share's, handled here
        }
        if (event.type == NetAccessEventType::closed)
        {
            net_share_host_peer_closed(&service->share, event.peer);
        }
        // A device that leaves, or a new one in a slot (the events come before
        // any message of that device, so a stream_start it sends right after
        // is queued after this and applied by the frontend later).
        if (event.type == NetAccessEventType::closed || event.type == NetAccessEventType::authorized ||
            event.type == NetAccessEventType::paired || event.type == NetAccessEventType::guest_joined)
        {
            net_service_stream_peer_clear(&service->stream, event.peer);
        }
        // The last NET_SERVICE_QUEUE_RESERVE slots are for the events about
        // connections (closed, authorized, paired, guest_joined, pairing...),
        // never for a message: a flood of pad packets, or of any other
        // message from a chatty or hostile device (control, settings, content
        // requests), must not push out `closed` (the frontend's per-device
        // cleanup hangs off it), connects or pairing.
        bool message = event.type == NetAccessEventType::message;
        if (message && service->count >= NET_SERVICE_QUEUE - NET_SERVICE_QUEUE_RESERVE)
        {
            // The frontend hasn't drained for a long while (a stall): the
            // newest message is dropped; pads repeat their last states anyway.
            if (service->dropped++ == 0)
            {
                host_log(LogLevel::warning, "Network: event queue full, messages dropped");
            }
            continue;
        }
        if (service->count == NET_SERVICE_QUEUE)
        {
            // Even the reserve is full (a stall of minutes): something that
            // matters is lost. Logged once, like the warning above.
            if (service->lost_lifecycle++ == 0)
            {
                host_log(LogLevel::error, "Network: event queue full, lifecycle events lost (connections, pairing)");
            }
            continue;
        }
        NetServiceSlot* slot = &service->queue[(service->head + service->count) % NET_SERVICE_QUEUE];
        slot->event = event;
        slot->data.resize(event.size);
        if (event.size > 0)
        {
            std::memcpy(slot->data.data(), event.data, event.size);
        }
        slot->event.data = nullptr;   // set again when it's handed out
        service->count++;
    }
}

// With the lock held: is any device connected (a handshake, pairing, a
// paired device or a guest)? Then the thread keeps NET_SERVICE_POLL_MS:
// what the frontend sends (input answers, game state) and the stream leave
// on the next poll, and nothing on the socket wakes the wait for those. A
// paired link doesn't count (net_access.h: a phone at home holds one all the
// time, and it only pings every 150 ms: NET_SERVICE_IDLE_MS is plenty).
static bool anyone_connected(const NetService* service)
{
    for (uint32_t i = 0; i < NET_MAX_PEERS; i++)
    {
        NetAccessPeerState state = service->access.peers[i].state;
        bool link = state == NetAccessPeerState::link || service->access.peers[i].link;
        if (!link && (service->access.session.peers[i].connected || state != NetAccessPeerState::none))
        {
            return true;
        }
    }
    return false;
}

// With `lock` held, from the service's thread: the shared folders, once looked at.
static void share_folders_pick_up(NetService* service)
{
    NetShareFolders folders;
    if (net_share_folders_lookup_take(&service->share_lookup, &folders))
    {
        net_share_host_take_folders(&service->share, &folders);
    }
}

static void run(NetService* service)
{
    for (;;)
    {
        service->lock.lock();
        bool running = service->running;
        if (running)
        {
            net_service_beacon_pick_up(service);
            share_folders_pick_up(service);
            poll_once(service);
            link_drop_stalled(service);
            // Kicks and the room's end come from the frontend between polls.
            link_reconcile(service);
            link_drain(service);
        }
        service->lock.unlock();
        uint32_t wait = NET_SERVICE_POLL_MS;
        if (running)
        {
            net_service_stream_send(service);
            // Copies after the stream: they wait while anyone plays remotely.
            service->lock.lock();
            net_share_host_pump(&service->share, &service->access, net_service_streaming(service));
            wait = anyone_connected(service) ? NET_SERVICE_POLL_MS : NET_SERVICE_IDLE_MS;
            service->lock.unlock();
        }
        if (!running)
        {
            return;
        }
        // On the socket, without the lock: a packet (a device connecting, its
        // input, a discovery request) wakes the thread at once. The socket
        // lives as long as the access (net_service_stop destroys it after
        // joining this thread).
        net_host_wait(&service->access.session.host, wait);
    }
}

bool net_service_start(NetService* service, uint16_t port, const NetDeviceInfo* info, const NetKeypair* identity,
                       const char* trust_path)
{
    service->head = 0;
    service->count = 0;
    service->dropped = 0;
    service->lost_lifecycle = 0;
    service->discovery_failed = false;
    for (uint32_t peer = 0; peer < NET_MAX_PEERS; peer++)
    {
        net_service_stream_peer_clear(&service->stream, peer);
    }
    for (uint32_t s = 0; s < NET_SERVICE_MAX_SOURCES; s++)
    {
        NetServiceSource* source = &service->stream.sources[s];
        source->encoder = FrameDeltaEncoder{};
        source->key_encoder = FrameDeltaEncoder{};
        source->sent_info = NetStreamInfo{};
    }
    if (!net_access_create(&service->access, port, info, identity, trust_path))
    {
        net_access_destroy(&service->access);
        return false;
    }
    net_access_set_verify_build(&service->access, net_build_verify, nullptr);
    service->discovery_failed = service->discovery_port != 0 &&
                                !net_host_listen_discovery(&service->access.session.host, service->discovery_port);
    net_share_host_start(&service->share);
    net_link_pipe_create(&service->link);
    service->running = true;
    service->thread = std::thread(run, service);
    return true;
}

void net_service_stop(NetService* service)
{
    if (service->thread.joinable())
    {
        service->lock.lock();
        service->running = false;
        service->lock.unlock();
        service->thread.join();
    }
    // After the thread is gone: nobody picks the lookups up any more.
    service->lock.lock();
    net_beacon_lookup_abandon(&service->beacon_lookup);
    net_share_folders_lookup_abandon(&service->share_lookup);
    service->lock.unlock();
    net_share_host_stop(&service->share);
    net_link_pipe_destroy(&service->link);
    net_access_destroy(&service->access);
    service->count = 0;
}

void net_service_lock(NetService* service)
{
    service->lock.lock();
}

void net_service_unlock(NetService* service)
{
    service->lock.unlock();
}

bool net_service_next(NetService* service, NetAccessEvent* event)
{
    if (service->count == 0)
    {
        return false;
    }
    NetServiceSlot* slot = &service->queue[service->head];
    service->head = (service->head + 1) % NET_SERVICE_QUEUE;
    service->count--;
    // The payload moves to `current` (no copy): the slot gets `current`'s
    // old buffer to reuse.
    service->current.swap(slot->data);
    *event = slot->event;
    event->data = service->current.empty() ? nullptr : service->current.data();
    return true;
}

void net_service_set_share_folders(NetService* service, const NetShareFolderPaths* paths)
{
    NetShareFolders none;
    net_share_host_take_folders(&service->share, &none);   // one no longer shared is gone at once
    net_share_folders_lookup_start(&service->share_lookup, paths);
}
