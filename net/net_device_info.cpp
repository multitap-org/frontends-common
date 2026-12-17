// net_device_info_fill (net_device_info.h): piccolo's net_device_info and
// piccoletto's device_info as one function; piccolo's way, which looks for
// the program again until it is found. net_device_default_name: piccolo's
// piccolo_default_name and piccoletto's piccoletto_default_name, one rule.

#include "net_device_info.h"

#include <cstdio>
#include <cstring>

#include <SDL3/SDL.h>

#include "build_target.h"
#include "host_name.h"
#include "net_build.h"
#include "net_trust.h"
#include "net_wire.h"

void net_device_info_fill(NetDeviceInfo* info, const char* name, NetAppKind kind, NetCaps offers, NetCaps uses,
                          const char* version, const char* cache_dir, bool* proof_tried)
{
    // Cut at a character, not in the middle of one (piccolo's snprintf could).
    size_t length = net_wire_utf8_cut(name, std::strlen(name), NET_DEVICE_NAME_MAX);
    std::memcpy(info->name, name, length);
    info->name[length] = '\0';
    info->kind = kind;
    info->offers = offers;
    info->uses = uses;
    if (*proof_tried || cache_dir == nullptr || cache_dir[0] == '\0')
    {
        return;
    }
    const char* program = net_app_kind_name(kind);
    NetBuildIdentity build;
    if (!net_build_find_program(program, &build))
    {
        return;   // (the browser: the page may still be hashing the program)
    }
    *proof_tried = true;
    build.app = program;
    build.version = version;
    build.target = build_target();   // as the release names its assets
    if (!net_build_proof_load(&build, cache_dir, false, info))
    {
        net_build_proof_fetch_later(&build, cache_dir);
    }
    SDL_Log("Network: this build is %s", info->record_size > 0 ? "signed" : "unsigned");
}

size_t net_device_name_fit(const char* name, uint32_t max_characters)
{
    uint32_t characters = 0;
    size_t i = 0;
    for (; name[i] != '\0'; i++)
    {
        // A character starts at every byte but a continuation byte (10xxxxxx).
        if ((static_cast<unsigned char>(name[i]) & 0xC0u) != 0x80u)
        {
            if (characters == max_characters)
            {
                break;
            }
            characters++;
        }
    }
    return i;
}

void net_device_name_cut_typed(char* name)
{
    name[net_device_name_fit(name, NET_DEVICE_NAME_TYPED_MAX)] = '\0';
}

void net_device_default_name(const char* host_name, NetAppKind kind, char* out, size_t capacity)
{
    if (capacity == 0)
    {
        return;
    }
    out[0] = '\0';
    char suffix[32];
    std::snprintf(suffix, sizeof(suffix), " (%s)", net_app_kind_name(kind));
    size_t suffix_length = std::strlen(suffix);   // (ASCII: as many characters as bytes)
    size_t host = 0;
    while (host_name[host] != '\0' && host_name[host] != '.')
    {
        host++;   // (the first label: "kitchen.local" is KITCHEN)
    }
    if (host == 0 || capacity <= suffix_length + 1 || suffix_length >= NET_DEVICE_NAME_TYPED_MAX)
    {
        return;
    }
    size_t kept = net_wire_utf8_cut(host_name, host, capacity - 1 - suffix_length);
    // Typed names have a limit: the default keeps to it, the host name
    // shortened (a long phone model) and the suffix kept.
    uint32_t room = NET_DEVICE_NAME_TYPED_MAX - static_cast<uint32_t>(suffix_length);
    uint32_t characters = 0;
    size_t fits = 0;
    for (; fits < kept; fits++)
    {
        if ((static_cast<unsigned char>(host_name[fits]) & 0xC0u) != 0x80u)
        {
            if (characters == room)
            {
                break;
            }
            characters++;
        }
    }
    kept = fits;
    while (kept > 0 && host_name[kept - 1] == ' ')
    {
        kept--;   // "GALAXY S24 " cut before a word: no space before the suffix's own
    }
    if (kept == 0)
    {
        return;
    }
    for (size_t i = 0; i < kept; i++)
    {
        char c = host_name[i];
        out[i] = (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
    }
    std::memcpy(out + kept, suffix, suffix_length + 1);
}

bool net_device_default_name_here(NetAppKind kind, char* out, size_t capacity)
{
    if (capacity > 0)
    {
        out[0] = '\0';
    }
    char host_name[256];   // a host name is at most 255 bytes (POSIX), more than any device name keeps
    if (!platform_host_name(host_name, sizeof(host_name)))
    {
        return false;
    }
    net_device_default_name(host_name, kind, out, capacity);
    return capacity > 0 && out[0] != '\0';
}
