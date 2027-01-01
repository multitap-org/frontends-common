// Remote play on the host's thread: codes the frame each source handed over
// and sends video, audio, stream info and stream console per peer, each peer
// from the source it watches (net_service.h). The thread itself is
// net_service.cpp.

#include "net_service.h"

#include <chrono>
#include <cstring>

#include "host_log.h"

// The most net_service_reserve_source sets aside for a picture (1920x1080, 4
// bytes a pixel): some cores name a far larger maximum than they ever show.
constexpr size_t RESERVE_PICTURE_MOST = static_cast<size_t>(1920) * 1080 * 4;

// A slot's stream state goes with its device. The frontend clears it too
// (net_service_set_stream on the events), but only when it drains the queue,
// which may be much later, and the queue can lose events: meanwhile the
// thread would send the game's video and audio to whoever takes the slot
// next, with no STREAM access checked (net_access_send only asks for an
// authorized peer).
void net_service_stream_peer_clear(NetServiceStream* stream, uint32_t peer)
{
    if (peer >= NET_MAX_PEERS)
    {
        return;
    }
    stream->flags[peer] = 0;
    stream->source[peer] = 0;
    stream->keyframe_wanted[peer] = false;
    stream->info_wanted[peer] = false;
    stream->console_wanted[peer] = false;
    stream->console_sent_serial[peer] = 0;
}

static bool same_info(const NetStreamInfo* a, const NetStreamInfo* b)
{
    return a->width == b->width && a->height == b->height && a->format == b->format && a->aspect == b->aspect &&
           a->fps == b->fps && a->sample_rate == b->sample_rate;
}

// The counts of what remote play did, kept twice: `stats` for the log and
// `second` for the devices (NetServiceStream).
static void count_handed(NetServiceSourceStats* counts, bool replaced)
{
    counts->handed++;
    counts->replaced += replaced ? 1 : 0;   // the thread hadn't taken the last one
}

static void count_coded(NetServiceSourceStats* counts, uint64_t ns)
{
    counts->coded++;
    counts->code_ns += ns;
    counts->code_max_ns = ns > counts->code_max_ns ? ns : counts->code_max_ns;
}

// One peer's part of a coded frame: sent, held for a keyframe, or too big.
static void count_peer_frame(NetServiceStreamStats* counts, uint32_t peer, bool sent, bool held, size_t pending)
{
    counts->sent[peer] += sent ? 1 : 0;
    counts->held[peer] += held ? 1 : 0;
    counts->too_big[peer] += !held && !sent ? 1 : 0;
    counts->pending_max[peer] = pending > counts->pending_max[peer] ? pending : counts->pending_max[peer];
}

// What one source has for this pass, taken under `frame_lock`.
struct SourceTake
{
    bool             video = false;
    uint32_t         width = 0;
    uint32_t         height = 0;
    FramePixelFormat format = FramePixelFormat::rgb565;
    uint32_t         frame = 0;
    uint32_t         inputs[NET_MAX_PEERS] = {};
    uint32_t         audio_frame = 0;
    NetStreamInfo    info;
};

// Under `frame_lock`: the frame and audio the frontend handed over move to
// the thread's side. The last stream_info handed over is taken even when
// there is no new frame: audio goes out with its sample rate. A piece sent
// with rate 0 (audio submitted before the frame, or a core repeating frames)
// is thrown away by the client (net_client_service_audio.cpp), a dropout
// every time. A new stream_console is copied only when it changed.
static void source_take(NetServiceSource* source, SourceTake* take)
{
    // The thread's vectors get the reservation too (net_service_reserve_source):
    // the swaps below hand them to the frontend. What they hold is old: dropped,
    // not copied.
    if (source->work_pixels.capacity() < source->reserve_pixels)
    {
        source->work_pixels.clear();
        source->work_pixels.reserve(source->reserve_pixels);
    }
    source->work_audio.clear();
    if (source->work_audio.capacity() < source->reserve_audio)
    {
        source->work_audio.reserve(source->reserve_audio);
    }
    if (source->video_ready)
    {
        source->pixels.swap(source->work_pixels);
        take->width = source->width;
        take->height = source->height;
        take->format = source->format;
        take->frame = source->frame;
        std::memcpy(take->inputs, source->inputs, sizeof(take->inputs));
        source->video_ready = false;
        take->video = true;
    }
    take->info = source->info;
    source->work_audio.swap(source->audio);
    take->audio_frame = source->audio_frame;
    if (source->work_console_serial != source->console_serial)
    {
        source->work_console = source->console;
        source->work_console_serial = source->console_serial;
    }
}

