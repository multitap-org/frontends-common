// net_probe as a client: --connect / --pair, the scripted pads, ping, and the
// events it prints. The other parts are beside it (net_probe.h).

#include "net_probe.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "net_build.h"
#include "input_devices.h"
#include "net_input.h"

// An application message: its type byte, then the text.
static std::vector<uint8_t> app_message(const char* text)
{
    std::vector<uint8_t> bytes;
    bytes.push_back(NET_MESSAGE_FIRST_APP);
    for (size_t i = 0; text[i] != '\0'; i++)
    {
        bytes.push_back(static_cast<uint8_t>(text[i]));
    }
    return bytes;
}

static uint32_t button_bit(InputButton button)
{
    return 1u << static_cast<uint32_t>(button);
}

// The scripted pad at `t` seconds after it started: START first (a port
// joins on it), then each input in turn.
static void pad_script(double t, NetPadState* state)
{
    *state = {};
    if (t < 0.3)
    {
        return;
    }
    if (t < 0.6)
    {
        state->buttons = button_bit(InputButton::start);
        return;
    }
    double cycle = std::fmod(t - 0.6, 1.2);
    if (cycle < 0.3)
    {
        state->buttons = button_bit(InputButton::dpad_right);
    }
    else if (cycle < 0.4)
    {
        state->buttons = button_bit(InputButton::south);   // a short press
    }
    else if (cycle < 0.8)
    {
        state->axes[static_cast<uint32_t>(InputAxis::left_x)] = -32767;   // full left
    }
}

// The same script as RetroPad bits (RETRO_DEVICE_ID_JOYPAD_*).
static void retropad_script(double t, NetRetroPadState* state)
{
    *state = {};
    if (t < 0.3)
    {
        return;
    }
    if (t < 0.6)
    {
        state->buttons = 1u << 3;   // START
        return;
    }
    double cycle = std::fmod(t - 0.6, 1.2);
    if (cycle < 0.3)
    {
        state->buttons = 1u << 7;   // RIGHT
    }
    else if (cycle < 0.4)
    {
        state->buttons = 1u << 0;   // B, a short press
    }
    else if (cycle < 0.8)
    {
        state->analog[0][0] = -32767;   // left stick full left
    }
}

