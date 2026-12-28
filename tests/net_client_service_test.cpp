// Checks net_client_service.h over loopback against a host on net_service.h:
// the client's thread connects and its events come through the queue;
// remote play: stream_start reaches the host, stream_info arrives, frames
// the host hands over arrive whole and exact (keyframe, then deltas), audio
// pieces are counted (not played: no device here), the picture queue's
// depth (in order, or only the newest), stream_stop stops it,
// and stopping joins the thread cleanly.
//
// Usage: frontend_net_client_service_test <scratch folder>
// Exit code 0 = all checks passed. Each failure is printed.

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "host_fs.h"
#include "net_client_service.h"
#include "net_service.h"

static int g_failures = 0;

static void check(bool condition, const char* what)
{
    if (!condition)
    {
        std::printf("FAIL %s\n", what);
        g_failures++;
    }
}

// A device as these tests describe it: a piccolo (offers everything) or a
// phone (offers nothing), using everything they could.
static NetDeviceInfo test_device(const char* name, bool phone)
{
    NetDeviceInfo info;
    net_device_info_set_name(&info, name);
    info.kind = phone ? NetAppKind::piccoletto : NetAppKind::piccolo;
    info.offers = phone ? 0 : NET_CAPS_ALL;
    info.uses = NET_CAPS_ALL;
    return info;
}

constexpr uint32_t WIDTH = 64;
constexpr uint32_t HEIGHT = 48;
constexpr uint32_t SAMPLES = 534;   // a frame's audio at 32040 Hz

// Frame n: a gradient with a block that moves (deltas have something to send).
static void make_frame(std::vector<uint8_t>* pixels, uint32_t n)
{
    pixels->resize(WIDTH * HEIGHT * 2);
    for (uint32_t y = 0; y < HEIGHT; y++)
    {
        for (uint32_t x = 0; x < WIDTH; x++)
        {
            uint32_t value = (x + y * 3) & 0x1F;
            if (x >= (n * 2) % WIDTH && x < (n * 2) % WIDTH + 8 && y >= 10 && y < 18)
            {
                value = 0xF800 >> 11;
            }
            uint16_t pixel = static_cast<uint16_t>(value | (value << 11));
            (*pixels)[(y * WIDTH + x) * 2] = static_cast<uint8_t>(pixel & 0xFF);
            (*pixels)[(y * WIDTH + x) * 2 + 1] = static_cast<uint8_t>(pixel >> 8);
        }
    }
}

// The host frontend's part: what its thread queued (stream_start / stop,
// keyframe requests) as a loop drains it.
static uint32_t g_host_peer = NET_NO_PEER;   // the client's peer, from its authorized event

static void host_drain(NetService* service)
{
    net_service_lock(service);
    NetAccessEvent event;
    while (net_service_next(service, &event))
    {
        if (event.type == NetAccessEventType::authorized)
        {
            g_host_peer = event.peer;
        }
        if (event.type != NetAccessEventType::message || event.size == 0 || event.data == nullptr)
        {
            continue;
        }
        uint8_t flags = 0;
        if (event.data[0] == NET_STREAM_START && net_stream_read_start(event.data, event.size, &flags))
        {
            net_service_set_stream(service, event.peer, flags);
        }
        else if (event.data[0] == NET_STREAM_STOP)
        {
            net_service_set_stream(service, event.peer, 0);
        }
        else if (event.data[0] == NET_STREAM_KEYFRAME_REQUEST)
        {
            net_service_request_keyframe(service, event.peer);
        }
    }
    net_service_unlock(service);
}

