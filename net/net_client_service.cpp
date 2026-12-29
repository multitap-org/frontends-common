// The client's network thread (piccoletto): polls, turns the stream's packets
// into pictures, counts a speed test's data, queues the events, asks for
// keyframes (net_client_service.h).
// The stream's audio is net_client_service_audio.cpp.

#include "net_client_service.h"

#include <chrono>
#include <cstring>

#include <SDL3/SDL_thread.h>

#include "net_build.h"
#include "host_log.h"

// --- remote play, on the thread (under `lock`) --------------------------------

// The picture and the counts start over (a new stream, or none).
static void stream_reset(NetClientService* service)
{
    NetClientServiceStream* stream = &service->stream;
    stream->receiver.assembling = false;
    stream->receiver.need_keyframe = true;
    stream->receiver.asked = false;
    stream->receiver.decoder.has_frame = false;
    // The frame numbers start over too: a stream that restarts (the host
    // restarted, or this is another host) counts from its own loop number,
    // which may be lower than the last one shown. Left alone, every packet
    // would be taken for a late piece of a frame already shown and dropped
    // silently, with no keyframe request, until the new number caught up.
    stream->receiver.shown = 0;
    stream->receiver.last_shown = 0;
    stream->receiver.frame = 0;
    stream->input_frame = 0;
    stream->input = 0;
    stream->last_request = -1.0;
    stream->has_info = false;
    stream->stats = NetClientStreamStats{};
    net_client_service_audio_close(stream);
    service->frame_lock.lock();
    stream->first = 0;
    stream->count = 0;
    stream->skipped = 0;
    service->frame_lock.unlock();
}

// Drops the oldest queued picture (under `frame_lock`).
static void drop_oldest(NetClientServiceStream* stream)
{
    stream->first = (stream->first + 1) % NET_CLIENT_SERVICE_FRAMES;
    stream->count--;
    stream->skipped++;
}

static void stream_packet(NetClientService* service, const uint8_t* data, size_t size)
{
    NetClientServiceStream* stream = &service->stream;
    if (stream->flags == 0)
    {
        return;   // stopped: what's still on the way
    }
    stream->stats.bytes += size;
    NetStreamAudio audio;
    if (net_stream_read_audio(data, size, &audio, &stream->audio_storage))
    {
        net_client_service_audio_play(stream, &audio);
        return;
    }
    if (net_stream_read_input(data, size, &stream->input_frame, &stream->input))
    {
        return;   // its frame comes behind it
    }
    uint32_t last_frame = stream->receiver.last_shown;
    bool had_frame = stream->stats.frames > 0;
    std::chrono::steady_clock::time_point decoding = std::chrono::steady_clock::now();
    NetStreamResult result = net_stream_receive_video(&stream->receiver, data, size);
    stream->stats.lost = stream->receiver.lost;
    if (result != NetStreamResult::frame)
    {
        return;
    }
    uint64_t ns = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - decoding).count());
    stream->stats.decode_ns += ns;
    stream->stats.decode_max_ns = ns > stream->stats.decode_max_ns ? ns : stream->stats.decode_max_ns;
    // The host numbers its loops: a span of 2 per whole frame here is a host
    // sending every other one (or the rest lost: `lost` says which).
    uint32_t span = had_frame ? stream->receiver.last_shown - last_frame : 1;
    stream->stats.host_frames += span < 1000 ? span : 1;
    stream->stats.frames++;
    const FrameDeltaDecoder* decoder = &stream->receiver.decoder;
    service->frame_lock.lock();
    if (stream->count == NET_CLIENT_SERVICE_FRAMES)
    {
        drop_oldest(stream);   // the app isn't taking them (a stall)
    }
    NetClientServiceFrame* slot = &stream->frames[(stream->first + stream->count) % NET_CLIENT_SERVICE_FRAMES];
    slot->pixels.resize(decoder->frame.size());   // grows to the largest picture once, then stays
    std::memcpy(slot->pixels.data(), decoder->frame.data(), decoder->frame.size());
    slot->width = decoder->width;
    slot->height = decoder->height;
    slot->format = decoder->format;
    slot->frame = stream->receiver.frame;
    slot->input = stream->input_frame == slot->frame ? stream->input : 0;
    slot->info = stream->info;
    stream->count++;
    stream->stats.skipped = stream->skipped;
    service->frame_lock.unlock();
}

