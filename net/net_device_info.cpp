// net_device_info_fill (net_device_info.h): piccolo's net_device_info and
// piccoletto's device_info as one function; piccolo's way, which looks for
// the program again until it is found.

#include "net_device_info.h"

#include <cstring>

#include <SDL3/SDL.h>

#include "build_target.h"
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