// Sends one coded frame to a peer in chunks; false when the frame had no
// chunk to send.
static bool send_video(NetService* service, uint32_t peer, uint32_t frame, bool keyframe, const uint8_t* coded,
                       size_t size)
{
    NetServiceStream* stream = &service->stream;
    uint8_t* packet = stream->packet.data();
    uint32_t chunks = net_stream_chunk_count(size);
    for (uint32_t chunk = 0; chunk < chunks; chunk++)
    {
        size_t packet_size = net_stream_write_video(packet, stream->packet.size(), frame, keyframe, coded, size, chunk);
        if (packet_size == 0)
        {
            // Nothing was written: a frame over NET_STREAM_MAX_CHUNKS (a
            // noisy picture's keyframe) has no chunk to send. Not a 0-byte
            // packet per chunk: the frame is skipped, and a keyframe stays
            // wanted.
            return false;
        }
        if (!net_access_send(&service->access, peer, NetChannel::stream, packet, packet_size))
        {
            stream->stats.send_failed[peer]++;
            stream->second.send_failed[peer]++;
        }
        stream->stats.bytes[peer] += packet_size;
        stream->second.bytes[peer] += packet_size;
    }
    return true;
}

// One source's pass: codes its frame when a peer on it wants video, then
// sends each peer on it what it is owed. Takes `lock` itself.
static void source_send(NetService* service, uint32_t index, const SourceTake* take)
{
    NetServiceStream* stream = &service->stream;
    NetServiceSource* source = &stream->sources[index];
    // Nothing new: no lock taken (the thread polls every millisecond). An
    // owed stream_console goes with the source's next frame or audio.
    if (!take->video && source->work_audio.empty())
    {
        return;
    }

    service->lock.lock();
    bool any_key = false;
    bool any_video = false;
    for (uint32_t peer = 0; peer < NET_MAX_PEERS; peer++)
    {
        if (stream->flags[peer] == 0 || stream->source[peer] != index)
        {
            continue;
        }
        bool wants_video = (stream->flags[peer] & NET_STREAM_WANT_VIDEO) != 0;
        any_video = any_video || wants_video;
        any_key = any_key || (wants_video && stream->keyframe_wanted[peer]);
    }
    service->lock.unlock();

    size_t coded_size = 0;
    size_t key_size = 0;
    if (take->video && any_video)
    {
        size_t most = frame_delta_max_size(take->width, take->height, take->format);
        source->coded.resize(most);
        std::chrono::steady_clock::time_point coding = std::chrono::steady_clock::now();
        coded_size = frame_delta_encode(&source->encoder, source->work_pixels.data(), take->width, take->height,
                                        take->format, false, source->coded.data());
        uint64_t ns = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - coding).count());
        count_coded(&stream->stats.sources[index], ns);
        count_coded(&stream->second.sources[index], ns);
        if (any_key)
        {
            source->key_coded.resize(most);
            key_size = frame_delta_encode(&source->key_encoder, source->work_pixels.data(), take->width, take->height,
                                          take->format, true, source->key_coded.data());
        }
    }
    bool keyframe_delta = frame_delta_is_keyframe(source->coded.data(), coded_size);   // the first, or a new size

    uint8_t* packet = stream->packet.data();
    service->lock.lock();
    bool info_changed = take->video && !same_info(&take->info, &source->sent_info);
    for (uint32_t peer = 0; peer < NET_MAX_PEERS; peer++)
    {
        uint8_t flags = stream->flags[peer];
        if (flags == 0 || stream->source[peer] != index)
        {
            continue;
        }
        if (take->video && (info_changed || stream->info_wanted[peer]))
        {
            size_t size = net_stream_write_info(packet, stream->packet.size(), &take->info);
            // Owed again when the send fails: a stream_info that never went
            // is never resent otherwise, and the client plays with its
            // fallbacks (fps 60, no size) without knowing why.
            stream->info_wanted[peer] = !net_access_send(&service->access, peer, NetChannel::control, packet, size);
        }
        if (stream->console_wanted[peer] || stream->console_sent_serial[peer] != source->work_console_serial)
        {
            size_t size = net_stream_write_console(packet, stream->packet.size(), &source->work_console);
            // Owed again when the send fails, like stream_info.
            bool sent = size > 0 && net_access_send(&service->access, peer, NetChannel::control, packet, size);
            stream->console_wanted[peer] = !sent;
            if (sent)
            {
                stream->console_sent_serial[peer] = source->work_console_serial;
            }
        }
        if (coded_size > 0 && (flags & NET_STREAM_WANT_VIDEO) != 0)
        {
            bool key = stream->keyframe_wanted[peer] && key_size > 0 && !keyframe_delta;
            // Owed a keyframe that wasn't made: no delta either, it would
            // land on another picture (a source switch, a lost frame).
            bool skip = stream->keyframe_wanted[peer] && !key && !keyframe_delta;
            const uint8_t* coded = key ? source->key_coded.data() : source->coded.data();
            size_t size = key ? key_size : coded_size;
            if (!skip && take->inputs[peer] != 0)
            {
                // Lost or refused: the device has no latency for this frame, nothing else.
                size_t input_size = net_stream_write_input(packet, stream->packet.size(), take->frame, take->inputs[peer]);
                net_access_send(&service->access, peer, NetChannel::stream, packet, input_size);
            }
            bool sent = !skip && send_video(service, peer, take->frame, key || keyframe_delta, coded, size);
            if (sent && (key || keyframe_delta))
            {
                stream->keyframe_wanted[peer] = false;
            }
            size_t pending = net_host_peer_stream_pending(&service->access.session.host, peer);
            count_peer_frame(&stream->stats, peer, sent, skip, pending);
            count_peer_frame(&stream->second, peer, sent, skip, pending);
        }
        if (!source->work_audio.empty() && (flags & NET_STREAM_WANT_AUDIO) != 0)
        {
            uint32_t total = static_cast<uint32_t>(source->work_audio.size() / 2);
            for (uint32_t first = 0; first < total && first <= 0xFFFF; first += NET_STREAM_AUDIO_PIECE)
            {
                uint32_t count = total - first < NET_STREAM_AUDIO_PIECE ? total - first : NET_STREAM_AUDIO_PIECE;
                size_t size = net_stream_write_audio(packet, stream->packet.size(), take->audio_frame,
                                                     take->info.sample_rate, source->work_audio.data(), first, count);
                if (!net_access_send(&service->access, peer, NetChannel::stream, packet, size))
                {
                    stream->stats.send_failed[peer]++;
                    stream->second.send_failed[peer]++;
                }
                stream->stats.bytes[peer] += size;
                stream->second.bytes[peer] += size;
            }
        }
    }
    if (info_changed)
    {
        source->sent_info = take->info;
    }
    service->lock.unlock();
}