int net_probe_run_client(uint16_t port, double seconds, const char* at, const char* code, const std::string* dir,
                         bool pad, bool retropad, ContentProbe* content, bool ping, bool speedtest, WatchProbe* watch,
                         const char* beacon)
{
    NetKeypair identity;
    NetAddress address;
    bool via_beacon = at[0] == '#';
    // "--pair internet --code CODE": through the beacon (the host shows the code).
    bool via_link = code != nullptr && std::strcmp(at, "internet") == 0;
    if (via_link && (net_probe_typed_code == nullptr || !net_pair_code_valid(net_probe_typed_code)))
    {
        std::printf("--pair internet needs --code CODE (the 9 digits the host shows)\n");
        return 1;
    }
    if (via_link)
    {
        beacon = beacon != nullptr ? beacon : NET_BEACON_DEFAULT_SERVER;
        via_beacon = true;
    }
    if (!net_probe_load_identity(dir, &identity) || (!via_beacon && !net_address_from_text(at, port, &address)))
    {
        return 1;
    }
    if (via_beacon && beacon == nullptr)
    {
        std::printf("--connect #N needs --beacon SERVER\n");
        return 1;
    }
    NetClient* client = new NetClient();
    std::string devices = *dir + "/net_probe_devices.cfg";
    NetDeviceInfo info = net_probe_info("NET PROBE");
    bool started = net_client_create(client, &identity, &info, devices.c_str());
    net_client_set_verify_build(client, net_build_verify, nullptr);
    if (started && via_beacon)
    {
        NetAddress servers[NET_BEACON_MAX_SERVERS];
        uint32_t count = net_address_resolve(beacon, NET_BEACON_DEFAULT_PORT, servers);
        net_client_set_signal(client, net_signal_url(beacon).c_str(), net_signal_stun(beacon).c_str());
        if (via_link)
        {
            std::printf("pairing through the beacon %s (%u address(es))\n", beacon, static_cast<unsigned>(count));
            started = net_client_pair_beacon(client, servers, count, net_probe_typed_code);
            net_probe_typed_code = nullptr;
        }
        else
        {
            uint32_t device = static_cast<uint32_t>(std::atoi(at + 1));
            if (device < client->paired.trust.devices.size())
            {
                std::printf("meeting \"%s\" through the beacon (%u address(es))\n",
                            client->paired.trust.devices[device].name.c_str(), static_cast<unsigned>(count));
            }
            started = net_client_connect_beacon(client, servers, count, device);
        }
    }
    else if (started)
    {
        started = net_client_connect(client, address, code != nullptr);
    }
    if (!started)
    {
        net_client_destroy(client);
        delete client;
        return 1;
    }
    int result = 2;
    bool done = false;
    bool ready = false;
    NetPadSender sender;
    std::chrono::steady_clock::time_point pad_start;
    std::chrono::steady_clock::time_point next_state;
    uint32_t states_sent = 0;
    NetGameState game_state;
    bool action_released = false;
    NetRetroPadSender retropad_sender;
    SpeedProbe speed;
    std::chrono::steady_clock::time_point next_ping = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point end =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<int64_t>(seconds * 1000.0));
    while (!done && std::chrono::steady_clock::now() < end)
    {
        NetClientEvent event;
        while (net_client_poll(client, &event))
        {
            if (event.type == NetClientEventType::code_needed)
            {
                if (event.retry)
                {
                    std::printf("wrong code: \"%s\" shows a new one\n", event.host.name);
                }
                // Our pair_ask goes out first (it's only sent while we poll), so
                // the host shows its code before we wait on stdin.
                std::string host_name = event.host.name;
                NetClientEvent ignored;
                for (int i = 0; i < 30; i++)
                {
                    while (net_client_poll(client, &ignored))
                    {
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
                char typed[64] = {};
                if (!net_probe_read_code(host_name.c_str(), typed, sizeof(typed)) || !net_client_enter_code(client, typed))
                {
                    std::printf("not 9 digits: giving up\n");
                    net_client_close(client);
                }
                std::fflush(stdout);
                continue;
            }
            if (event.type == NetClientEventType::ready)
            {
                std::printf("%s \"%s\" (%s%s; we may use: %s), ", event.newly_paired ? "paired with" : "welcomed by",
                            event.host.name, net_app_kind_name(event.host.kind),
                            event.host_signed ? "" : ", unsigned build", net_probe_caps_text(event.caps).c_str());
                net_probe_print_key("its key is", client->host_key);
                if (event.newly_paired && event.device >= 0)
                {
                    net_client_set_grants(client, static_cast<uint32_t>(event.device), net_probe_give);
                    std::printf("it may use here: %s\n", net_probe_caps_text(net_probe_give).c_str());
                }
                std::vector<uint8_t> control = app_message("hello on control");
                std::vector<uint8_t> input = app_message("hello on input");
                net_client_send(client, NetChannel::control, control.data(), control.size());
                if (!pad)
                {
                    net_client_send(client, NetChannel::input, input.data(), input.size());
                }
                result = 0;
                ready = true;
                net_probe_content_send(client, content);
                if (speedtest)
                {
                    speed.on = true;
                    net_probe_speed_next(client, &speed);
                }
                if (watch->on)
                {
                    uint8_t start[2];
                    net_client_send(client, NetChannel::control, start,
                                    net_stream_write_start(start, sizeof(start),
                                                           NET_STREAM_WANT_VIDEO | NET_STREAM_WANT_AUDIO));
                    if (watch->tuning)
                    {
                        uint8_t tuning[8];
                        net_client_send(client, NetChannel::control, tuning,
                                        net_stream_write_tuning(tuning, sizeof(tuning), NET_STREAM_TUNING,
                                                                &watch->tuning_asked));
                    }
                }
                pad_start = std::chrono::steady_clock::now();
                next_state = pad_start;
            }
            else if (event.type == NetClientEventType::refused)
            {
                std::printf("refused: %s\n", net_probe_refusal_text(event.refusal));
                done = true;
            }
            else if (event.type == NetClientEventType::message && event.channel == NetChannel::control &&
                     net_content_read_game_state(event.data, event.size, &game_state))
            {
                if (game_state.running)
                {
                    std::printf("running: %s %s (%s)%s%s\n", game_state.core_name.c_str(),
                                game_state.core_version.c_str(), game_state.core_file.c_str(),
                                game_state.game.empty() ? "" : ", ", game_state.game.c_str());
                }
                else
                {
                    std::printf("running: nothing\n");
                }
            }
            else if (event.type == NetClientEventType::message && content->ask != ContentAsk::none &&
                     event.channel == NetChannel::control)
            {
                done = net_probe_content_receive(client, content, event.data, event.size);
            }
            else if (event.type == NetClientEventType::message && event.channel == NetChannel::stream)
            {
                net_probe_watch_packet(client, watch, event.data, event.size);
            }
            else if (event.type == NetClientEventType::message && event.channel == NetChannel::control &&
                     event.size > 0 && event.data[0] == NET_STREAM_TUNING_RESULT)
            {
                NetStreamTuning tuning_result;
                if (net_stream_read_tuning(event.data, event.size, NET_STREAM_TUNING_RESULT, &tuning_result))
                {
                    const char* modes[4] = {"host", "off", "auto", "manual"};
                    std::printf("tuning: %s, frame delay %u ms%s, run-ahead %u\n",
                                modes[static_cast<uint8_t>(tuning_result.delay)], static_cast<unsigned>(tuning_result.delay_ms),
                                (tuning_result.flags & NET_STREAM_TUNING_WAITS_FOR_PRESENT) != 0 ? " (waits for present)" : "",
                                static_cast<unsigned>(tuning_result.run_ahead));
                }
            }
            else if (event.type == NetClientEventType::message && event.channel == NetChannel::control &&
                     net_stream_read_info(event.data, event.size, &watch->info))
            {
                watch->has_info = true;
                std::printf("stream: %ux%u, aspect %.4f, %.3f fps, audio %.1f Hz\n", watch->info.width,
                            watch->info.height, watch->info.aspect, watch->info.fps, watch->info.sample_rate);
                if (watch->headless && !watch->headless_sent)
                {
                    uint8_t go[2];
                    net_client_send(client, NetChannel::control, go, net_stream_write_go_headless(go, sizeof(go), true));
                    watch->headless_sent = true;
                }
            }
            else if (event.type == NetClientEventType::message && event.channel == NetChannel::control &&
                     event.size > 0 && event.data[0] == NET_STREAM_HEADLESS_STATE)
            {
                bool headless_on = false;
                bool headless_yours = false;
                if (net_stream_read_headless_state(event.data, event.size, &headless_on, &headless_yours))
                {
                    std::printf("headless: %s%s\n", headless_on ? "on" : "off",
                                headless_on ? (headless_yours ? " (ours)" : " (another device)") : "");
                }
            }
            else if (event.type == NetClientEventType::message && event.channel == NetChannel::input &&
                     net_speed_receive(&speed.receiver, event.data, event.size, net_seconds()))
            {
                // a speed test packet, counted
            }
            else if (event.type == NetClientEventType::message && event.channel == NetChannel::control &&
                     event.size > 0 && event.data[0] == NET_SPEED_REPORT)
            {
                NetSpeedReport report;
                if (net_speed_read_report(event.data, event.size, &report))
                {
                    net_probe_speed_report(client, &speed, &report);
                    done = speed.done;
                }
            }
            else if (event.type == NetClientEventType::message)
            {
                net_probe_print_message(event.channel, event.data, event.size);
            }
            else if (event.type == NetClientEventType::unpaired)
            {
                std::printf("the host unpaired us (forgotten here too)\n");
            }
            else if (event.type == NetClientEventType::closed)
            {
                std::printf("the host closed the connection\n");
                done = true;
            }
        }
        // --speedtest up: our packets that are due.
        if (speed.on && speed.sender.active)
        {
            uint8_t packet[NET_SPEED_PACKET_SIZE];
            uint32_t due = net_speed_sender_due(&speed.sender, net_seconds());
            for (uint32_t i = 0; i < due; i++)
            {
                size_t size = net_speed_write_data(packet, sizeof(packet), speed.sender.id, speed.sender.sent);
                net_client_send(client, NetChannel::input, packet, size);
                net_speed_sender_sent(&speed.sender, size);
            }
        }
        // --ping (and --watch's numbers): once a second.
        if ((ping || watch->on) && ready && std::chrono::steady_clock::now() >= next_ping)
        {
            if (!ping)
            {
                next_ping += std::chrono::seconds(1);
            }
            if (watch->on)
            {
                std::printf("watch: %u frames, %.2f Mbit/s, audio %u samples, lost %u, keyframe requests %u\n",
                            watch->frames, static_cast<double>(watch->bytes) * 8.0 / 1000000.0, watch->audio_samples,
                            watch->receiver.lost, watch->keyframe_requests);
                watch->frames = 0;
                watch->bytes = 0;
                watch->audio_samples = 0;
            }
        }
        if (ping && ready && std::chrono::steady_clock::now() >= next_ping)
        {
            NetLinkStats stats;
            if (net_client_stats(client, &stats))
            {
                std::printf("ping %u ms  jitter %u ms  loss %.1f%%\n", stats.round_trip_ms, stats.jitter_ms,
                            static_cast<double>(stats.loss) * 100.0);
            }
            next_ping += std::chrono::seconds(1);
        }
        // --unpair: right away once in.
        if (content->ask == ContentAsk::unpair && ready && !action_released)
        {
            std::printf("unpairing from \"%s\"\n", client->host.name);
            net_client_unpair(client, static_cast<uint32_t>(client->device));
            action_released = true;
        }
        // --device-port: a second in, after the list.
        if (content->ask == ContentAsk::device_port && ready && !action_released &&
            std::chrono::steady_clock::now() - pad_start > std::chrono::seconds(1))
        {
            uint8_t request[16];
            size_t size = net_settings_write_device_port(request, sizeof(request), content->controller, content->device,
                                                         static_cast<int8_t>(content->port - 1));
            net_client_send(client, NetChannel::control, request, size);
            std::printf("asked to move controller %u to port %d\n", content->controller, content->port);
            action_released = true;
        }
        // --port-device: a second in, so a --retropad pad has joined a port.
        if (content->ask == ContentAsk::port_device && ready && !action_released &&
            std::chrono::steady_clock::now() - pad_start > std::chrono::seconds(1))
        {
            uint8_t request[16];
            size_t size = net_settings_write_port_device(request, sizeof(request),
                                                         static_cast<uint8_t>(content->pad_index), content->device);
            net_client_send(client, NetChannel::control, request, size);
            action_released = true;
        }
        // --action: released a second after the press (a hold action needs it).
        if (content->ask == ContentAsk::action && ready && !action_released &&
            std::chrono::steady_clock::now() - pad_start > std::chrono::seconds(1))
        {
            uint8_t release[64];
            size_t size = net_settings_write_action(release, sizeof(release), content->key, false);
            net_client_send(client, NetChannel::control, release, size);
            action_released = true;
        }
        // The pad: one state every 1/60 s, like a frontend's frame.
        std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
        if (pad && ready && now >= next_state)
        {
            uint8_t packet[3 + NET_INPUT_HISTORY * NET_RETROPAD_STATE_SIZE];
            size_t size = 0;
            double t = std::chrono::duration<double>(now - pad_start).count();
            if (retropad)
            {
                NetRetroPadState state;
                retropad_script(t, &state);
                size = net_input_push_retropad(&retropad_sender, 0, &state, packet, sizeof(packet));
            }
            else
            {
                NetPadState state;
                pad_script(t, &state);
                size = net_input_push(&sender, 0, &state, packet, sizeof(packet));
            }
            if (net_client_send(client, NetChannel::input, packet, size))
            {
                states_sent++;
            }
            next_state += std::chrono::microseconds(16667);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds((pad || speed.on || watch->on) && ready ? 1 : 10));
    }
    if (pad)
    {
        std::printf("sent %u pad states\n", states_sent);
    }
    if (watch->on)
    {
        std::printf("watch: %u frames shown in all, %u lost, %.2f MB received, %u packets dropped on purpose\n",
                    watch->receiver.shown, watch->receiver.lost, static_cast<double>(watch->total_bytes) / 1000000.0,
                    watch->dropped);
        net_probe_watch_save(watch);
    }
    net_client_close(client);
    for (int i = 0; i < 20; i++)   // let the goodbye go out
    {
        NetClientEvent event;
        while (net_client_poll(client, &event))
        {
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    net_client_destroy(client);
    delete client;
    return result;
}
