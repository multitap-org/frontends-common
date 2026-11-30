// The APK's assets copied out to a folder (app_assets.h): the build's stamp,
// for every platform. Unpacking is app_assets_android.cpp on Android and
// app_assets_none.cpp elsewhere; CMake picks one.

#include "app_assets.h"

#include <SDL3/SDL.h>

const char* app_assets_apk_stamp()
{
    const char* stamp = SDL_getenv("MULTITAP_APK_STAMP");
    return stamp != nullptr ? stamp : "";
}