// Takes a window's counts and starts the next (under frame_lock: the
// frontend counts `handed` / `replaced` into it).
static NetServiceStreamStats stats_take(NetService* service, NetServiceStreamStats* counts, double now)
{
    service->frame_lock.lock();
    NetServiceStreamStats taken = *counts;
    *counts = NetServiceStreamStats{};
    counts->since = now;
    service->frame_lock.unlock();
    return taken;
}

// Every second, each streaming peer is told what the host did for it
// (stream_stats, for the device's STATS: Andrés, 2026-12-17, one look tells
// whether the host or the network is the limit).
static void stream_stats_send(NetService* service, double now)
{
    NetServiceStream* stream = &service->stream;
    double seconds = now - stream->second.since;
    if (seconds < 1.0)
    {
        return;
    }
    NetServiceStreamStats taken = stats_take(service, &stream->second, now);
    uint8_t message[64];
    service->lock.lock();
    for (uint32_t peer = 0; peer < NET_MAX_PEERS; peer++)
    {
        if ((stream->flags[peer] & NET_STREAM_WANT_VIDEO) == 0)
        {
            continue;
        }
        NetStreamHostStats stats;
        const NetServiceSourceStats* console = &taken.sources[stream->source[peer]];   // the one it watches
        stats.game_fps_100 = static_cast<uint32_t>(console->handed * 100.0 / seconds + 0.5);
        stats.coded_fps_100 = static_cast<uint32_t>(console->coded * 100.0 / seconds + 0.5);
        stats.code_ms_100 = console->coded > 0 ? static_cast<uint32_t>(console->code_ns / console->coded / 10000) : 0;
        stats.code_max_ms_100 = static_cast<uint32_t>(console->code_max_ns / 10000);
        stats.replaced = console->replaced;
        stats.held = taken.held[peer];
        stats.too_big = taken.too_big[peer];
        stats.refused = taken.send_failed[peer];
        stats.sent_fps_100 = static_cast<uint32_t>(taken.sent[peer] * 100.0 / seconds + 0.5);
        stats.kbps = static_cast<uint32_t>(static_cast<double>(taken.bytes[peer]) * 8.0 / seconds / 1000.0);
        stats.pending = static_cast<uint32_t>(taken.pending_max[peer]);
        size_t size = net_stream_write_stats(message, sizeof(message), &stats);
        net_access_send(&service->access, peer, NetChannel::control, message, size);
    }
    service->lock.unlock();
}

