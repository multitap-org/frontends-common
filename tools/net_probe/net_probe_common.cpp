// What the parts of net_probe share: printing keys and messages, the device
// identity, the pairing options and the code typed. The other parts are
// beside it (net_probe.h).

#include "net_probe.h"

#include <cstdio>
#include <cstring>
#include <string>

void net_probe_print_key(const char* what, const uint8_t* key)
{
    char fingerprint[32];
    net_key_fingerprint(key, fingerprint, sizeof(fingerprint));
    std::printf("%s %s\n", what, fingerprint);
}

// Messages are shown as text, anything unprintable as '.'.
void net_probe_print_message(NetChannel channel, const uint8_t* data, size_t size)
{
    std::printf("message on %s: %zu bytes \"", channel == NetChannel::control ? "control" : "input", size);
    for (size_t i = 0; i < size; i++)
    {
        uint8_t c = data[i];
        std::putchar(c >= 32 && c < 127 ? c : '.');
    }
    std::printf("\"\n");
}

bool net_probe_load_identity(const std::string* dir, NetKeypair* identity)
{
    std::string path = *dir + "/net_probe_identity.cfg";
    if (!net_identity_load_or_create(path.c_str(), identity))
    {
        return false;
    }
    net_probe_print_key("this device is", identity->public_key);
    return true;
}

// Pairing options (main fills them): what we use (--role) and grant
// (--give), the host's --pairing-code, the client's --code.
NetCaps     net_probe_role_uses = NET_CAP_SHARE | NET_CAP_SETTINGS;
NetCaps     net_probe_give = 0;
bool        net_probe_show_pairing_code = false;
const char* net_probe_typed_code = nullptr;

// A set of capabilities to print ("nothing" when empty).
std::string net_probe_caps_text(NetCaps caps)
{
    return caps == 0 ? std::string("nothing") : net_caps_name(caps);
}

// This device as net_probe describes it: a piccolo that offers everything
// (a test tool) and uses --role.
NetDeviceInfo net_probe_info(const char* name)
{
    NetDeviceInfo info;
    net_device_info_set_name(&info, name);
    info.kind = NetAppKind::piccolo;
    info.offers = NET_CAPS_ALL;
    info.uses = net_probe_role_uses;
    return info;
}

// The code the other device shows: --code, or typed on stdin. False if it
// isn't 9 digits.
bool net_probe_read_code(const char* host_name, char* out, size_t capacity)
{
    if (net_probe_typed_code != nullptr)
    {
        std::snprintf(out, capacity, "%s", net_probe_typed_code);
        net_probe_typed_code = nullptr;   // once: a wrong one asks again
    }
    else
    {
        std::printf("type the code shown on \"%s\": ", host_name);
        std::fflush(stdout);
        if (std::fgets(out, static_cast<int>(capacity), stdin) == nullptr)
        {
            out[0] = '\0';
        }
        out[std::strcspn(out, "\r\n ")] = '\0';
    }
    return net_pair_code_valid(out);
}

const char* net_probe_refusal_text(NetClientRefusal refusal)
{
    switch (refusal)
    {
    case NetClientRefusal::none:
        return "?";
    case NetClientRefusal::not_paired:
        return "not paired with this host (use --pair)";
    case NetClientRefusal::pairing_closed:
        return "the host doesn't take pairing requests (or refused us before)";
    case NetClientRefusal::wrong_code:
        return "the host typed our codes wrong too many times";
    case NetClientRefusal::refused:
        return "the host refused";
    case NetClientRefusal::unknown_host:
        return "this host's key isn't one we paired with";
    case NetClientRefusal::connection:
        return "the connection failed";
    case NetClientRefusal::beacon_unreachable:
        return "no beacon server answered";
    case NetClientRefusal::host_offline:
        return "the beacon doesn't know this host (not running, or its internet setting is off)";
    case NetClientRefusal::no_route:
        return "couldn't connect: the beacon introduced us but no path got through the NATs";
    case NetClientRefusal::guest_full:
        return "guest link: every seat is taken";
    case NetClientRefusal::guest_link:
        return "guest link: the session ended, or the host made a new link";
    case NetClientRefusal::guest_kicked:
        return "guest link: the host kicked us";
    case NetClientRefusal::guest_netplay_app:
        return "netplay room: it takes piccolo only";
    case NetClientRefusal::guest_netplay_core:
        return "netplay room: our game runs another core, or another version of it";
    case NetClientRefusal::guest_netplay_build:
        return "netplay room: our game runs another build of the host's core";
    case NetClientRefusal::guest_refused:
        return "netplay room: the host refused our ask, or let it wait too long";
    case NetClientRefusal::guest_other_host:
        return "public room: another device answered for its host";
    }
    return "?";
}