// Lost audio found from frame numbers and pieces' places (pure).
static void check_audio_gaps()
{
    const double spf = 533.5;      // frames alternate 533 / 534 pairs
    const uint32_t max_gap = 3204; // 100 ms at 32040 Hz
    NetAudioGaps gaps;
    uint32_t found = 0;
    // A frame's pieces: 256, 256, the rest.
    uint32_t frame = 1;
    for (; frame <= 20; frame++)
    {
        uint32_t total = frame % 2 == 0 ? 534 : 533;
        found += net_audio_gaps_next(&gaps, frame, 0, 256, spf, max_gap);
        found += net_audio_gaps_next(&gaps, frame, 256, 256, spf, max_gap);
        found += net_audio_gaps_next(&gaps, frame, 512, total - 512, spf, max_gap);
    }
    check(found == 0, "audio gaps: nothing lost, nothing found");
    // The middle piece of a frame lost: 256 found when the next piece comes.
    uint32_t gap = net_audio_gaps_next(&gaps, frame, 0, 256, spf, max_gap);
    gap += net_audio_gaps_next(&gaps, frame, 512, 22, spf, max_gap);
    check(gap == 256, "audio gaps: a lost middle piece");
    frame++;
    // A frame's last piece lost: found when the next frame starts.
    net_audio_gaps_next(&gaps, frame, 0, 256, spf, max_gap);
    net_audio_gaps_next(&gaps, frame, 256, 256, spf, max_gap);
    frame++;
    gap = net_audio_gaps_next(&gaps, frame, 0, 256, spf, max_gap);
    check(gap >= 20 && gap <= 23, "audio gaps: a frame's lost last piece");
    net_audio_gaps_next(&gaps, frame, 256, 256, spf, max_gap);
    net_audio_gaps_next(&gaps, frame, 512, 21, spf, max_gap);
    // Two loops' audio sent in one go (the frame number jumps by 2): not a loss.
    frame += 2;
    found = 0;
    for (uint32_t first = 0; first < 1067; first += 256)
    {
        uint32_t count = 1067 - first < 256 ? 1067 - first : 256;
        found += net_audio_gaps_next(&gaps, frame, first, count, spf, max_gap);
    }
    frame++;
    found += net_audio_gaps_next(&gaps, frame, 0, 256, spf, max_gap);
    check(found == 0, "audio gaps: two loops in one go aren't a loss");
    // A pause (the frame jumps far): not filled.
    frame += 300;
    check(net_audio_gaps_next(&gaps, frame, 256, 256, spf, max_gap) == 0, "audio gaps: a pause isn't filled");
}