// Every 5 s while a peer streams, the host's log says the same for all of
// them ("Stream (host): ...": Andrés, 2026-12-17, 33 fps from a host at 60
// through the beacon).
static void stream_stats_log(NetService* service)
{
    NetServiceStream* stream = &service->stream;
    double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    service->lock.lock();
    bool streaming = net_service_streaming(service);
    service->lock.unlock();
    if (!streaming)
    {
        stats_take(service, &stream->stats, now);
        stats_take(service, &stream->second, now);
        return;
    }
    stream_stats_send(service, now);
    double seconds = now - stream->stats.since;
    if (seconds < 5.0)
    {
        return;
    }
    NetServiceStreamStats shown = stats_take(service, &stream->stats, now);
    uint32_t sent = 0;
    uint32_t held = 0;
    uint32_t too_big = 0;
    uint32_t refused = 0;
    uint64_t bytes = 0;
    size_t pending = 0;
    for (uint32_t peer = 0; peer < NET_MAX_PEERS; peer++)
    {
        sent += shown.sent[peer];
        held += shown.held[peer];
        too_big += shown.too_big[peer];
        refused += shown.send_failed[peer];
        bytes += shown.bytes[peer];
        pending = shown.pending_max[peer] > pending ? shown.pending_max[peer] : pending;
    }
    NetServiceSourceStats all;   // every console watched
    for (uint32_t s = 0; s < NET_SERVICE_MAX_SOURCES; s++)
    {
        const NetServiceSourceStats* one = &shown.sources[s];
        all.handed += one->handed;
        all.replaced += one->replaced;
        all.coded += one->coded;
        all.code_ns += one->code_ns;
        all.code_max_ns = one->code_max_ns > all.code_max_ns ? one->code_max_ns : all.code_max_ns;
    }
    double code_ms = all.coded > 0 ? static_cast<double>(all.code_ns) / all.coded / 1e6 : 0.0;
    host_log(LogLevel::info,
             "Stream (host): %.1f fps handed over (all consoles), %.1f coded (%.2f ms each, %.2f at most), %.1f sent (all peers); "
             "%u replaced before coding, %u held for a keyframe, %u too big, %u packets refused; %.2f Mbit/s; "
             "WebRTC held up to %zu bytes",
             all.handed / seconds, all.coded / seconds, code_ms, static_cast<double>(all.code_max_ns) / 1e6,
             sent / seconds, all.replaced, held, too_big, refused, static_cast<double>(bytes) * 8.0 / seconds / 1e6,
             pending);
}

// Remote play: takes what the frontend handed over, codes it (without the
// lock: only the thread uses the encoders), then sends it to the peers
// streaming (with the lock: NetAccess). Called after each poll.
void net_service_stream_send(NetService* service)
{
    NetServiceStream* stream = &service->stream;
    SourceTake takes[NET_SERVICE_MAX_SOURCES];
    service->frame_lock.lock();
    for (uint32_t s = 0; s < NET_SERVICE_MAX_SOURCES; s++)
    {
        source_take(&stream->sources[s], &takes[s]);
    }
    service->frame_lock.unlock();

    // The packet buffer is the thread's: sized once, the same for every source.
    stream->packet.resize(NET_STREAM_VIDEO_HEADER + NET_STREAM_CHUNK + NET_STREAM_AUDIO_HEADER +
                          NET_STREAM_AUDIO_PIECE * 4);
    for (uint32_t s = 0; s < NET_SERVICE_MAX_SOURCES; s++)
    {
        source_send(service, s, &takes[s]);
    }
    stream_stats_log(service);
}

