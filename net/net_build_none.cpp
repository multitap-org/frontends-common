// Builds without downloads (no frontend_download): no proofs, every build
// unsigned (net_build.h). Builds with them have net_build_proof.cpp instead;
// CMake picks one.

#include "net_build.h"

bool net_build_verify(void* user, const NetDeviceInfo* info)
{
    (void)user;
    (void)info;
    return false;
}

bool net_build_proof_load(const NetBuildIdentity* build, const char* cache_dir, bool fetch, NetDeviceInfo* info)
{
    (void)build;
    (void)cache_dir;
    (void)fetch;
    info->record_size = 0;
    info->signature_size = 0;
    return false;
}

void net_build_proof_fetch_later(const NetBuildIdentity* build, const char* cache_dir)
{
    (void)build;
    (void)cache_dir;
}
