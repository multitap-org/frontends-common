// shader_library_load_default (shader_library.h): the folders every frontend
// looks in. Built with or without Vulkan (vk_none.cpp's shader_library_load
// then says there's no library).

#include "shader_library.h"

#include <SDL3/SDL.h>

bool shader_library_load_default(ShaderLibrary* library, const char* paths_root)
{
    std::vector<std::string> folders;
    const char* program_folder = SDL_GetBasePath();   // ends with a separator; SDL owns it
    if (program_folder != nullptr)
    {
        folders.push_back(program_folder);
    }
    if (paths_root != nullptr && paths_root[0] != '\0')
    {
        folders.push_back(paths_root);
    }
    return shader_library_load(library, &folders);
}
