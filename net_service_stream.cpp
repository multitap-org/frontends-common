// Remote play on the host's thread: codes the frame the frontend handed over
// and sends video, audio and stream info per peer (net_service.h). The thread
// itself is net_service.cpp.

#include "net_service.h"

#include <cstring>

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
    stream->keyframe_wanted[peer] = false;
    stream->info_wanted[peer] = false;
}

static bool same_info(const NetStreamInfo* a, const NetStreamInfo* b)
{
    return a->width == b->width && a->height == b->height && a->format == b->format && a->aspect == b->aspect &&
           a->fps == b->fps && a->sample_rate == b->sample_rate;
}

// Remote play: takes what the frontend handed over, codes it (without the
// lock: only the thread uses the encoders), then sends it to the peers
// streaming (with the lock: NetAccess). Called after each poll.
void net_service_stream_send(NetService* service)
{
    NetServiceStream* stream = &service->stream;
    bool video = false;
    uint32_t width = 0;
    uint32_t height = 0;
    FramePixelFormat format = FramePixelFormat::rgb565;
    uint32_t frame = 0;
    uint32_t audio_frame = 0;
    NetStreamInfo info;
    service->frame_lock.lock();
    if (stream->video_ready)
    {
        stream->pixels.swap(stream->work_pixels);
        width = stream->width;
        height = stream->height;
        format = stream->format;
        frame = stream->frame;
        stream->video_ready = false;
        video = true;
    }
    // The last stream_info handed over, even when this poll has no new frame:
    // audio goes out with its sample rate. A piece sent with rate 0 (audio
    // submitted before the frame, or a core repeating frames) is thrown away
    // by the client (net_client_service_audio.cpp), a dropout every time.
    info = stream->info;
    stream->work_audio.clear();
    stream->work_audio.swap(stream->audio);
    audio_frame = stream->audio_frame;
    service->frame_lock.unlock();
    if (!video && stream->work_audio.empty())
    {
        return;
    }

    service->lock.lock();
    bool any_key = false;
    bool any_video = false;
    for (uint32_t peer = 0; peer < NET_MAX_PEERS; peer++)
    {
        bool wants_video = (stream->flags[peer] & NET_STREAM_WANT_VIDEO) != 0;
        any_video = any_video || wants_video;
        any_key = any_key || (wants_video && stream->keyframe_wanted[peer]);
    }
    service->lock.unlock();

    size_t coded_size = 0;
    size_t key_size = 0;
    if (video && any_video)
    {
        size_t most = frame_delta_max_size(width, height, format);
        stream->coded.resize(most);
        coded_size = frame_delta_encode(&stream->encoder, stream->work_pixels.data(), width, height, format, false,
                                        stream->coded.data());
        if (any_key)
        {
            stream->key_coded.resize(most);
            key_size = frame_delta_encode(&stream->key_encoder, stream->work_pixels.data(), width, height, format,
                                          true, stream->key_coded.data());
        }
    }
    bool keyframe_delta = frame_delta_is_keyframe(stream->coded.data(), coded_size);   // the first, or a new size

    stream->packet.resize(NET_STREAM_VIDEO_HEADER + NET_STREAM_CHUNK + NET_STREAM_AUDIO_HEADER +
                          NET_STREAM_AUDIO_PIECE * 4);
    uint8_t* packet = stream->packet.data();
    service->lock.lock();
    bool info_changed = video && !same_info(&info, &stream->sent_info);
    for (uint32_t peer = 0; peer < NET_MAX_PEERS; peer++)
    {
        uint8_t flags = stream->flags[peer];
        if (flags == 0)
        {
            continue;
        }
        if (video && (info_changed || stream->info_wanted[peer]))
        {
            size_t size = net_stream_write_info(packet, stream->packet.size(), &info);
            // Owed again when the send fails: a stream_info that never went
            // is never resent otherwise, and the client plays with its
            // fallbacks (fps 60, no size) without knowing why.
            stream->info_wanted[peer] = !net_access_send(&service->access, peer, NetChannel::control, packet, size);
        }
        if (coded_size > 0 && (flags & NET_STREAM_WANT_VIDEO) != 0)
        {
            bool key = stream->keyframe_wanted[peer] && key_size > 0 && !keyframe_delta;
            const uint8_t* coded = key ? stream->key_coded.data() : stream->coded.data();
            size_t size = key ? key_size : coded_size;
            uint32_t chunks = net_stream_chunk_count(size);
            bool all_sent = true;
            for (uint32_t chunk = 0; chunk < chunks; chunk++)
            {
                size_t packet_size =
                    net_stream_write_video(packet, stream->packet.size(), frame, key || keyframe_delta, coded, size, chunk);
                if (packet_size == 0)
                {
                    // Nothing was written: a frame over NET_STREAM_MAX_CHUNKS
                    // (a noisy picture's keyframe) has no chunk to send. Not
                    // a 0-byte packet per chunk: the frame is skipped, and a
                    // keyframe stays wanted.
                    all_sent = false;
                    break;
                }
                net_access_send(&service->access, peer, NetChannel::stream, packet, packet_size);
            }
            if (all_sent && (key || keyframe_delta))
            {
                stream->keyframe_wanted[peer] = false;
            }
        }
        if (!stream->work_audio.empty() && (flags & NET_STREAM_WANT_AUDIO) != 0)
        {
            uint32_t total = static_cast<uint32_t>(stream->work_audio.size() / 2);
            for (uint32_t first = 0; first < total && first <= 0xFFFF; first += NET_STREAM_AUDIO_PIECE)
            {
                uint32_t count = total - first < NET_STREAM_AUDIO_PIECE ? total - first : NET_STREAM_AUDIO_PIECE;
                size_t size = net_stream_write_audio(packet, stream->packet.size(), audio_frame, info.sample_rate,
                                                     stream->work_audio.data(), first, count);
                net_access_send(&service->access, peer, NetChannel::stream, packet, size);
            }
        }
    }
    if (info_changed)
    {
        stream->sent_info = info;
    }
    service->lock.unlock();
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
    }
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

void net_service_submit_frame(NetService* service, const uint8_t* pixels, uint32_t width, uint32_t height,
                              FramePixelFormat format, uint32_t frame, const NetStreamInfo* info)
{
    size_t bytes = static_cast<size_t>(width) * height * frame_pixel_bytes(format);
    service->frame_lock.lock();
    NetServiceStream* stream = &service->stream;
    stream->pixels.resize(bytes);   // grows to the largest picture once, then stays
    std::memcpy(stream->pixels.data(), pixels, bytes);
    stream->width = width;
    stream->height = height;
    stream->format = format;
    stream->frame = frame;
    stream->info = *info;
    stream->video_ready = true;
    service->frame_lock.unlock();
}

void net_service_submit_audio(NetService* service, const int16_t* samples, size_t count, uint32_t frame)
{
    service->frame_lock.lock();
    NetServiceStream* stream = &service->stream;
    stream->audio.insert(stream->audio.end(), samples, samples + count * 2);
    stream->audio_frame = frame;
    service->frame_lock.unlock();
}
