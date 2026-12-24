// What the shader chains of both APIs share (shader_chain_common.h).

#include "shader_chain_common.h"

#include "host_fs.h"

void shader_path_beside(const char* preset, const char* path, std::string* out)
{
    out->clear();
    bool absolute = path[0] == '/' || (path[0] != '\0' && path[1] == ':');
    if (!absolute)
    {
        std::string folder = preset;
        size_t slash = folder.find_last_of("/\\");
        if (slash != std::string::npos)
        {
            out->assign(folder, 0, slash + 1);
        }
    }
    *out += path;
}

bool shader_read_text(const char* path, std::string* text)
{
    uint8_t* data = nullptr;
    size_t size = 0;
    if (!host_fs_read_file(path, &data, &size))
    {
        return false;   // logged by host_fs
    }
    text->assign(static_cast<const char*>(static_cast<const void*>(data)), size);
    delete[] data;
    return true;
}
