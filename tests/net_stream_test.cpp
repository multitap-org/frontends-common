// Checks net_stream.h: coded frames go out in chunks and come back whole (in
// order or shuffled within a frame), a lost chunk loses its frame and the
// deltas after it until a keyframe (asked for), audio pieces and stream_info
// read back.
//
// Exit code 0 = all checks passed. Each failure is printed.

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "net_stream.h"

static int g_failures = 0;

static void check(bool condition, const char* what)
{
    if (!condition)
    {
        std::printf("FAIL %s\n", what);
        g_failures++;
    }
}

static uint32_t g_random = 777;

static uint32_t next_random()
{
    g_random = g_random * 1103515245u + 12345u;
    return g_random >> 8;
}

// A noisy 256x224 RGB565 picture, so frames take many chunks.
static void picture(std::vector<uint8_t>* pixels, uint32_t seed)
{
    pixels->resize(256 * 224 * 2);
    for (size_t i = 0; i < pixels->size(); i++)
    {
        (*pixels)[i] = static_cast<uint8_t>((i / 64 + seed) * 37 + (next_random() % 4 == 0 ? next_random() : 0));
    }
}

// Sends one frame's chunks (all, or all but `drop`; shuffled if asked) and
// returns the last result.
static NetStreamResult send(NetStreamReceiver* receiver, uint32_t frame, const std::vector<uint8_t>* coded,
                            size_t coded_size, bool keyframe, int32_t drop, bool shuffle)
{
    uint32_t chunks = net_stream_chunk_count(coded_size);
    std::vector<uint32_t> order;
    for (uint32_t c = 0; c < chunks; c++)
    {
        order.push_back(c);
    }
    if (shuffle)
    {
        for (uint32_t c = chunks; c > 1; c--)
        {
            uint32_t other = next_random() % c;
            uint32_t keep = order[c - 1];
            order[c - 1] = order[other];
            order[other] = keep;
        }
    }
    NetStreamResult last = NetStreamResult::nothing;
    uint8_t packet[NET_STREAM_VIDEO_HEADER + NET_STREAM_CHUNK];
    for (uint32_t i = 0; i < chunks; i++)
    {
        if (static_cast<int32_t>(order[i]) == drop)
        {
            continue;
        }
        size_t size = net_stream_write_video(packet, sizeof(packet), frame, keyframe, coded->data(), coded_size, order[i]);
        NetStreamResult result = net_stream_receive_video(receiver, packet, size);
        if (result != NetStreamResult::nothing)
        {
            last = result;
        }
    }
    return last;
}

// stream_stats reads back; a newer host's extra field is ignored; damaged
// ones aren't read.
static void test_stats()
{
    NetStreamHostStats stats;
    stats.game_fps_100 = 3312;
    stats.coded_fps_100 = 3310;
    stats.code_ms_100 = 87;
    stats.code_max_ms_100 = 412;
    stats.replaced = 2;
    stats.held = 1;
    stats.too_big = 0;
    stats.refused = 5;
    stats.sent_fps_100 = 3300;
    stats.kbps = 4200;
    stats.pending = 123456;
    uint8_t message[80];
    size_t size = net_stream_write_stats(message, sizeof(message), &stats);
    NetStreamHostStats read;
    check(size > 0 && net_stream_read_stats(message, size, &read) && read.game_fps_100 == 3312 &&
              read.coded_fps_100 == 3310 && read.code_ms_100 == 87 && read.code_max_ms_100 == 412 && read.replaced == 2 &&
              read.held == 1 && read.refused == 5 && read.sent_fps_100 == 3300 && read.kbps == 4200 &&
              read.pending == 123456,
          "stream_stats reads back");
    message[1]++;
    std::memset(message + size, 7, 4);
    check(net_stream_read_stats(message, size + 4, &read) && read.pending == 123456, "a newer host's extra field is ignored");
    check(!net_stream_read_stats(message, size, &read), "a stream_stats shorter than it says isn't read");
    check(net_stream_write_stats(message, 10, &stats) == 0, "stream_stats needs its room");
}

