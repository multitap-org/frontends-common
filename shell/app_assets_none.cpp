// app_assets_unpack and app_assets_shipped_folder off Android: there is
// nothing to copy, the shipped files are next to the program (app_assets.h).
// Android's is app_assets_android.cpp; CMake picks one.

#include "app_assets.h"

#include <SDL3/SDL.h>

bool app_assets_unpack(const char* const* folders, uint32_t count, const char* destination, const char* stamp)
{
    (void)folders;
    (void)count;
    (void)destination;
    (void)stamp;
    return true;
}

std::string app_assets_shipped_folder(const char* const* folders, uint32_t count)
{
    return app_assets_shipped_folder_counted(folders, count, nullptr);
}

std::string app_assets_shipped_folder_counted(const char* const* folders, uint32_t count, AppAssetsProgress* progress)
{
    (void)progress;
    (void)folders;
    (void)count;
    const char* program_folder = SDL_GetBasePath();   // ends with a separator; SDL owns it
    return program_folder != nullptr ? program_folder : "";
}