// A lost frame: ask for a keyframe, at most every NET_CLIENT_SERVICE_KEYFRAME_SECONDS
// (the receiver drops deltas meanwhile; the request stays owed until then).
static void stream_ask_keyframe(NetClientService* service)
{
    NetClientServiceStream* stream = &service->stream;
    if (stream->flags == 0 || !stream->receiver.asked)
    {
        return;
    }
    double now = net_seconds();
    if (stream->last_request >= 0.0 && now - stream->last_request < NET_CLIENT_SERVICE_KEYFRAME_SECONDS)
    {
        return;
    }
    uint8_t request = NET_STREAM_KEYFRAME_REQUEST;
    if (net_client_send(&service->client, NetChannel::control, &request, 1))
    {
        stream->receiver.asked = false;
        stream->last_request = now;
        stream->stats.keyframe_requests++;
    }
}

// --- the thread ---------------------------------------------------------------

static void queue_event(NetClientService* service, const NetClientEvent* event)
{
    // The last NET_CLIENT_SERVICE_QUEUE_RESERVE slots are for the events about
    // the connection (ready, caps, refused, closed...): a host pushing
    // messages (settings, devices, results) while the app is stalled must
    // not push out `closed` or `refused`, which the app needs to tell the
    // user the connection is gone.
    bool message = event->type == NetClientEventType::message;
    bool full = message ? service->count >= NET_CLIENT_SERVICE_QUEUE - NET_CLIENT_SERVICE_QUEUE_RESERVE
                        : service->count == NET_CLIENT_SERVICE_QUEUE;
    if (full)
    {
        // The app hasn't drained for a long while (a stall): the newest is dropped.
        if (service->dropped++ == 0)
        {
            host_log(LogLevel::warning, "Network: event queue full, events dropped");
        }
        return;
    }
    NetClientServiceSlot* slot = &service->queue[(service->head + service->count) % NET_CLIENT_SERVICE_QUEUE];
    slot->event = *event;
    slot->data.resize(event->size);
    if (event->size > 0)
    {
        std::memcpy(slot->data.data(), event->data, event->size);
    }
    slot->event.data = nullptr;   // set again when it's handed out
    service->count++;
}

// --- netplay link, on the thread (under `lock`) --------------------------------

// The host can take link traffic now: it took our core.
static bool link_ready(const NetClient* client)
{
    return client->state == NetClientState::ready && client->guest && client->netplay && client->netplay_core_ok;
}

static void link_reconcile(NetClientService* service)
{
    uint16_t seat = link_ready(&service->client) ? NET_GUEST_NETPLAY_HOST : NET_LINK_PIPE_OFF;
    net_link_pipe_reconcile(&service->link, &seat, 1);
}

// A frame, reliable (link) or fast (input).
static bool is_link_frame(const NetClientEvent* event)
{
    return event->type == NetClientEventType::message &&
           (event->channel == NetChannel::link ||
            (event->channel == NetChannel::input && event->size > 0 && event->data[0] == NET_GUEST_NETPLAY_FAST_TYPE));
}

static void link_receive(NetClientService* service, bool fast, const uint8_t* data, size_t size)
{
    uint16_t from = 0;
    uint16_t to = 0;
    const uint8_t* packet = nullptr;
    size_t packet_size = 0;
    bool read = fast ? net_guest_read_netplay_fast(data, size, &from, &to, &packet, &packet_size)
                     : net_guest_read_netplay_frame(data, size, &from, &to, &packet, &packet_size);
    if (!read)
    {
        net_link_pipe_count_unrouted(&service->link);
        return;
    }
    net_link_pipe_deliver(&service->link, from, packet, packet_size);
}

