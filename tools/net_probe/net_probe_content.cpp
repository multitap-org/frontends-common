// net_probe's --cores / --list / --load and the settings, actions,
// controllers and devices requests: one request, its pages printed as they
// come. The other parts are beside it (net_probe.h).

#include "net_probe.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static const char* status_text(NetContentStatus status)
{
    switch (status)
    {
    case NetContentStatus::ok:
        return "ok";
    case NetContentStatus::not_found:
        return "not found";
    case NetContentStatus::refused:
        return "refused";
    case NetContentStatus::failed:
        return "failed";
    }
    return "?";
}

void net_probe_content_send(NetClient* client, ContentProbe* probe)
{
    std::vector<uint8_t> out(NET_LINK_MAX_PAYLOAD);
    size_t size = 0;
    if (probe->ask == ContentAsk::cores)
    {
        size = net_content_write_cores_request(out.data(), out.size(), 1, probe->received);
    }
    else if (probe->ask == ContentAsk::list)
    {
        size = net_content_write_list_request(out.data(), out.size(), 1, probe->received, probe->path);
    }
    else if (probe->ask == ContentAsk::load)
    {
        size = net_content_write_load_request(out.data(), out.size(), 1, probe->core, probe->path);
    }
    else if (probe->ask == ContentAsk::settings)
    {
        size = net_settings_write_request(out.data(), out.size(), 1, probe->received, probe->language);
    }
    else if (probe->ask == ContentAsk::set)
    {
        SettingLayer layer = std::strcmp(probe->layer, "core") == 0   ? SettingLayer::core
                             : std::strcmp(probe->layer, "game") == 0 ? SettingLayer::game
                                                                      : SettingLayer::global;
        bool reset = std::strcmp(probe->value, "-") == 0;
        size = net_settings_write_set(out.data(), out.size(), 1, layer, reset, probe->key, reset ? "" : probe->value);
    }
    else if (probe->ask == ContentAsk::actions)
    {
        size = net_settings_write_actions_request(out.data(), out.size(), 1, probe->language);
    }
    else if (probe->ask == ContentAsk::action)
    {
        size = net_settings_write_action(out.data(), out.size(), probe->key, true);
    }
    else if (probe->ask == ContentAsk::controllers)
    {
        size = net_settings_write_controllers_request(out.data(), out.size(), 1);
    }
    else if (probe->ask == ContentAsk::devices)
    {
        size = net_settings_write_devices_request(out.data(), out.size(), 1);
    }

    if (size > 0)
    {
        net_client_send(client, NetChannel::control, out.data(), size);
    }
}

static const char* source_name(uint8_t source)
{
    const char* names[4] = {"default", "global", "core", "game"};
    return source < 4 ? names[source] : "?";
}

static void print_values(const NetSettingValues* values)
{
    std::printf("= %s (%s)", values->effective.c_str(), source_name(values->source));
    if ((values->set & 1) != 0)
    {
        std::printf(" global:%s", values->global.c_str());
    }
    if ((values->set & 2) != 0)
    {
        std::printf(" core:%s", values->core.c_str());
    }
    if ((values->set & 4) != 0)
    {
        std::printf(" game:%s", values->game.c_str());
    }
    std::printf("\n");
}