void net_service_set_stream(NetService* service, uint32_t peer, uint8_t flags)
{
    if (peer >= NET_MAX_PEERS)
    {
        return;
    }
    bool starting = service->stream.flags[peer] == 0 && flags != 0;
    service->stream.flags[peer] = flags;
    if (starting)
    {
        service->stream.keyframe_wanted[peer] = true;
        service->stream.info_wanted[peer] = true;
        service->stream.console_wanted[peer] = true;
    }
}

void net_service_set_stream_source(NetService* service, uint32_t peer, uint32_t source)
{
    if (peer >= NET_MAX_PEERS || source >= NET_SERVICE_MAX_SOURCES || service->stream.source[peer] == source)
    {
        return;
    }
    service->stream.source[peer] = static_cast<uint8_t>(source);
    // The new source's picture is another one: its deltas mean nothing to
    // the client until a keyframe; and its size, timing and name are told.
    service->stream.keyframe_wanted[peer] = true;
    service->stream.info_wanted[peer] = true;
    service->stream.console_wanted[peer] = true;
}

void net_service_request_keyframe(NetService* service, uint32_t peer)
{
    if (peer < NET_MAX_PEERS && service->stream.flags[peer] != 0)
    {
        service->stream.keyframe_wanted[peer] = true;
    }
}

bool net_service_streaming(const NetService* service)
{
    for (uint32_t peer = 0; peer < NET_MAX_PEERS; peer++)
    {
        if (service->stream.flags[peer] != 0)
        {
            return true;
        }
    }
    return false;
}

void net_service_reserve_source(NetService* service, uint32_t source, size_t picture_bytes, size_t audio_pairs)
{
    if (source >= NET_SERVICE_MAX_SOURCES)
    {
        return;
    }
    NetServiceSource* to = &service->stream.sources[source];
    size_t pixels = picture_bytes < RESERVE_PICTURE_MOST ? picture_bytes : RESERVE_PICTURE_MOST;
    size_t audio = audio_pairs * 2;
    // Read without the lock: only this function writes them, on the frontend's thread.
    if (pixels <= to->reserve_pixels && audio <= to->reserve_audio)
    {
        return;
    }
    service->frame_lock.lock();
    to->reserve_pixels = pixels > to->reserve_pixels ? pixels : to->reserve_pixels;
    to->reserve_audio = audio > to->reserve_audio ? audio : to->reserve_audio;
    to->pixels.reserve(to->reserve_pixels);
    to->audio.reserve(to->reserve_audio);
    service->frame_lock.unlock();
}

void net_service_submit_frame(NetService* service, uint32_t source, const uint8_t* pixels, uint32_t width,
                              uint32_t height, FramePixelFormat format, uint32_t frame, const NetStreamInfo* info,
                              const uint32_t* inputs)
{
    if (source >= NET_SERVICE_MAX_SOURCES)
    {
        return;
    }
    size_t bytes = static_cast<size_t>(width) * height * frame_pixel_bytes(format);
    service->frame_lock.lock();
    NetServiceSource* to = &service->stream.sources[source];
    to->pixels.resize(bytes);   // within net_service_reserve_source's room; a larger picture grows it once
    std::memcpy(to->pixels.data(), pixels, bytes);
    to->width = width;
    to->height = height;
    to->format = format;
    to->frame = frame;
    to->info = *info;
    for (uint32_t peer = 0; peer < NET_MAX_PEERS; peer++)
    {
        to->inputs[peer] = inputs != nullptr ? inputs[peer] : 0;
    }
    count_handed(&service->stream.stats.sources[source], to->video_ready);
    count_handed(&service->stream.second.sources[source], to->video_ready);
    to->video_ready = true;
    service->frame_lock.unlock();
}

void net_service_submit_audio(NetService* service, uint32_t source, const int16_t* samples, size_t count,
                              uint32_t frame)
{
    if (source >= NET_SERVICE_MAX_SOURCES)
    {
        return;
    }
    service->frame_lock.lock();
    NetServiceSource* to = &service->stream.sources[source];
    to->audio.insert(to->audio.end(), samples, samples + count * 2);
    to->audio_frame = frame;
    service->frame_lock.unlock();
}

void net_service_set_console(NetService* service, uint32_t source, const NetStreamConsole* console)
{
    if (source >= NET_SERVICE_MAX_SOURCES)
    {
        return;
    }
    service->frame_lock.lock();
    NetServiceSource* to = &service->stream.sources[source];
    to->console = *console;
    to->console_serial++;
    service->frame_lock.unlock();
}
