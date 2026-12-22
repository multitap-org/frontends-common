// The host's network thread: polls the network, queues the events, starts and
// stops it, the lock (net_service.h). Remote play is net_service_stream.cpp,
// the beacon lookup net_service_beacon.cpp.

#include "net_service.h"

#include <cstring>

#include "host_log.h"
#include "net_build.h"

// One poll: everything NetAccess has for us, copied into the queue.
static void poll_once(NetService* service)
{
    NetAccessEvent event;
    while (net_access_poll(&service->access, &event))
    {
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

static void run(NetService* service)
{
    for (;;)
    {
        service->lock.lock();
        bool running = service->running;
        if (running)
        {
            net_service_beacon_pick_up(service);
            poll_once(service);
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
    // After the thread is gone: nobody picks the lookup up any more.
    service->lock.lock();
    net_beacon_lookup_abandon(&service->beacon_lookup);
    service->lock.unlock();
    net_share_host_stop(&service->share);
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
    net_share_host_set_folders(&service->share, paths);
}