// Settings and actions answers; true if `data` was one. A complete
// settings listing sets `received` to UINT32_MAX.
static bool content_receive_settings(NetClient* client, ContentProbe* probe, const uint8_t* data, size_t size)
{
    uint32_t id = 0;
    uint32_t start = 0;
    uint32_t total = 0;
    uint8_t layers = 0;
    std::string core;
    std::string game;
    std::vector<NetSetting> settings;
    if (net_settings_read_result(data, size, &id, &start, &total, &layers, &core, &game, &settings))
    {
        if (start == 0)
        {
            std::printf("layers: global%s%s%s%s\n", (layers & NET_LAYER_CORE) != 0 ? ", core " : "", core.c_str(),
                        (layers & NET_LAYER_GAME) != 0 ? ", game " : "", game.c_str());
        }
        for (size_t i = 0; i < settings.size(); i++)
        {
            const NetSetting* setting = &settings[i];
            std::printf("[%s%s%s%s%s] %s (%s) ", setting->page.c_str(), setting->subpage.empty() ? "" : " > ",
                        setting->subpage.c_str(), setting->section.empty() ? "" : " / ", setting->section.c_str(),
                        setting->label.c_str(), setting->values.key.c_str());
            print_values(&setting->values);
        }
        probe->received += static_cast<uint32_t>(settings.size());
        if (probe->received >= total || settings.empty())
        {
            std::printf("%u in all\n", total);
            probe->received = UINT32_MAX;
        }
        else
        {
            net_probe_content_send(client, probe);   // the next page
        }
        return true;
    }
    NetContentStatus status = NetContentStatus::failed;
    NetSettingValues values;
    if (net_settings_read_set_result(data, size, &id, &status, &values))
    {
        std::printf("set %s: %s ", values.key.c_str(), status_text(status));
        print_values(&values);
        return true;
    }
    if (net_settings_read_changed(data, size, &values))
    {
        if (values.key.empty())
        {
            std::printf("changed: all (ask again)\n");
        }
        else
        {
            std::printf("changed: %s ", values.key.c_str());
            print_values(&values);
        }
        return false;
    }
    std::vector<NetDevice> devices;
    if (net_settings_read_devices(data, size, &id, &devices))
    {
        const char* kinds[4] = {"gamepad", "keyboard", "mouse", "network pad"};
        const char* owners[3] = {"host", "other device", "yours"};
        std::printf("devices%s: %zu on ports\n", id == 0 ? " (sent unasked)" : "", devices.size());
        for (size_t i = 0; i < devices.size(); i++)
        {
            std::printf("  controller %u device %u: \"%s\" %s (%s, pad %u), ports", devices[i].controller,
                        devices[i].device, devices[i].name.c_str(), kinds[static_cast<uint8_t>(devices[i].kind)],
                        owners[static_cast<uint8_t>(devices[i].owner)], static_cast<unsigned>(devices[i].pad));
            for (uint32_t p = 0; p < 8; p++)
            {
                if ((devices[i].ports & (1u << p)) != 0)
                {
                    std::printf(" %u", p + 1);
                }
            }
            std::printf("\n");
        }
        return false;
    }
    NetControllers controllers;
    if (net_settings_read_controllers(data, size, &id, &controllers))
    {
        std::printf("controllers%s: pads on ports %d %d %d %d (0 = none)\n", id == 0 ? " (sent unasked)" : "",
                    controllers.pad_ports[0] + 1, controllers.pad_ports[1] + 1, controllers.pad_ports[2] + 1,
                    controllers.pad_ports[3] + 1);
        for (size_t p = 0; p < controllers.ports.size(); p++)
        {
            const NetPort* port = &controllers.ports[p];
            std::printf("  port %zu: device %u, offers", p + 1, port->device);
            for (size_t d = 0; d < port->devices.size(); d++)
            {
                std::printf(" %u=\"%s\"", port->devices[d].id, port->devices[d].name.c_str());
            }
            std::printf("; %zu descriptors", port->descriptors.size());
            for (size_t d = 0; d < port->descriptors.size() && d < 4; d++)
            {
                std::printf(" \"%s\"", port->descriptors[d].name.c_str());
            }
            std::printf("\n");
        }
        return id != 0 && probe->ask == ContentAsk::controllers;
    }
    std::vector<NetAction> actions;
    if (net_settings_read_actions(data, size, &id, &actions))
    {
        std::printf("actions%s:", id == 0 ? " (sent unasked)" : "");
        for (size_t i = 0; i < actions.size(); i++)
        {
            const char* kinds[3] = {"press", "hold", "toggle"};
            std::printf(" %s \"%s\" %s %u;", actions[i].key.c_str(), actions[i].label.c_str(),
                        kinds[static_cast<uint8_t>(actions[i].kind)], actions[i].state);
        }
        std::printf("\n");
        return id != 0 && probe->ask == ContentAsk::actions;
    }
    return false;
}

// True when the answer is complete (or wrong): the probe is done.
bool net_probe_content_receive(NetClient* client, ContentProbe* probe, const uint8_t* data, size_t size)
{
    uint32_t id = 0;
    uint32_t start = 0;
    uint32_t total = 0;
    NetContentStatus status = NetContentStatus::failed;
    std::vector<NetContentCore> cores;
    std::vector<NetContentEntry> entries;
    if (net_content_read_cores_result(data, size, &id, &status, &start, &total, &cores))
    {
        for (size_t i = 0; i < cores.size(); i++)
        {
            std::printf("core %s: %s %s [%s]%s\n", cores[i].file.c_str(), cores[i].name.c_str(),
                        cores[i].version.c_str(), cores[i].extensions.c_str(),
                        (cores[i].flags & NET_CONTENT_CORE_NO_GAME) != 0 ? " (no game too)" : "");
        }
        probe->received += static_cast<uint32_t>(cores.size());
    }
    else if (net_content_read_list_result(data, size, &id, &status, &start, &total, &entries))
    {
        for (size_t i = 0; i < entries.size(); i++)
        {
            const char* kind = entries[i].kind == NetContentKind::folder
                                   ? "folder "
                                   : (entries[i].kind == NetContentKind::archive ? "archive" : "file   ");
            std::printf("%s %12llu  %s\n", kind, static_cast<unsigned long long>(entries[i].size),
                        entries[i].name.c_str());
        }
        probe->received += static_cast<uint32_t>(entries.size());
    }
    else if (net_content_read_load_result(data, size, &id, &status))
    {
        std::printf("load: %s\n", status_text(status));
        return true;
    }
    else if (probe->ask == ContentAsk::settings || probe->ask == ContentAsk::set || probe->ask == ContentAsk::actions ||
             probe->ask == ContentAsk::action || probe->ask == ContentAsk::controllers ||
             probe->ask == ContentAsk::port_device || probe->ask == ContentAsk::devices ||
             probe->ask == ContentAsk::device_port)
    {
        bool done = content_receive_settings(client, probe, data, size);
        if (probe->ask == ContentAsk::settings)
        {
            return probe->received == UINT32_MAX;
        }
        return done && (probe->ask == ContentAsk::actions || probe->ask == ContentAsk::controllers);   // --set / --action: listen until --seconds ends
    }
    else
    {
        return false;   // something else: keep waiting
    }
    if (status != NetContentStatus::ok)
    {
        std::printf("%s\n", status_text(status));
        return true;
    }
    if (probe->received >= total || (cores.empty() && entries.empty()))
    {
        std::printf("%u in all\n", total);
        return true;
    }
    net_probe_content_send(client, probe);   // the next page
    return false;
}
