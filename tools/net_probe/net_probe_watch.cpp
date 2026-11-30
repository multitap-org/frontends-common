// net_probe's --watch: the stream decoded, what it took, and the last frame
// saved. The other parts are beside it (net_probe.h).

#include "net_probe.h"

#include <cstdio>

void net_probe_watch_packet(NetClient* client, WatchProbe* watch, const uint8_t* data, size_t size)
{
    if (watch->drop_percent > 0)
    {
        watch->random = watch->random * 1103515245u + 12345u;
        if ((watch->random >> 8) % 100 < watch->drop_percent)
        {
            watch->dropped++;
            return;   // lost on purpose
        }
    }
    watch->bytes += size;
    watch->total_bytes += size;
    NetStreamAudio audio;
    if (net_stream_read_audio(data, size, &audio, &watch->audio_storage))
    {
        watch->audio_samples += audio.count;
        return;
    }
    NetStreamResult result = net_stream_receive_video(&watch->receiver, data, size);
    if (result == NetStreamResult::frame)
    {
        watch->frames++;
    }
    // At most ten keyframe requests a second: one loss is enough to ask.
    double now = net_seconds();
    if (watch->receiver.asked && now - watch->last_request > 0.1)
    {
        uint8_t request = NET_STREAM_KEYFRAME_REQUEST;
        net_client_send(client, NetChannel::control, &request, 1);
        watch->receiver.asked = false;
        watch->last_request = now;
        watch->keyframe_requests++;
    }
}

// The last frame as a PPM (8-bit RGB), for a look.
void net_probe_watch_save(const WatchProbe* watch)
{
    const FrameDeltaDecoder* decoder = &watch->receiver.decoder;
    if (watch->save == nullptr || !decoder->has_frame)
    {
        return;
    }
    FILE* file = std::fopen(watch->save, "wb");
    if (file == nullptr)
    {
        return;
    }
    std::fprintf(file, "P6\n%u %u\n255\n", decoder->width, decoder->height);
    uint32_t bytes = frame_pixel_bytes(decoder->format);
    for (size_t i = 0; i < static_cast<size_t>(decoder->width) * decoder->height; i++)
    {
        const uint8_t* at = decoder->frame.data() + i * bytes;
        uint8_t rgb[3];
        if (decoder->format == FramePixelFormat::xrgb8888)
        {
            rgb[0] = at[2];
            rgb[1] = at[1];
            rgb[2] = at[0];
        }
        else
        {
            uint32_t pixel = static_cast<uint32_t>(at[0]) | (static_cast<uint32_t>(at[1]) << 8);
            bool is565 = decoder->format == FramePixelFormat::rgb565;
            uint32_t red = is565 ? (pixel >> 11) & 31 : (pixel >> 10) & 31;
            uint32_t green = is565 ? ((pixel >> 5) & 63) * 31 / 63 : (pixel >> 5) & 31;
            uint32_t blue = pixel & 31;
            rgb[0] = static_cast<uint8_t>(red * 255 / 31);
            rgb[1] = static_cast<uint8_t>(green * 255 / 31);
            rgb[2] = static_cast<uint8_t>(blue * 255 / 31);
        }
        std::fwrite(rgb, 1, 3, file);
    }
    std::fclose(file);
    std::printf("last frame saved to %s\n", watch->save);
}
