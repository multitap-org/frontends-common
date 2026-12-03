#pragma once

// librashader's runtime, loaded at run time (shader_library.cpp): what
// vk_shader_chain.h runs presets with.
//
// The library: librashader.so / .dll / .dylib, looked for in the folders the
// frontend gives (e.g. next to the program, the program's data folder), then
// by the system's own search. Only the functions used here are looked up.

#include <string>
#include <vector>

#include "librashader.h"   // LIBRA_RUNTIME_VULKAN is set by CMake

#include "dynamic_library.h"

// librashader's API version this code is written for (librashader.h:
// LIBRASHADER_CURRENT_VERSION when it was added). The library must have this
// ABI (LIBRASHADER_CURRENT_ABI) and at least this API version.
constexpr LIBRASHADER_API_VERSION SHADER_LIBRARY_API_VERSION = 5;
constexpr LIBRASHADER_ABI_VERSION SHADER_LIBRARY_ABI_VERSION = 2;

struct ShaderLibrary
{
    DynamicLibrary library = {};
    bool           loaded  = false;
    std::string    path;            // the file that was loaded
    LIBRASHADER_API_VERSION api_version = 0;

    PFN_libra_error_write       error_write       = nullptr;
    PFN_libra_error_free_string error_free_string = nullptr;
    PFN_libra_error_free        error_free        = nullptr;
    PFN_libra_preset_create     preset_create     = nullptr;
    PFN_libra_preset_free       preset_free       = nullptr;
    // A preset's parameters (nullptr: an older library, no list).
    PFN_libra_preset_get_runtime_params  preset_get_runtime_params  = nullptr;
    PFN_libra_preset_free_runtime_params preset_free_runtime_params = nullptr;
    PFN_libra_vk_filter_chain_create    vk_filter_chain_create    = nullptr;
    PFN_libra_vk_filter_chain_frame     vk_filter_chain_frame     = nullptr;
    PFN_libra_vk_filter_chain_set_param vk_filter_chain_set_param = nullptr;
    PFN_libra_vk_filter_chain_free      vk_filter_chain_free      = nullptr;
};

// Tries <folder>/<file name> for each folder, then the bare file name. False
// (logged once, as info: running without it is normal) if none loads or the
// version doesn't fit.
bool shader_library_load(ShaderLibrary* library, const std::vector<std::string>& folders);
void shader_library_unload(ShaderLibrary* library);

// shader_library_load with the folders every frontend uses: next to the
// program (SDL_GetBasePath), then `paths_root` (the frontend's own folder,
// app_paths' root; nullptr or "" skips it), then the system's search (on
// Android the APK's native libraries, where dlopen looks for a bare name).
// shader_library_default.cpp.
bool shader_library_load_default(ShaderLibrary* library, const char* paths_root);