// What our core sent since the last poll, to the host, with our seat in
// `from` (the host writes it anyway).
static void link_drain(NetClientService* service)
{
    NetLinkPipeBatch* batch = net_link_pipe_take(&service->link);
    bool ready = link_ready(&service->client);
    uint16_t seat = service->client.netplay_seat;
    for (uint32_t i = 0; i < batch->count; i++)
    {
        const NetLinkPipeEntry* entry = &batch->entries[i];
        uint8_t* frame = batch->bytes.data() + entry->offset;
        uint8_t* from = entry->fast ? frame + 1 : frame;   // after a fast one's type
        from[0] = static_cast<uint8_t>(seat & 0xffu);
        from[1] = static_cast<uint8_t>(seat >> 8);
        NetChannel channel = entry->fast ? NetChannel::input : NetChannel::link;
        if (!ready || !net_client_send(&service->client, channel, frame, entry->size))
        {
            net_link_pipe_count_unrouted(&service->link);
        }
    }
}

// One poll: the stream, a speed test's data and link frames taken here,
// everything else into the queue.
static void poll_once(NetClientService* service)
{
    NetClientServiceStream* stream = &service->stream;
    NetClientEvent event;
    while (net_client_poll(&service->client, &event))
    {
        if (is_link_frame(&event))
        {
            link_receive(service, event.channel == NetChannel::input, event.data, event.size);
            continue;
        }
        if (event.type != NetClientEventType::message)
        {
            // core_ok, closed, refused: before any frame after it.
            link_reconcile(service);
        }
        if (event.type == NetClientEventType::message && event.channel == NetChannel::stream)
        {
            stream_packet(service, event.data, event.size);
            continue;
        }
        if (event.type == NetClientEventType::message && event.channel == NetChannel::control && event.size > 0 &&
            event.data[0] == NET_STREAM_INFO)
        {
            NetStreamInfo info;
            if (net_stream_read_info(event.data, event.size, &info))
            {
                stream->info = info;
                stream->has_info = true;
            }
            continue;
        }
        // Speed test data: counted here, never queued (thousands of packets a
        // second would push the host's speed_report out of the queue).
        if (event.type == NetClientEventType::message && event.channel == NetChannel::input &&
            net_speed_receive(&service->speed, event.data, event.size, net_seconds()))
        {
            continue;
        }
        if (event.type == NetClientEventType::closed || event.type == NetClientEventType::refused)
        {
            stream->flags = 0;
            stream_reset(service);
        }
        queue_event(service, &event);
    }
    stream_ask_keyframe(service);
    if (stream->audio_open)
    {
        stream->stats.audio_queued_ms = audio_output_queued_ms(&stream->audio);
    }
}

static void run(NetClientService* service)
{
    for (;;)
    {
        service->lock.lock();
        bool running = service->running;
        if (running)
        {
            poll_once(service);
            // net_client_guest_send_stopped and closes come from the app between polls.
            link_reconcile(service);
            link_drain(service);
        }
        service->lock.unlock();
        if (!running)
        {
            // The audio uses SDL on this thread, which SDL didn't start: its
            // per-thread data (the error buffer) is freed only when asked.
            SDL_CleanupTLS();
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(NET_CLIENT_SERVICE_POLL_MS));
    }
}

bool net_client_service_start(NetClientService* service, const NetKeypair* identity, const NetDeviceInfo* info,
                              const char* trust_path)
{
    service->head = 0;
    service->count = 0;
    service->dropped = 0;
    service->speed = NetSpeedReceiver{};
    service->stream.flags = 0;
    if (!net_client_create(&service->client, identity, info, trust_path))
    {
        net_client_destroy(&service->client);
        return false;
    }
    net_client_set_verify_build(&service->client, net_build_verify, nullptr);
    net_link_pipe_create(&service->link);
    service->running = true;
    service->thread = std::thread(run, service);
    return true;
}

