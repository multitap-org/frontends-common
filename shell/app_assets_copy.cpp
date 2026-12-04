// app_assets_copy_out (app_assets.h): the copying itself, through SDL, for
// every platform (Android's app_assets_unpack; tests/app_assets_test.cpp
// copies from a folder the way Android copies from the APK).

#include "app_assets.h"

#include <cstring>
#include <string>
#include <vector>

#include <SDL3/SDL.h>

#include "host_fs.h"

// Every file under the asset folders, as "folder/name" (SDL knows the APK's
// whole tree, so the glob lists subfolders' files too). Listed before any
// copying, so the count is known first.
static void list_asset_files(const char* const* folders, uint32_t count, std::vector<std::string>* files)
{
    for (uint32_t f = 0; f < count; f++)
    {
        int found = 0;
        char** names = SDL_GlobDirectory(folders[f], nullptr, 0, &found);
        if (names == nullptr)
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Assets: no %s in the APK (%s)", folders[f], SDL_GetError());
            continue;   // (an APK without that folder: nothing to copy)
        }
        for (int i = 0; i < found; i++)
        {
            std::string from = std::string(folders[f]) + "/" + names[i];
            SDL_PathInfo info = {};
            if (SDL_GetPathInfo(from.c_str(), &info) && info.type == SDL_PATHTYPE_FILE)
            {
                files->push_back(from);   // folders are made as their files are written
            }
        }
        SDL_free(names);
    }
}

// One asset file ("folder/name") to destination/folder/name.
static bool copy_asset_file(const std::string* from, const std::string* destination)
{
    std::string to = *destination + *from;
    size_t slash = to.rfind('/');
    size_t size = 0;
    void* data = SDL_LoadFile(from->c_str(), &size);
    bool ok = data != nullptr && (slash == std::string::npos || host_fs_make_directories(to.substr(0, slash).c_str())) &&
              host_fs_write_file(to.c_str(), data, size);
    if (!ok)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Assets: can't copy %s to %s", from->c_str(), to.c_str());
    }
    SDL_free(data);
    return ok;
}

// `path` and everything in it, gone. A link is removed, never followed.
static bool remove_tree(const std::string* path)
{
    bool ok = true;
    if (!host_fs_is_symlink(path->c_str()) && host_fs_is_directory(path->c_str()))
    {
        std::vector<HostFsEntry> entries;
        ok = host_fs_list_entries(path->c_str(), &entries);
        for (size_t i = 0; i < entries.size(); i++)
        {
            std::string inside = *path + "/" + entries[i].name;
            ok = remove_tree(&inside) && ok;
        }
    }
    if (!SDL_RemovePath(path->c_str()))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Assets: can't remove %s (%s)", path->c_str(), SDL_GetError());
        ok = false;
    }
    return ok;
}

void app_assets_remove_copy(const char* const* folders, uint32_t count, const char* destination)
{
    std::string root = destination;
    std::string stamp = root + "stamp";
    if (host_fs_exists(stamp.c_str()))
    {
        remove_tree(&stamp);   // first: a copy half removed doesn't count as one
    }
    for (uint32_t i = 0; i < count; i++)
    {
        std::string folder = root + folders[i];
        if (host_fs_exists(folder.c_str()) || host_fs_is_symlink(folder.c_str()))
        {
            remove_tree(&folder);
        }
    }
}

// The copy there is of this APK, whole: its stamp, and no folder gone (the
// user can reach it).
static bool copy_is_current(const char* const* folders, uint32_t count, const std::string* root, const char* stamp)
{
    std::string stamp_path = *root + "stamp";
    uint8_t* data = nullptr;
    size_t size = 0;
    if (stamp == nullptr || stamp[0] == '\0' || !host_fs_exists(stamp_path.c_str()) ||
        !host_fs_read_file(stamp_path.c_str(), &data, &size))
    {
        return false;
    }
    bool same = size == std::strlen(stamp) && std::memcmp(data, stamp, size) == 0;
    delete[] data;
    for (uint32_t i = 0; i < count && same; i++)
    {
        same = host_fs_is_directory((*root + folders[i]).c_str());
    }
    return same;
}

bool app_assets_copy_out(const char* const* folders, uint32_t count, const char* destination, const char* stamp)
{
    return app_assets_copy_out_counted(folders, count, destination, stamp, nullptr);
}

bool app_assets_copy_out_counted(const char* const* folders, uint32_t count, const char* destination, const char* stamp,
                                 AppAssetsProgress* progress)
{
    std::string root = destination;
    if (copy_is_current(folders, count, &root, stamp))
    {
        return true;
    }
    app_assets_remove_copy(folders, count, destination);   // nothing an older APK shipped stays behind
    std::vector<std::string> files;
    list_asset_files(folders, count, &files);
    if (progress != nullptr)
    {
        SDL_SetAtomicInt(&progress->total, static_cast<int>(files.size()));
    }
    bool ok = true;
    uint32_t copied = 0;
    for (size_t i = 0; i < files.size(); i++)
    {
        if (copy_asset_file(&files[i], &root))
        {
            copied++;
        }
        else
        {
            ok = false;
        }
        if (progress != nullptr)
        {
            SDL_AddAtomicInt(&progress->done, 1);
        }
    }
    std::string stamp_path = root + "stamp";
    if (ok && stamp != nullptr && stamp[0] != '\0' && !host_fs_write_file(stamp_path.c_str(), stamp, std::strlen(stamp)))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Assets: can't write %s", stamp_path.c_str());
    }
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Assets: %u files copied to %s", copied, root.c_str());
    return ok;
}
