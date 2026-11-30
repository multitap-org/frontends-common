// Where the program is, on Linux, Windows and macOS: the executable
// (net_build.h). Android is net_build_program_android.cpp, the browser's
// net_build_program_web.cpp; CMake picks one.

#include "net_build.h"

#include <SDL3/SDL.h>

bool net_build_find_program(const char* program, NetBuildIdentity* build)
{
    const char* base = SDL_GetBasePath();
    build->exe_sha256.clear();
    build->exe_path = std::string(base != nullptr ? base : "") + program;
#if defined(_WIN32)
    build->exe_path += ".exe";
#endif
    return true;
}