int main(int argc, char** argv)
{
    check_audio_gaps();
    if (argc < 2 || !net_init())
    {
        std::printf("FAIL usage: frontend_net_client_service_test <scratch folder>\n");
        return 1;
    }
    std::string folder = argv[1];
    host_fs_make_directories(folder.c_str());
    std::string host_identity_path = folder + "/host_identity.cfg";
    std::string client_identity_path = folder + "/client_identity.cfg";
    std::string host_devices = folder + "/host_devices.cfg";
    std::string client_hosts = folder + "/client_hosts.cfg";
    std::remove(host_devices.c_str());
    std::remove(client_hosts.c_str());
    NetKeypair host_key;
    NetKeypair client_key;
    check(net_identity_load_or_create(host_identity_path.c_str(), &host_key) &&
              net_identity_load_or_create(client_identity_path.c_str(), &client_key),
          "identities");
    // Already paired, both ways, with STREAM access.
    NetTrust host_trust;
    net_trust_add(&host_trust, client_key.public_key, "CLIENT");
    host_trust.devices[0].grants = NET_CAP_GAMEPAD | NET_CAP_STREAM;
    NetTrust client_trust;
    net_trust_add(&client_trust, host_key.public_key, "HOST");
    check(net_trust_save(&host_trust, host_devices.c_str()) && net_trust_save(&client_trust, client_hosts.c_str()),
          "lists saved");

    NetService* host = new NetService();
    NetDeviceInfo host_info = test_device("HOST", false);
    check(net_service_start(host, 0, &host_info, &host_key, host_devices.c_str()), "host started");
    net_service_lock(host);
    uint16_t port = net_host_port(&host->access.session.host);
    net_service_unlock(host);

    NetClientService* client = new NetClientService();
    client->stream.play_audio = false;
    NetDeviceInfo phone_info = test_device("CLIENT", true);
    check(net_client_service_start(client, &client_key, &phone_info, client_hosts.c_str()), "client started");
    NetAddress address;
    net_address_from_text("127.0.0.1", port, &address);
    net_client_service_lock(client);
    check(net_client_connect(&client->client, address, false), "client connecting");
    net_client_service_unlock(client);

    // Connect: the ready event through the client's queue.
    bool ready = false;
    for (int i = 0; i < 400 && !ready; i++)
    {
        host_drain(host);
        net_client_service_lock(client);
        NetClientEvent event;
        while (net_client_service_next(client, &event))
        {
            ready = ready || event.type == NetClientEventType::ready;
        }
        net_client_service_unlock(client);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    check(ready, "ready came through the client's queue (its thread did the handshake)");

    net_client_service_lock(client);
    check(net_client_service_set_stream(client, NET_STREAM_WANT_VIDEO | NET_STREAM_WANT_AUDIO), "stream asked for");
    net_client_service_unlock(client);
    for (int i = 0; i < 100 && !net_service_streaming(host); i++)
    {
        host_drain(host);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    check(net_service_streaming(host), "the host streams to us");

    // 60 frames, as a host's loop hands them over; each one must arrive exact.
    NetStreamInfo info;
    info.width = WIDTH;
    info.height = HEIGHT;
    info.format = FramePixelFormat::rgb565;
    info.aspect = 4.0 / 3.0;
    info.fps = 60.0;
    info.sample_rate = 32040.0;
    std::vector<uint8_t> sent;
    std::vector<int16_t> audio(SAMPLES * 2, 100);
    std::vector<uint8_t> got;
    uint32_t got_frames = 0;
    uint32_t exact = 0;
    uint32_t right_inputs = 0;
    uint32_t last_frame = 0;
    for (uint32_t n = 1; n <= 60; n++)
    {
        make_frame(&sent, n);
        uint32_t inputs[NET_MAX_PEERS];
        for (uint32_t& input : inputs)
        {
            input = n % 2 == 0 ? 1000 + n : 0;   // every other frame: none told with the rest
        }
        net_service_submit_frame(host, 0, sent.data(), WIDTH, HEIGHT, FramePixelFormat::rgb565, n, &info, inputs);
        net_service_submit_audio(host, 0, audio.data(), SAMPLES, n);
        host_drain(host);
        // Wait for this frame (on loopback it comes within a few ms; a slow
        // CI runner, macOS's, has taken longer than 100 ms).
        for (int wait = 0; wait < 250; wait++)
        {
            uint32_t width = 0;
            uint32_t height = 0;
            FramePixelFormat format = FramePixelFormat::xrgb8888;
            uint32_t frame = 0;
            NetStreamInfo frame_info;
            uint32_t input = 1;
            if (net_client_service_take_frame(client, &got, &width, &height, &format, &frame, &frame_info, &input))
            {
                got_frames++;
                right_inputs += input == (frame % 2 == 0 ? 1000u + frame : 0u) ? 1u : 0u;
                last_frame = frame;
                if (frame == n && width == WIDTH && height == HEIGHT && format == FramePixelFormat::rgb565 &&
                    got.size() == sent.size() && std::memcmp(got.data(), sent.data(), sent.size()) == 0 &&
                    frame_info.sample_rate == info.sample_rate)
                {
                    exact++;
                }
                if (frame == n)
                {
                    break;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
    if (got_frames < 55 || exact < 55)
    {
        std::printf("frames: %u arrived, %u exact, the last %u\n", got_frames, exact, last_frame);
    }
    check(got_frames >= 55, "frames arrived");
    check(exact >= 55, "they arrived exact, with their stream_info");
    check(last_frame == 60, "the last one too");
    check(right_inputs == got_frames, "each with the pad state it ran with, or none");

    NetClientStreamStats stats;
    net_client_service_lock(client);
    net_client_service_stream_stats(client, &stats);
    net_client_service_unlock(client);
    check(stats.frames >= 55 && stats.lost == 0, "counted, none lost");
    check(stats.audio_samples >= 50ull * SAMPLES, "audio arrived");
    check(stats.bytes > 0, "bytes counted");

    // Pacing: with a queue of 3, frames that come together are all taken, in
    // order; with 1 only the newest.
    net_client_service_set_frame_queue(client, 3);
    for (uint32_t n = 61; n <= 63; n++)
    {
        make_frame(&sent, n);
        net_service_submit_frame(host, 0, sent.data(), WIDTH, HEIGHT, FramePixelFormat::rgb565, n, &info);
        // Each one coded before the next is handed over (the host's loop runs a frame at a time).
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    uint32_t in_order[3] = {};
    uint32_t taken = 0;
    for (int32_t i = 0; i < 3; i++)
    {
        uint32_t width = 0;
        uint32_t height = 0;
        FramePixelFormat format = FramePixelFormat::rgb565;
        uint32_t frame = 0;
        NetStreamInfo frame_info;
        if (net_client_service_take_frame(client, &got, &width, &height, &format, &frame, &frame_info))
        {
            in_order[taken++] = frame;
        }
    }
    check(taken == 3 && in_order[0] == 61 && in_order[1] == 62 && in_order[2] == 63, "a queue of 3: all taken, in order");
    net_client_service_set_frame_queue(client, 1);
    for (uint32_t n = 64; n <= 66; n++)
    {
        make_frame(&sent, n);
        net_service_submit_frame(host, 0, sent.data(), WIDTH, HEIGHT, FramePixelFormat::rgb565, n, &info);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    {
        uint32_t width = 0;
        uint32_t height = 0;
        FramePixelFormat format = FramePixelFormat::rgb565;
        uint32_t frame = 0;
        NetStreamInfo frame_info;
        bool newest = net_client_service_take_frame(client, &got, &width, &height, &format, &frame, &frame_info) &&
                      frame == 66;
        bool more = net_client_service_take_frame(client, &got, &width, &height, &format, &frame, &frame_info);
        check(newest && !more, "a queue of 1: only the newest");
    }

    // Stop: the host stops streaming, the counts start over.
    net_client_service_lock(client);
    check(net_client_service_set_stream(client, 0), "stream stopped");
    net_client_service_stream_stats(client, &stats);
    net_client_service_unlock(client);
    for (int i = 0; i < 100 && net_service_streaming(host); i++)
    {
        host_drain(host);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    check(!net_service_streaming(host), "the host stopped");
    check(stats.frames == 0, "the counts start over");

    // A stream that restarts at a lower frame number (the host restarted, or
    // another host): the first keyframe is shown at once, not dropped as a
    // late piece of a frame already shown (the last one above was 66).
    net_client_service_lock(client);
    check(net_client_service_set_stream(client, NET_STREAM_WANT_VIDEO | NET_STREAM_WANT_AUDIO), "stream asked for again");
    net_client_service_unlock(client);
    for (int i = 0; i < 100 && !net_service_streaming(host); i++)
    {
        host_drain(host);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    {
        bool restarted = false;
        for (uint32_t n = 1; n <= 20 && !restarted; n++)
        {
            make_frame(&sent, n);
            net_service_submit_frame(host, 0, sent.data(), WIDTH, HEIGHT, FramePixelFormat::rgb565, n, &info);
            host_drain(host);
            for (int wait = 0; wait < 10 && !restarted; wait++)
            {
                uint32_t width = 0;
                uint32_t height = 0;
                FramePixelFormat format = FramePixelFormat::rgb565;
                uint32_t frame = 0;
                NetStreamInfo frame_info;
                restarted = net_client_service_take_frame(client, &got, &width, &height, &format, &frame, &frame_info) &&
                            frame <= 20;
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
        }
        check(restarted, "a restarted stream with lower frame numbers shows pictures");
    }
    net_client_service_lock(client);
    check(net_client_service_set_stream(client, 0), "stream stopped again");
    net_client_service_unlock(client);
    for (int i = 0; i < 100 && net_service_streaming(host); i++)
    {
        host_drain(host);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    // A speed test's data while the app does not drain: counted on the
    // client's thread, none of it queued, so the report behind it gets through.
    check(g_host_peer != NET_NO_PEER, "the host saw the client's peer (speed)");
    {
        constexpr uint32_t SPEED_ID = 7;
        constexpr uint32_t SPEED_PACKETS = NET_CLIENT_SERVICE_QUEUE * 2;
        net_client_service_lock(client);
        NetClientEvent discard;
        while (net_client_service_next(client, &discard))
        {
        }
        net_speed_receiver_start(&client->speed, SPEED_ID, 0, 0.0);
        net_client_service_unlock(client);
        uint8_t packet[NET_SPEED_PACKET_SIZE];
        for (uint32_t i = 0; i < SPEED_PACKETS; i++)
        {
            size_t size = net_speed_write_data(packet, sizeof(packet), SPEED_ID, i);
            net_service_lock(host);
            net_access_send(&host->access, g_host_peer, NetChannel::input, packet, size);
            net_service_unlock(host);
            if (i % 50 == 49)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        }
        NetSpeedReport host_report;
        host_report.id = SPEED_ID;
        host_report.direction = NetSpeedDirection::down;
        host_report.packets = SPEED_PACKETS;
        uint8_t report[64];
        size_t report_size = net_speed_write_report(report, sizeof(report), &host_report);
        net_service_lock(host);
        net_access_send(&host->access, g_host_peer, NetChannel::control, report, report_size);
        net_service_unlock(host);
        bool saw_report = false;
        uint32_t queued = 0;
        for (int i = 0; i < 200 && !saw_report; i++)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            net_client_service_lock(client);
            NetClientEvent event;
            while (net_client_service_next(client, &event))
            {
                queued++;
                saw_report = saw_report || (event.type == NetClientEventType::message && event.size > 0 &&
                                            event.data[0] == NET_SPEED_REPORT);
            }
            net_client_service_unlock(client);
        }
        net_client_service_lock(client);
        NetSpeedReport ours;
        net_speed_receiver_report(&client->speed, NetSpeedDirection::down, &ours);
        uint32_t dropped = client->dropped;
        client->speed.active = false;
        net_client_service_unlock(client);
        check(saw_report, "speed: the host's report comes through behind the data");
        check(queued == 1, "speed: the data isn't queued as events");
        check(dropped == 0, "speed: nothing dropped from the queue");
        // The local link may lose a few; far more than the queue holds must count.
        check(ours.packets > NET_CLIENT_SERVICE_QUEUE && ours.packets <= SPEED_PACKETS &&
                  ours.bytes == static_cast<uint64_t>(ours.packets) * NET_SPEED_PACKET_SIZE,
              "speed: the data is counted on the thread");
    }

    // The host floods messages while the app does not drain, then the
    // connection goes: the queue's reserve keeps the client's `closed`.
    check(g_host_peer != NET_NO_PEER, "the host saw the client's peer");
    net_client_service_lock(client);
    {
        NetClientEvent discard;
        while (net_client_service_next(client, &discard))
        {
        }
    }
    net_client_service_unlock(client);
    {
        const uint8_t flood[] = {NET_MESSAGE_FIRST_APP, 'f', 'l'};
        for (uint32_t i = 0; i < NET_CLIENT_SERVICE_QUEUE + 100; i++)
        {
            net_service_lock(host);
            net_access_send(&host->access, g_host_peer, NetChannel::control, flood, sizeof(flood));
            net_service_unlock(host);
            if (i % 50 == 49)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        }
        uint32_t queued = 0;
        for (int i = 0; i < 100; i++)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            net_client_service_lock(client);
            uint32_t now = client->count;
            net_client_service_unlock(client);
            if (now == queued && now >= NET_CLIENT_SERVICE_QUEUE - NET_CLIENT_SERVICE_QUEUE_RESERVE)
            {
                break;
            }
            queued = now;
        }
        check(queued == NET_CLIENT_SERVICE_QUEUE - NET_CLIENT_SERVICE_QUEUE_RESERVE,
              "messages fill the client's queue only up to the reserve");
        net_service_lock(host);
        net_access_close(&host->access, g_host_peer);
        net_service_unlock(host);
        bool saw_closed = false;
        for (int i = 0; i < 100 && !saw_closed; i++)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            net_client_service_lock(client);
            NetClientEvent event;
            while (net_client_service_next(client, &event))
            {
                saw_closed = saw_closed || event.type == NetClientEventType::closed;
            }
            net_client_service_unlock(client);
        }
        check(saw_closed, "the client's closed event survives a flood of messages");
    }

    net_client_service_lock(client);
    net_client_close(&client->client);
    net_client_service_unlock(client);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    net_client_service_stop(client);
    check(!client->thread.joinable(), "stopped: the thread is joined");
    net_client_service_stop(client);   // twice is fine
    net_service_stop(host);
    delete client;
    delete host;
    net_shutdown();
    if (g_failures == 0)
    {
        std::printf("net client service: all checks passed\n");
        return 0;
    }
    std::printf("%d check(s) failed\n", g_failures);
    return 1;
}
