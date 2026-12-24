// Checks net_service.h over loopback: a paired client connects to a host
// whose network runs on its own thread; its events arrive through the queue
// (copied: valid after the thread polled again), sending under the lock
// works, and stopping joins the thread cleanly.
//
// Usage: frontend_net_service_test <scratch folder>
// Exit code 0 = all checks passed. Each failure is printed.

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

#include "host_fs.h"
#include "net_client.h"
#include "net_service.h"
#include "test_check.h"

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

int main(int argc, char** argv)
{
    if (argc < 2 || !net_init())
    {
        std::printf("FAIL usage: frontend_net_service_test <scratch folder>\n");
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
    // Already paired, both ways.
    NetTrust host_trust;
    net_trust_add(&host_trust, client_key.public_key, "CLIENT");
    host_trust.devices[0].grants = NET_CAPS_ALL;
    NetTrust client_trust;
    net_trust_add(&client_trust, host_key.public_key, "HOST");
    check(net_trust_save(&host_trust, host_devices.c_str()) && net_trust_save(&client_trust, client_hosts.c_str()),
          "lists saved");

    NetService* service = new NetService();
    NetDeviceInfo host_info = test_device("HOST", false);
    check(net_service_start(service, 0, &host_info, &host_key, host_devices.c_str()), "service started");
    net_service_lock(service);
    uint16_t port = net_host_port(&service->access.session.host);
    net_service_unlock(service);

    NetClient* client = new NetClient();
    NetDeviceInfo client_info = test_device("CLIENT", true);
    check(net_client_create(client, &client_key, &client_info, client_hosts.c_str()), "client created");
    NetAddress address;
    net_address_from_text("127.0.0.1", port, &address);
    check(net_client_connect(client, address, false), "client connecting");

    bool host_authorized = false;
    bool host_got_message = false;
    bool client_ready = false;
    bool client_got_reply = false;
    uint32_t host_peer = NET_NO_PEER;
    for (int i = 0; i < 400 && !(host_got_message && client_got_reply); i++)
    {
        // The client: polled here, like an app's loop.
        NetClientEvent client_event;
        while (net_client_poll(client, &client_event))
        {
            if (client_event.type == NetClientEventType::ready)
            {
                client_ready = true;
                const uint8_t hello[] = {NET_MESSAGE_FIRST_APP, 'h', 'i'};
                net_client_send(client, NetChannel::control, hello, sizeof(hello));
            }
            if (client_event.type == NetClientEventType::message && client_event.size == 3 &&
                client_event.data[1] == 'o' && client_event.data[2] == 'k')
            {
                client_got_reply = true;
            }
        }
        // The host: what its thread queued, as a frontend's loop drains it.
        net_service_lock(service);
        NetAccessEvent event;
        while (net_service_next(service, &event))
        {
            if (event.type == NetAccessEventType::authorized)
            {
                host_authorized = true;
                host_peer = event.peer;
            }
            if (event.type == NetAccessEventType::message && event.size == 3 && event.data != nullptr &&
                std::memcmp(event.data + 1, "hi", 2) == 0)
            {
                host_got_message = true;
                const uint8_t reply[] = {NET_MESSAGE_FIRST_APP, 'o', 'k'};
                net_access_send(&service->access, event.peer, NetChannel::control, reply, sizeof(reply));
            }
        }
        net_service_unlock(service);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    check(client_ready, "the client is welcomed (the thread answered without the frontend polling)");
    check(host_authorized && host_peer != NET_NO_PEER, "the host's authorized event came through the queue");
    check(host_got_message, "a message came through the queue, its payload intact");
    check(client_got_reply, "a reply sent under the lock reached the client");

    // Remote play: audio handed over in a poll with no new video carries the
    // stream's sample rate (the client throws away a piece with rate 0).
    if (client_ready && host_peer != NET_NO_PEER)
    {
        uint8_t start[2];
        size_t start_size = net_stream_write_start(start, sizeof(start), NET_STREAM_WANT_VIDEO | NET_STREAM_WANT_AUDIO);
        check(net_client_send(client, NetChannel::control, start, start_size), "stream_start sent");
        for (int i = 0; i < 100 && !net_service_streaming(service); i++)
        {
            net_service_lock(service);
            NetAccessEvent event;
            while (net_service_next(service, &event))
            {
                uint8_t flags = 0;
                if (event.type == NetAccessEventType::message && event.data != nullptr &&
                    net_stream_read_start(event.data, event.size, &flags))
                {
                    net_service_set_stream(service, event.peer, flags);
                }
            }
            net_service_unlock(service);
            NetClientEvent client_event;
            while (net_client_poll(client, &client_event))
            {
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        check(net_service_streaming(service), "the host streams to the client");
        NetStreamInfo stream_info;
        stream_info.width = 16;
        stream_info.height = 8;
        stream_info.format = FramePixelFormat::rgb565;
        stream_info.aspect = 2.0;
        stream_info.fps = 60.0;
        stream_info.sample_rate = 32040.0;
        std::vector<uint8_t> pixels(16 * 8 * 2, 0x55);
        net_service_submit_frame(service, 0, pixels.data(), 16, 8, FramePixelFormat::rgb565, 1, &stream_info);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));   // the thread sends it
        std::vector<int16_t> audio(64 * 2, 100);
        net_service_submit_audio(service, 0, audio.data(), 64, 1);
        bool got_audio = false;
        double audio_rate = -1.0;
        for (int i = 0; i < 100 && !got_audio; i++)
        {
            // Audio keeps coming, as from a running game, still with no new
            // frame: ENet may drop an unreliable piece (its throttle), and
            // one lost piece mustn't fail the check.
            if (i % 10 == 9)
            {
                net_service_submit_audio(service, 0, audio.data(), 64, 1);
            }
            NetClientEvent client_event;
            while (net_client_poll(client, &client_event))
            {
                if (client_event.type == NetClientEventType::message && client_event.channel == NetChannel::stream &&
                    client_event.size > 0 && client_event.data[0] == NET_STREAM_AUDIO)
                {
                    NetStreamAudio piece;
                    std::vector<int16_t> storage;
                    if (net_stream_read_audio(client_event.data, client_event.size, &piece, &storage))
                    {
                        got_audio = true;
                        audio_rate = piece.sample_rate;
                    }
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        check(got_audio, "audio alone reached the client");
        check(audio_rate == 32040.0, "audio sent without a new frame carries the stream's sample rate");
        // Two sources (the link cable's consoles): the peer moved to source 1
        // is told its console, then gets source 1's picture from a keyframe,
        // never source 0's. Before the big frame below: coding that one
        // holds the thread up, ENet's round trip jumps and its throttle then
        // drops most unreliable packets for a while.
        {
            NetStreamConsole console;
            console.number = 2;
            console.short_name = "GBA 2";
            console.full_name = "GAME BOY ADVANCE 2";
            net_service_set_console(service, 1, &console);
            net_service_lock(service);
            net_service_set_stream_source(service, host_peer, 1);
            check(service->stream.source[host_peer] == 1 && service->stream.flags[host_peer] != 0,
                  "the peer streams source 1");
            net_service_unlock(service);
            // More than anything handed over below, so what's left after the
            // swaps with the thread's vectors is the reservation.
            constexpr size_t RESERVED_PICTURE = 64 * 1024;
            constexpr size_t RESERVED_PAIRS = 8192;
            net_service_reserve_source(service, 1, RESERVED_PICTURE, RESERVED_PAIRS);
            service->frame_lock.lock();
            const uint8_t* reserved_pixels = service->stream.sources[1].pixels.data();
            check(service->stream.sources[1].pixels.capacity() >= RESERVED_PICTURE &&
                      service->stream.sources[1].pixels.empty() &&
                      service->stream.sources[1].audio.capacity() >= RESERVED_PAIRS * 2,
                  "a source's room is reserved, not filled");
            service->frame_lock.unlock();
            std::vector<uint8_t> first(16 * 8 * 2, 0x55);
            std::vector<uint8_t> second(16 * 8 * 2, 0x22);
            NetStreamReceiver receiver;
            bool got_console = false;
            NetStreamConsole told;
            uint32_t pictures = 0;
            bool only_second = true;
            // By time, not by rounds: on a busy machine (other builds, the
            // whole suite at once) a round takes far more than its 10 ms
            // and ENet's throttle drops more, so 300 rounds weren't always
            // enough for three pictures.
            std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            for (uint32_t n = 3; std::chrono::steady_clock::now() < deadline && (!got_console || pictures < 3); n++)
            {
                // Something changes (a delta each frame), never the two bytes checked.
                second[2 + n % (second.size() - 2)] = static_cast<uint8_t>(n);
                net_service_submit_frame(service, 0, first.data(), 16, 8, FramePixelFormat::rgb565, n, &stream_info);
                net_service_submit_frame(service, 1, second.data(), 16, 8, FramePixelFormat::rgb565, n, &stream_info);
                // With its audio, 1 to 3 pieces a frame, as a game's. On a
                // busy machine ENet's throttle drops unreliable packets by a
                // counter of packets sent: with video alone every keyframe
                // asked for can land on a dropped turn, again and again.
                std::vector<int16_t> sound(static_cast<size_t>(NET_STREAM_AUDIO_PIECE) * 2 * (1 + n % 3), 7);
                net_service_submit_audio(service, 1, sound.data(), sound.size() / 2, n);
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                // The host's frontend: a keyframe_request (a lost frame) as
                // piccolo answers it.
                net_service_lock(service);
                NetAccessEvent host_event;
                while (net_service_next(service, &host_event))
                {
                    if (host_event.type == NetAccessEventType::message && host_event.size == 1 &&
                        host_event.data != nullptr && host_event.data[0] == NET_STREAM_KEYFRAME_REQUEST)
                    {
                        net_service_request_keyframe(service, host_event.peer);
                    }
                }
                net_service_unlock(service);
                NetClientEvent client_event;
                while (net_client_poll(client, &client_event))
                {
                    if (client_event.type != NetClientEventType::message)
                    {
                        continue;
                    }
                    if (client_event.channel == NetChannel::control &&
                        net_stream_read_console(client_event.data, client_event.size, &told))
                    {
                        got_console = true;
                    }
                    NetStreamResult result = NetStreamResult::nothing;
                    if (client_event.channel == NetChannel::stream)
                    {
                        result = net_stream_receive_video(&receiver, client_event.data, client_event.size);
                    }
                    if (receiver.asked)
                    {
                        const uint8_t request[] = {NET_STREAM_KEYFRAME_REQUEST};
                        net_client_send(client, NetChannel::control, request, sizeof(request));
                        receiver.asked = false;
                    }
                    if (result == NetStreamResult::frame)
                    {
                        pictures++;
                        only_second = only_second && receiver.decoder.frame.size() == second.size() &&
                                      receiver.decoder.frame[0] == 0x22 && receiver.decoder.frame[1] == 0x22;
                    }
                }
            }
            check(got_console && told.number == 2 && told.short_name == "GBA 2" &&
                      told.full_name == "GAME BOY ADVANCE 2",
                  "the peer moved to source 1 is told its console (stream_console)");
            if (pictures < 3)
            {
                std::printf("source 1: %u picture(s) in 10 s, console %s\n", static_cast<unsigned>(pictures),
                            got_console ? "told" : "not told");
            }
            check(pictures >= 3, "source 1's pictures reach the peer, a keyframe first");
            check(only_second, "only source 1's picture reaches the peer moved there");
            service->frame_lock.lock();
            const NetServiceSource* reserved = &service->stream.sources[1];
            check(reserved->pixels.capacity() >= RESERVED_PICTURE && reserved->work_pixels.capacity() >= RESERVED_PICTURE,
                  "both sides of the picture's swap keep the reservation");
            check(reserved->audio.capacity() >= RESERVED_PAIRS * 2 && reserved->work_audio.capacity() >= RESERVED_PAIRS * 2,
                  "both sides of the audio's swap keep the reservation");
            check(reserved->pixels.data() == reserved_pixels || reserved->work_pixels.data() == reserved_pixels,
                  "the frames handed over never grew the picture's room");
            service->frame_lock.unlock();
            net_service_lock(service);
            net_service_set_stream_source(service, host_peer, 0);   // back on the game's console
            net_service_unlock(service);
        }
        // A noisy picture too big to send (its coded size is over
        // NET_STREAM_MAX_CHUNKS packets): no 0-byte packets go out for it.
        {
            const uint32_t big = 4096;
            NetStreamInfo big_info = stream_info;
            big_info.width = big;
            big_info.height = big;
            std::vector<uint8_t> noise(static_cast<size_t>(big) * big * 2);
            uint32_t seed = 12345;
            for (size_t i = 0; i < noise.size(); i++)
            {
                seed = seed * 1664525u + 1013904223u;
                noise[i] = static_cast<uint8_t>(seed >> 24);
            }
            net_service_submit_frame(service, 0, noise.data(), big, big, FramePixelFormat::rgb565, 2, &big_info);
            uint32_t empty_packets = 0;
            for (int i = 0; i < 200; i++)
            {
                NetClientEvent client_event;
                while (net_client_poll(client, &client_event))
                {
                    if (client_event.type == NetClientEventType::message && client_event.channel == NetChannel::stream &&
                        client_event.size == 0)
                    {
                        empty_packets++;
                    }
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            check(empty_packets == 0, "a frame too big to send goes out as no 0-byte packets");
        }
    }

    // A flood of control messages (not pads) while the frontend doesn't
    // drain: the queue's reserve keeps the device's `closed` (a connection's
    // events must never be lost to a chatty device).
    if (client_ready)
    {
        net_service_lock(service);
        NetAccessEvent discard;
        while (net_service_next(service, &discard))
        {
        }
        net_service_unlock(service);
        const uint8_t flood[] = {NET_MESSAGE_FIRST_APP, 'f', 'l'};
        uint32_t flood_sent = 0;
        for (int round = 0; round < 40 && flood_sent < NET_SERVICE_QUEUE + 200; round++)
        {
            for (int i = 0; i < 50; i++)
            {
                if (net_client_send(client, NetChannel::control, flood, sizeof(flood)))
                {
                    flood_sent++;
                }
            }
            NetClientEvent client_event;
            while (net_client_poll(client, &client_event))
            {
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        check(flood_sent >= NET_SERVICE_QUEUE + 200, "the flood was sent");
        // Wait until the thread has queued what it will (the queue stops growing).
        uint32_t queued = 0;
        for (int i = 0; i < 100; i++)
        {
            NetClientEvent client_event;
            while (net_client_poll(client, &client_event))
            {
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            net_service_lock(service);
            uint32_t now = service->count;
            net_service_unlock(service);
            if (now == queued && now >= NET_SERVICE_QUEUE - NET_SERVICE_QUEUE_RESERVE)
            {
                break;
            }
            queued = now;
        }
        check(queued == NET_SERVICE_QUEUE - NET_SERVICE_QUEUE_RESERVE, "messages fill the queue only up to the reserve");
    }

    net_client_close(client);
    for (int i = 0; i < 20; i++)
    {
        NetClientEvent client_event;
        while (net_client_poll(client, &client_event))
        {
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    {
        bool saw_closed = false;
        net_service_lock(service);
        // Before the frontend drained anything: the thread itself dropped the
        // gone device's stream state (nothing here called set_stream(0)).
        check(!net_service_streaming(service), "a closed device's stream state is cleared by the thread");
        NetAccessEvent event;
        while (net_service_next(service, &event))
        {
            saw_closed = saw_closed || event.type == NetAccessEventType::closed;
        }
        uint32_t lost = service->lost_lifecycle;
        net_service_unlock(service);
        check(saw_closed && lost == 0, "the device's closed event survives a flood of messages");
    }
    // A beacon name, then stop at once: the lookup is let go, nobody waits
    // for it (a dead DNS would stall here otherwise).
    std::chrono::steady_clock::time_point stop_begin = std::chrono::steady_clock::now();
    net_service_set_beacon(service, "beacon.invalid");
    net_service_set_beacon(service, "other.invalid");   // a second name lets the first go too
    net_service_stop(service);
    int64_t stop_ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - stop_begin).count();
    check(stop_ms < 1000, "set_beacon and stop never wait for the lookup");
    check(!service->thread.joinable(), "stopped: the thread is joined");
    net_service_stop(service);   // twice is fine
    net_client_destroy(client);
    delete client;
    delete service;
    net_shutdown();
    return test_result("net service");
}
