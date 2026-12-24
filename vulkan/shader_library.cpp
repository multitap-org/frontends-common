// Finding, opening and checking librashader (shader_library.h).

#include "shader_library.h"

#include <SDL3/SDL_log.h>

#include "host_fs.h"

// librashader.so / librashader.dll / librashader.dylib: set by CMake from the
// platform's shared library suffix.
constexpr const char* SHADER_LIBRARY_FILE = MULTITAP_LIBRASHADER_FILE;

static GenericFunction find_function(const ShaderLibrary* library, const char* name, bool* all_found)
{
    GenericFunction function = dynamic_library_symbol(&library->library, name);
    if (function == nullptr)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_GPU, "librashader: %s is missing", name);
        *all_found = false;
    }
    return function;
}

static bool open_and_check(ShaderLibrary* library, const char* path)
{
    if (!dynamic_library_open(&library->library, path))
    {
        return false;
    }
    bool all_found = true;
    PFN_libra_instance_abi_version abi_version = reinterpret_cast<PFN_libra_instance_abi_version>(
        find_function(library, "libra_instance_abi_version", &all_found));
    PFN_libra_instance_api_version api_version = reinterpret_cast<PFN_libra_instance_api_version>(
        find_function(library, "libra_instance_api_version", &all_found));
    if (!all_found)
    {
        dynamic_library_close(&library->library);
        return false;
    }
    // The ABI is the layout of the structs we pass; the API version only
    // grows (new fields are read only when we pass a higher version), so a
    // newer one is fine.
    LIBRASHADER_ABI_VERSION abi = abi_version();
    LIBRASHADER_API_VERSION api = api_version();
    if (abi != SHADER_LIBRARY_ABI_VERSION || api < SHADER_LIBRARY_API_VERSION)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_GPU, "librashader at %s: ABI %u API %u, needs ABI %u API %u or newer", path,
                    static_cast<unsigned>(abi), static_cast<unsigned>(api),
                    static_cast<unsigned>(SHADER_LIBRARY_ABI_VERSION), static_cast<unsigned>(SHADER_LIBRARY_API_VERSION));
        dynamic_library_close(&library->library);
        return false;
    }

    library->error_write = reinterpret_cast<PFN_libra_error_write>(find_function(library, "libra_error_write", &all_found));
    library->error_free_string =
        reinterpret_cast<PFN_libra_error_free_string>(find_function(library, "libra_error_free_string", &all_found));
    library->error_free = reinterpret_cast<PFN_libra_error_free>(find_function(library, "libra_error_free", &all_found));
    library->preset_create =
        reinterpret_cast<PFN_libra_preset_create>(find_function(library, "libra_preset_create", &all_found));
    library->preset_free = reinterpret_cast<PFN_libra_preset_free>(find_function(library, "libra_preset_free", &all_found));
    library->vk_filter_chain_create = reinterpret_cast<PFN_libra_vk_filter_chain_create>(
        find_function(library, "libra_vk_filter_chain_create", &all_found));
    library->vk_filter_chain_frame = reinterpret_cast<PFN_libra_vk_filter_chain_frame>(
        find_function(library, "libra_vk_filter_chain_frame", &all_found));
    library->vk_filter_chain_set_param = reinterpret_cast<PFN_libra_vk_filter_chain_set_param>(
        find_function(library, "libra_vk_filter_chain_set_param", &all_found));
    library->vk_filter_chain_free = reinterpret_cast<PFN_libra_vk_filter_chain_free>(
        find_function(library, "libra_vk_filter_chain_free", &all_found));
    bool listed = true;
    library->preset_get_runtime_params = reinterpret_cast<PFN_libra_preset_get_runtime_params>(
        find_function(library, "libra_preset_get_runtime_params", &listed));
    library->preset_free_runtime_params = reinterpret_cast<PFN_libra_preset_free_runtime_params>(
        find_function(library, "libra_preset_free_runtime_params", &listed));
    if (!all_found)
    {
        // A build without the Vulkan runtime, most likely.
        SDL_LogWarn(SDL_LOG_CATEGORY_GPU, "librashader at %s lacks functions this program needs", path);
        dynamic_library_close(&library->library);
        return false;
    }
    library->api_version = api;
    return true;
}

bool shader_library_load(ShaderLibrary* library, const std::vector<std::string>* folders)
{
    shader_library_unload(library);
    std::vector<std::string> candidates;
    for (size_t i = 0; i < folders->size(); i++)
    {
        if ((*folders)[i].empty())
        {
            continue;
        }
        std::string folder = (*folders)[i];
        if (folder.back() != '/' && folder.back() != '\\')
        {
            folder += "/";
        }
        // Only files that are there: a missing one would log a dlopen error.
        std::string candidate = folder + SHADER_LIBRARY_FILE;
        if (host_fs_exists(candidate.c_str()))
        {
            candidates.push_back(candidate);
        }
    }
    candidates.push_back(SHADER_LIBRARY_FILE);   // the system's search (LD_LIBRARY_PATH, /usr/lib, PATH...)

    for (size_t i = 0; i < candidates.size(); i++)
    {
        if (open_and_check(library, candidates[i].c_str()))
        {
            library->loaded = true;
            library->path = candidates[i];
            SDL_LogInfo(SDL_LOG_CATEGORY_GPU, "librashader: %s (API %u)", library->path.c_str(),
                        static_cast<unsigned>(library->api_version));
            return true;
        }
    }
    SDL_LogInfo(SDL_LOG_CATEGORY_GPU, "librashader not found: shader presets are off");
    return false;
}

void shader_library_unload(ShaderLibrary* library)
{
    dynamic_library_close(&library->library);
    *library = ShaderLibrary{};
}