void net_client_service_stop(NetClientService* service)
{
    if (service->thread.joinable())
    {
        service->lock.lock();
        service->running = false;
        service->lock.unlock();
        service->thread.join();
    }
    net_client_service_audio_close(&service->stream);
    net_link_pipe_destroy(&service->link);
    net_client_destroy(&service->client);
    service->count = 0;
}

void net_client_service_lock(NetClientService* service)
{
    service->lock.lock();
}

void net_client_service_unlock(NetClientService* service)
{
    service->lock.unlock();
}

bool net_client_service_next(NetClientService* service, NetClientEvent* event)
{
    if (service->count == 0)
    {
        return false;
    }
    NetClientServiceSlot* slot = &service->queue[service->head];
    service->head = (service->head + 1) % NET_CLIENT_SERVICE_QUEUE;
    service->count--;
    // The payload moves to `current` (no copy): the slot gets `current`'s
    // old buffer to reuse.
    service->current.swap(slot->data);
    *event = slot->event;
    event->data = service->current.empty() ? nullptr : service->current.data();
    return true;
}

void net_client_service_netplay(NetClientService* service, NetClientServiceNetplay* netplay)
{
    const NetClient* client = &service->client;
    *netplay = NetClientServiceNetplay{};
    if (client->state != NetClientState::ready || !client->guest || !client->netplay)
    {
        return;
    }
    netplay->room = true;
    netplay->info = client->netplay_room;
    netplay->seat = client->netplay_seat;
    netplay->core_ok = client->netplay_core_ok;
    netplay->unverified = client->netplay_unverified;
}

// ---------------------------------------------------------------------------
// Remote play
// ---------------------------------------------------------------------------

bool net_client_service_set_stream(NetClientService* service, uint8_t flags)
{
    stream_reset(service);
    service->stream.flags = 0;
    if (service->client.state != NetClientState::ready)
    {
        return false;
    }
    uint8_t message[8];
    size_t size = 0;
    if (flags != 0)
    {
        size = net_stream_write_start(message, sizeof(message), flags);
    }
    else
    {
        message[0] = NET_STREAM_STOP;
        size = 1;
    }
    if (size == 0 || !net_client_send(&service->client, NetChannel::control, message, size))
    {
        return false;
    }
    service->stream.flags = flags;
    return true;
}

void net_client_service_stream_stats(NetClientService* service, NetClientStreamStats* stats)
{
    *stats = service->stream.stats;
}

bool net_client_service_take_frame(NetClientService* service, std::vector<uint8_t>* pixels, uint32_t* width,
                                   uint32_t* height, FramePixelFormat* format, uint32_t* frame, NetStreamInfo* info,
                                   uint32_t* input)
{
    service->frame_lock.lock();
    NetClientServiceStream* stream = &service->stream;
    while (stream->count > stream->depth)
    {
        drop_oldest(stream);
    }
    bool fresh = stream->count > 0;
    if (fresh)
    {
        NetClientServiceFrame* slot = &stream->frames[stream->first];
        pixels->swap(slot->pixels);
        *width = slot->width;
        *height = slot->height;
        *format = slot->format;
        *frame = slot->frame;
        *info = slot->info;
        if (input != nullptr)
        {
            *input = slot->input;
        }
        stream->first = (stream->first + 1) % NET_CLIENT_SERVICE_FRAMES;
        stream->count--;
    }
    service->frame_lock.unlock();
    return fresh;
}

void net_client_service_set_frame_queue(NetClientService* service, uint32_t depth)
{
    depth = depth < 1 ? 1 : (depth > NET_CLIENT_SERVICE_FRAMES ? NET_CLIENT_SERVICE_FRAMES : depth);
    service->frame_lock.lock();
    service->stream.depth = depth;
    service->frame_lock.unlock();
}
