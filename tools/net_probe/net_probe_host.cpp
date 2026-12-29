// net_probe as a host: --listen (answers discovery, pairs, takes pads) and
// --share-host (piccolo-share's folders). The other parts are beside it
// (net_probe.h).

#include "net_probe.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

#include "net_build.h"
#include "net_service.h"

int net_probe_run_listener(uint16_t port, const char* name, const std::string* dir, const char* beacon)
{
    NetKeypair identity;
    if (!net_probe_load_identity(dir, &identity))
    {
        return 1;
    }
    NetAccess* access = new NetAccess();
    std::string devices = *dir + "/net_probe_devices.cfg";
    NetDeviceInfo info = net_probe_info(name);
    if (!net_access_create(access, port, &info, &identity, devices.c_str()))
    {
        net_access_destroy(access);
        delete access;
        return 1;
    }
    net_access_set_verify_build(access, net_build_verify, nullptr);
    std::printf("host \"%s\" on port %u, %zu paired device(s) (Ctrl+C to stop)\n", name, static_cast<unsigned>(port),
                access->paired.trust.devices.size());
    if (beacon != nullptr)
    {
        NetAddress servers[NET_BEACON_MAX_SERVERS];
        uint32_t count = net_address_resolve(beacon, NET_BEACON_DEFAULT_PORT, servers);
        for (uint32_t i = 0; i < count; i++)
        {
            char text[64];
            net_address_to_text(servers[i], text, sizeof(text));
            std::printf("beacon at %s\n", text);
        }
        net_access_set_beacon(access, servers, count);
        if (net_access_set_signal(access, net_signal_url(beacon).c_str(), net_signal_stun(beacon).c_str()))
        {
            std::printf("signaling at %s (browsers, WebRTC)\n", net_signal_url(beacon).c_str());
        }
    }
    if (net_probe_show_pairing_code)
    {
        char code[NET_PAIR_CODE_DIGITS + 1];
        if (net_access_show_code(access, net_probe_give, code))
        {
            std::printf("pairing code %.3s %.3s %.3s (5 min): type it on the other device; it may use: %s\n", code,
                        code + 3, code + 6, net_probe_caps_text(net_probe_give).c_str());
        }
    }
    NetBeaconStatus beacon_status = NetBeaconStatus::off;
    uint32_t answered = 0;
    for (;;)
    {
        NetBeaconStatus status = net_access_beacon_status(access);
        if (status != beacon_status)
        {
            beacon_status = status;
            std::printf("beacon: %s", net_beacon_status_name(status));
            for (uint32_t i = 0; i < access->beacon.server_count; i++)
            {
                if (access->beacon.servers[i].has_observed)
                {
                    char text[64];
                    net_address_to_text(access->beacon.servers[i].observed, text, sizeof(text));
                    std::printf(" (it sees us as %s)", text);
                }
            }
            std::printf("\n");
        }
        NetAccessEvent event;
        while (net_access_poll(access, &event))
        {
            const char* device = event.device >= 0 ? access->paired.trust.devices[static_cast<size_t>(event.device)].name.c_str()
                                                   : "?";
            switch (event.type)
            {
            case NetAccessEventType::authorized:
                std::printf("\"%s\" connected (paired before)\n", device);
                break;
            case NetAccessEventType::paired:
                std::printf("paired with \"%s\" (%s%s): it uses %s here\n", device, net_app_kind_name(event.info.kind),
                            event.signed_build ? "" : ", unsigned build", net_probe_caps_text(event.caps).c_str());
                break;
            case NetAccessEventType::granted:
                std::printf("\"%s\" lets us use %s there\n", device, net_probe_caps_text(event.caps).c_str());
                break;
            case NetAccessEventType::code_expired:
                std::printf("the pairing code expired\n");
                break;
            case NetAccessEventType::code_ended:
                std::printf("the pairing code was ended: too many wrong attempts\n");
                break;
            case NetAccessEventType::message:
                net_probe_print_message(event.channel, event.data, event.size);
                break;
            case NetAccessEventType::closed:
                std::printf("\"%s\" disconnected\n", device);
                break;
            case NetAccessEventType::unpaired:
                std::printf("\"%s\" unpaired itself (forgotten here too)\n", event.info.name);
                break;
            case NetAccessEventType::pairing_failed:
                std::printf("pairing failed (too many wrong codes, or not an honest client)\n");
                break;
            case NetAccessEventType::pairing_requested:
            {
                NetCaps grants = net_probe_give & event.info.uses;
                net_access_set_pairing_grants(access, event.peer, grants);
                std::printf("\"%s\" (%s%s) asks to pair%s: type %.3s %.3s %.3s on it; it may use: %s\n", event.info.name,
                            net_app_kind_name(event.info.kind), event.signed_build ? "" : ", unsigned build",
                            event.retry ? " again (the last code was wrong)" : "", event.code, event.code + 3,
                            event.code + 6, net_probe_caps_text(grants).c_str());
                break;
            }
            case NetAccessEventType::request_expired:
                std::printf("\"%s\"'s pairing request timed out\n", device);
                break;
            case NetAccessEventType::guest_joined:
                std::printf("guest \"%s\" joined (peer %u)\n", event.info.name, static_cast<unsigned>(event.peer));
                break;
            case NetAccessEventType::guest_full:
                std::printf("guest \"%s\" turned away: no seat\n", event.info.name);
                break;
            case NetAccessEventType::netplay_core_ok:
                std::printf("netplay seat %u: its core checks out (%s %s)%s\n",
                            static_cast<unsigned>(event.netplay_seat), event.netplay_core.library_name,
                            event.netplay_core.version,
                            event.netplay_check == NetGuestCoreCheck::unverified ? ", build unverified" : "");
                break;
            case NetAccessEventType::netplay_stopped:
                std::printf("netplay seat %u: its game stopped\n", static_cast<unsigned>(event.netplay_seat));
                break;
            case NetAccessEventType::netplay_refused:
                std::printf("netplay guest refused (bye %u, seat %u)\n", static_cast<unsigned>(event.guest_bye),
                            static_cast<unsigned>(event.netplay_seat));
                break;
            case NetAccessEventType::guest_asking:
                std::printf("\"%s\" asks to join from the LAN (peer %u)\n", event.info.name,
                            static_cast<unsigned>(event.peer));
                break;
            case NetAccessEventType::guest_ask_ended:
                std::printf("\"%s\"'s ask ended (bye %u)\n", event.info.name, static_cast<unsigned>(event.guest_bye));
                break;
            case NetAccessEventType::none:
                break;
            }
        }
        if (access->session.host.discovery_requests_answered != answered)
        {
            answered = access->session.host.discovery_requests_answered;
            std::printf("answered %u discovery request(s)\n", answered);
        }
        std::fflush(stdout);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

// A share host like a piccolo with networking on, minus the frontend: what
// SHARE (or --share-*) connects to on one machine.
int net_probe_run_share_host(uint16_t port, const char* name, const std::string* dir, const ShareProbe* share)
{
    NetKeypair identity;
    if (!net_probe_load_identity(dir, &identity))
    {
        return 1;
    }
    std::string share_dir = share->dir.empty() ? *dir : share->dir;
    NetShareFolderPaths paths;
    paths.games.push_back(share_dir);
    paths.saves = share->saves;
    paths.states = share->states;
    paths.screenshots = share->screenshots;
    NetService* service = new NetService();
    std::string devices = *dir + "/net_probe_devices.cfg";
    NetDeviceInfo info = net_probe_info(name);
    if (!net_service_start(service, port, &info, &identity, devices.c_str()))
    {
        delete service;
        return 1;
    }
    net_service_lock(service);
    net_service_set_share_folders(service, &paths);
    std::printf("share host \"%s\" on port %u, sharing %s%s%s%s%s%s%s (Ctrl+C to stop)\n", name,
                static_cast<unsigned>(net_host_port(&service->access.session.host)), share_dir.c_str(),
                share->saves.empty() ? "" : ", saves ", share->saves.c_str(), share->states.empty() ? "" : ", states ",
                share->states.c_str(), share->screenshots.empty() ? "" : ", screenshots ",
                share->screenshots.c_str());
    net_service_unlock(service);
    std::fflush(stdout);   // read from a log while it runs
    for (;;)
    {
        net_service_lock(service);
        NetAccessEvent event;
        while (net_service_next(service, &event))
        {
            if ((event.type == NetAccessEventType::authorized || event.type == NetAccessEventType::paired) &&
                event.device >= 0)
            {
                uint32_t device = static_cast<uint32_t>(event.device);
                net_access_set_grants(&service->access, device, NET_CAPS_ALL);
                std::printf("%s \"%s\": everything\n", event.type == NetAccessEventType::paired ? "paired" : "connected",
                            service->access.paired.trust.devices[device].name.c_str());
            }
            else if (event.type == NetAccessEventType::closed)
            {
                std::printf("peer %u left\n", static_cast<unsigned>(event.peer));
            }
            else if (event.type == NetAccessEventType::pairing_requested)
            {
                net_access_set_pairing_grants(&service->access, event.peer, NET_CAPS_ALL);
                std::printf("\"%s\" asks to pair: type %.3s %.3s %.3s on it\n", event.info.name, event.code, event.code + 3,
                            event.code + 6);
            }
        }
        net_service_unlock(service);
        std::fflush(stdout);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}