// The pad state a frame ran with reads back, and is taken for nothing else.
static void test_input()
{
    uint8_t packet[NET_STREAM_INPUT_SIZE + 1] = {};
    size_t size = net_stream_write_input(packet, sizeof(packet), 70000, 0x80000001u);
    uint32_t frame = 0;
    uint32_t input = 0;
    check(size == NET_STREAM_INPUT_SIZE && net_stream_read_input(packet, size, &frame, &input) && frame == 70000 &&
              input == 0x80000001u,
          "an input packet reads back");
    check(!net_stream_read_input(packet, size - 1, &frame, &input) && !net_stream_read_input(packet, size + 1, &frame, &input),
          "one of another size isn't read");
    NetStreamReceiver receiver;
    check(net_stream_receive_video(&receiver, packet, size) == NetStreamResult::nothing && !receiver.asked,
          "a client that doesn't know it drops it");
    check(net_stream_write_input(packet, NET_STREAM_INPUT_SIZE - 1, 1, 1) == 0, "an input packet needs its room");
}

int main()
{
    test_stats();
    test_input();
    FrameDeltaEncoder encoder;
    NetStreamReceiver receiver;
    std::vector<uint8_t> pixels;
    std::vector<uint8_t> coded(frame_delta_max_size(256, 224, FramePixelFormat::rgb565));

    picture(&pixels, 0);
    size_t size = frame_delta_encode(&encoder, pixels.data(), 256, 224, FramePixelFormat::rgb565, false, coded.data());
    check(net_stream_chunk_count(size) > 10, "a noisy keyframe takes many chunks");
    check(send(&receiver, 1, &coded, size, true, -1, false) == NetStreamResult::frame && receiver.decoder.frame == pixels,
          "a keyframe arrives whole");

    picture(&pixels, 1);
    size = frame_delta_encode(&encoder, pixels.data(), 256, 224, FramePixelFormat::rgb565, false, coded.data());
    check(send(&receiver, 2, &coded, size, false, -1, true) == NetStreamResult::frame && receiver.decoder.frame == pixels,
          "a delta's chunks shuffled: still whole");

    // Frame 3 loses a chunk; frame 4 (a delta) starts arriving: 3 is lost.
    picture(&pixels, 2);
    size = frame_delta_encode(&encoder, pixels.data(), 256, 224, FramePixelFormat::rgb565, false, coded.data());
    send(&receiver, 3, &coded, size, false, 2, false);
    picture(&pixels, 3);
    size = frame_delta_encode(&encoder, pixels.data(), 256, 224, FramePixelFormat::rgb565, false, coded.data());
    receiver.asked = false;
    NetStreamResult result = send(&receiver, 4, &coded, size, false, -1, false);
    check(result == NetStreamResult::lost && receiver.asked && receiver.need_keyframe,
          "a lost chunk loses the frame, and the delta after it can't be used: keyframe asked");
    check(receiver.lost >= 2, "both counted");

    // The host sends a keyframe: back on track.
    picture(&pixels, 4);
    size = frame_delta_encode(&encoder, pixels.data(), 256, 224, FramePixelFormat::rgb565, true, coded.data());
    check(send(&receiver, 5, &coded, size, true, -1, false) == NetStreamResult::frame && receiver.decoder.frame == pixels &&
              !receiver.need_keyframe,
          "a keyframe recovers");
    // A late chunk of an old frame changes nothing.
    uint8_t late[NET_STREAM_VIDEO_HEADER + NET_STREAM_CHUNK];
    size_t late_size = net_stream_write_video(late, sizeof(late), 3, false, coded.data(), size, 0);
    check(net_stream_receive_video(&receiver, late, late_size) == NetStreamResult::nothing, "a late chunk is ignored");

    // Audio: a frame's samples in pieces, each standing alone.
    std::vector<int16_t> samples(534 * 2);
    for (size_t i = 0; i < samples.size(); i++)
    {
        samples[i] = static_cast<int16_t>(i * 13 - 3000);
    }
    std::vector<int16_t> back(samples.size());
    std::vector<int16_t> storage;
    uint8_t audio_packet[NET_STREAM_AUDIO_HEADER + NET_STREAM_AUDIO_PIECE * 4];
    bool audio_ok = true;
    for (uint32_t first = 0; first < 534; first += NET_STREAM_AUDIO_PIECE)
    {
        uint32_t count = 534 - first < NET_STREAM_AUDIO_PIECE ? 534 - first : NET_STREAM_AUDIO_PIECE;
        size_t audio_size =
            net_stream_write_audio(audio_packet, sizeof(audio_packet), 9, 32040.5, samples.data(), first, count);
        NetStreamAudio audio;
        audio_ok = audio_ok && net_stream_read_audio(audio_packet, audio_size, &audio, &storage) && audio.frame == 9 &&
                   audio.first == first && audio.count == count && audio.sample_rate > 32040.4 &&
                   audio.sample_rate < 32040.6;
        if (audio_ok)
        {
            std::memcpy(back.data() + first * 2, audio.samples, count * 4);
        }
    }
    check(audio_ok && back == samples, "audio pieces read back");
    check(net_stream_receive_video(&receiver, audio_packet, NET_STREAM_AUDIO_HEADER + 4) == NetStreamResult::nothing,
          "an audio packet isn't video");

    NetStreamInfo info;
    info.width = 256;
    info.height = 224;
    info.format = FramePixelFormat::rgb565;
    info.aspect = 4.0 / 3.0;
    info.fps = 60.098811862348;
    info.sample_rate = 32040.5;
    uint8_t out[256];
    NetStreamInfo read;
    size_t info_size = net_stream_write_info(out, sizeof(out), &info);
    check(net_stream_read_info(out, info_size, &read) && read.width == 256 && read.height == 224 &&
              read.aspect > 1.3333 && read.aspect < 1.3334 && read.fps > 60.0988 && read.fps < 60.0989,
          "stream_info read");
    uint8_t flags = 0;
    size_t start_size = net_stream_write_start(out, sizeof(out), NET_STREAM_WANT_VIDEO | NET_STREAM_WANT_AUDIO);
    check(net_stream_read_start(out, start_size, &flags) && flags == 3, "stream_start read");

    NetStreamTuning tuning;
    tuning.delay = NetStreamDelay::manual;
    tuning.delay_ms = 200;   // capped to NET_STREAM_MAX_DELAY_MS
    tuning.run_ahead = 1;
    NetStreamTuning tuning_read;
    size_t tuning_size = net_stream_write_tuning(out, sizeof(out), NET_STREAM_TUNING, &tuning);
    check(net_stream_read_tuning(out, tuning_size, NET_STREAM_TUNING, &tuning_read) &&
              tuning_read.delay == NetStreamDelay::manual && tuning_read.delay_ms == NET_STREAM_MAX_DELAY_MS &&
              tuning_read.run_ahead == 1,
          "stream_tuning read, capped");
    check(!net_stream_read_tuning(out, tuning_size, NET_STREAM_TUNING_RESULT, &tuning_read),
          "a tuning isn't a result");
    tuning.delay = NetStreamDelay::automatic;
    tuning.delay_ms = 9;
    tuning.flags = NET_STREAM_TUNING_WAITS_FOR_PRESENT;
    tuning_size = net_stream_write_tuning(out, sizeof(out), NET_STREAM_TUNING_RESULT, &tuning);
    check(net_stream_read_tuning(out, tuning_size, NET_STREAM_TUNING_RESULT, &tuning_read) && tuning_read.delay_ms == 9 &&
              tuning_read.flags == NET_STREAM_TUNING_WAITS_FOR_PRESENT,
          "stream_tuning_result read");

    bool on = false;
    bool yours = false;
    size_t headless_size = net_stream_write_go_headless(out, sizeof(out), true);
    check(net_stream_read_go_headless(out, headless_size, &on) && on, "go_headless read");
    out[1] = 2;
    check(!net_stream_read_go_headless(out, headless_size, &on), "go_headless with a bad value refused");
    headless_size = net_stream_write_headless_state(out, sizeof(out), true, false);
    check(net_stream_read_headless_state(out, headless_size, &on, &yours) && on && !yours, "headless_state read");
    check(!net_stream_read_headless_state(out, headless_size - 1, &on, &yours), "a short headless_state refused");

    NetStreamConsole console;
    console.number = 3;
    console.short_name = "GBA 3";
    console.full_name = "GAME BOY ADVANCE 3";
    NetStreamConsole read_console;
    size_t console_size = net_stream_write_console(out, sizeof(out), &console);
    check(net_stream_read_console(out, console_size, &read_console) && read_console.number == 3 &&
              read_console.short_name == "GBA 3" && read_console.full_name == "GAME BOY ADVANCE 3",
          "stream_console read");
    check(!net_stream_read_console(out, console_size - 1, &read_console), "a short stream_console refused");
    // console_offer: the same fields, nothing offered allowed; console_start.
    uint8_t offer_out[256];
    NetStreamConsole none;
    none.number = 0;   // nothing offered
    size_t offer_size = net_stream_write_console_offer(offer_out, sizeof(offer_out), &none);
    check(net_stream_read_console_offer(offer_out, offer_size, &read_console) && read_console.number == 0,
          "console_offer of nothing read");
    offer_size = net_stream_write_console_offer(offer_out, sizeof(offer_out), &console);
    check(net_stream_read_console_offer(offer_out, offer_size, &read_console) && read_console.number == 3 &&
              read_console.short_name == "GBA 3",
          "console_offer read");
    check(!net_stream_read_console(offer_out, offer_size, &read_console), "a console_offer isn't a stream_console");
    uint32_t number = 0;
    size_t console_start_size = net_stream_write_console_start(offer_out, sizeof(offer_out), 2);
    check(net_stream_read_console_start(offer_out, console_start_size, &number) && number == 2, "console_start read");
    check(net_stream_write_console_start(offer_out, sizeof(offer_out), 0) == 0, "console_start of console 0 refused");

    // user_name: cut to its characters, no control characters, empty allowed.
    uint8_t user_out[160];
    std::string user;
    size_t user_size = net_stream_write_user_name(user_out, sizeof(user_out), "Se\xC3\xB1or\n A");
    check(net_stream_read_user_name(user_out, user_size, &user) && user == "Se\xC3\xB1or A", "user_name read, its line end out");
    check(!net_stream_read_user_name(user_out, user_size - 1, &user), "a cut user_name refused");
    user_size = net_stream_write_user_name(user_out, sizeof(user_out), "0123456789012345678901234567890\xC3\xB1xyz");
    check(net_stream_read_user_name(user_out, user_size, &user) && user == "0123456789012345678901234567890\xC3\xB1", "user_name: 32 characters");
    user_size = net_stream_write_user_name(user_out, sizeof(user_out), "");
    check(user_size > 0 && net_stream_read_user_name(user_out, user_size, &user) && user.empty(), "an empty user_name");
    out[1] = 0;
    check(!net_stream_read_console(out, console_size, &read_console), "a stream_console for console 0 refused");
    console.number = 0;
    check(net_stream_write_console(out, sizeof(out), &console) == 0, "console 0 isn't written");
    console.number = 2;
    console.short_name = std::string(100, 'x');
    console_size = net_stream_write_console(out, sizeof(out), &console);
    check(net_stream_read_console(out, console_size, &read_console) &&
              read_console.short_name.size() == NET_STREAM_CONSOLE_NAME_MAX,
          "a long console name is cut");
    NetStreamInfo not_info;
    check(!net_stream_read_info(out, console_size, &not_info), "stream_console isn't taken for stream_info");

    if (g_failures == 0)
    {
        std::printf("net stream: all checks passed\n");
        return 0;
    }
    std::printf("%d check(s) failed\n", g_failures);
    return 1;
}
