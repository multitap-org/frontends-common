// app_assets_unpack off Android: there is nothing to copy (app_assets.h).
// Android's is app_assets_android.cpp; CMake picks one.

#include "app_assets.h"

bool app_assets_unpack(const char* const* folders, uint32_t count, const char* destination, const char* stamp)
{
    (void)folders;
    (void)count;
    (void)destination;
    (void)stamp;
    return true;
}
