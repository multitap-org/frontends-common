// app_assets_copy_out (app_assets.h): the copying itself, through SDL, for
// every platform (Android's app_assets_unpack; tests/app_assets_test.cpp
// copies from a folder the way Android copies from the APK).
//
// With a manifest in the APK (APP_ASSETS_MANIFEST) only what changed is
// written: on the SHIELD Portable a whole copy took 10 s for 155 files, 2.7 s
// of it SDL parsing the APK to list them and the rest creating files on
// Android/media's FUSE (piccolo-review, 2026-12-04). Without one (an older
// APK, piccoletto's), the whole copy as before.

#include "app_assets.h"

#include <algorithm>
#include <cstdlib>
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
    std::string manifest = root + APP_ASSETS_MANIFEST;
    if (host_fs_exists(manifest.c_str()))
    {
        remove_tree(&manifest);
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

// --- The manifest -------------------------------------------------------------

// One file of a manifest: "<sha256> <size> <path>" per line.
struct ManifestEntry
{
    std::string path;   // "folder/name", as in the APK
    uint64_t    size = 0;
    std::string hash;
};

static bool in_folders(const std::string* path, const char* const* folders, uint32_t count)
{
    for (uint32_t i = 0; i < count; i++)
    {
        size_t length = std::strlen(folders[i]);
        if (path->size() > length && path->compare(0, length, folders[i]) == 0 && (*path)[length] == '/')
        {
            return true;
        }
    }
    return false;
}

static bool entry_before(const ManifestEntry& a, const ManifestEntry& b)
{
    return a.path < b.path;
}

// The manifest's lines under `folders`, sorted by path. A line that doesn't
// read is skipped (logged): its file is then neither kept nor removed by it.
static void parse_manifest(const char* text, size_t length, const char* const* folders, uint32_t count,
                           std::vector<ManifestEntry>* entries)
{
    size_t at = 0;
    while (at < length)
    {
        size_t end = at;
        while (end < length && text[end] != '\n')
        {
            end++;
        }
        std::string line(text + at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        if (line.empty())
        {
            continue;
        }
        size_t first = line.find(' ');
        size_t second = first == std::string::npos ? std::string::npos : line.find(' ', first + 1);
        if (second == std::string::npos || second + 1 >= line.size())
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Assets: a manifest line doesn't read: %s", line.c_str());
            continue;
        }
        ManifestEntry entry;
        entry.hash = line.substr(0, first);
        entry.size = std::strtoull(line.c_str() + first + 1, nullptr, 10);
        entry.path = line.substr(second + 1);
        if (in_folders(&entry.path, folders, count))
        {
            entries->push_back(entry);
        }
    }
    std::sort(entries->begin(), entries->end(), entry_before);
}

// The entry for `path` in sorted `entries`, or nullptr.
static const ManifestEntry* find_entry(const std::vector<ManifestEntry>* entries, const std::string* path)
{
    size_t low = 0;
    size_t high = entries->size();
    while (low < high)
    {
        size_t middle = low + (high - low) / 2;
        int order = (*entries)[middle].path.compare(*path);
        if (order == 0)
        {
            return &(*entries)[middle];
        }
        if (order < 0)
        {
            low = middle + 1;
        }
        else
        {
            high = middle;
        }
    }
    return nullptr;
}

// Every file under destination/folder, as "folder/name" (subfolders' too).
static void list_copied_files(const std::string* root, const std::string* relative, std::vector<std::string>* files)
{
    std::string folder = *root + *relative;
    if (host_fs_is_symlink(folder.c_str()) || !host_fs_is_directory(folder.c_str()))
    {
        return;
    }
    std::vector<HostFsEntry> entries;
    host_fs_list_entries(folder.c_str(), &entries);
    for (size_t i = 0; i < entries.size(); i++)
    {
        std::string inside = *relative + "/" + entries[i].name;
        if (entries[i].is_directory && !entries[i].is_symlink)
        {
            list_copied_files(root, &inside, files);
        }
        else
        {
            files->push_back(inside);
        }
    }
}

// What a new APK's copy has to do (no SDL, no copying: tested on its own).
// `saved`: the manifest the last whole copy left (have_saved false: none, so
// everything is written once). A file is kept when the saved manifest has it
// with the same size and hash and the file there still has that size (the
// user can reach the folder). Removed: what the saved manifest has and the
// new one doesn't; without a saved manifest, whatever is in the folders and
// not in the new one.
static void plan_copy(const std::vector<ManifestEntry>* shipped, const std::vector<ManifestEntry>* saved, bool have_saved,
                      const std::string* root, const char* const* folders, uint32_t count,
                      std::vector<std::string>* to_write, std::vector<std::string>* to_remove)
{
    for (size_t i = 0; i < shipped->size(); i++)
    {
        const ManifestEntry* now = &(*shipped)[i];
        const ManifestEntry* before = have_saved ? find_entry(saved, &now->path) : nullptr;
        uint64_t size = 0;
        uint64_t mtime = 0;
        bool same = before != nullptr && before->size == now->size && before->hash == now->hash &&
                    host_fs_file_info((*root + now->path).c_str(), &size, &mtime) && size == now->size;
        if (!same)
        {
            to_write->push_back(now->path);
        }
    }
    if (have_saved)
    {
        for (size_t i = 0; i < saved->size(); i++)
        {
            if (find_entry(shipped, &(*saved)[i].path) == nullptr)
            {
                to_remove->push_back((*saved)[i].path);
            }
        }
        return;
    }
    std::vector<std::string> there;
    for (uint32_t i = 0; i < count; i++)
    {
        std::string folder = folders[i];
        list_copied_files(root, &folder, &there);
    }
    for (size_t i = 0; i < there.size(); i++)
    {
        if (find_entry(shipped, &there[i]) == nullptr)
        {
            to_remove->push_back(there[i]);
        }
    }
}

static void write_stamp(const std::string* root, const char* stamp)
{
    std::string stamp_path = *root + "stamp";
    if (stamp != nullptr && stamp[0] != '\0' && !host_fs_write_file(stamp_path.c_str(), stamp, std::strlen(stamp)))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Assets: can't write %s", stamp_path.c_str());
    }
}

// The copy by the APK's manifest (`manifest`, its bytes): only the files
// that differ from the last copy's, then the files no longer shipped
// removed, then the manifest saved and the stamp. Nothing is listed through
// SDL (that parses the whole APK). False if a file couldn't be written: the
// manifest saved before stays, so the next start tries again.
static bool copy_by_manifest(const char* const* folders, uint32_t count, const std::string* root, const char* stamp,
                             const char* manifest, size_t manifest_size, AppAssetsProgress* progress)
{
    std::string stamp_path = *root + "stamp";
    if (host_fs_exists(stamp_path.c_str()))
    {
        remove_tree(&stamp_path);   // first: a copy half done doesn't count as one
    }
    std::vector<ManifestEntry> shipped;
    parse_manifest(manifest, manifest_size, folders, count, &shipped);
    std::vector<ManifestEntry> saved;
    std::string saved_path = *root + APP_ASSETS_MANIFEST;
    uint8_t* saved_data = nullptr;
    size_t saved_size = 0;
    bool have_saved = host_fs_exists(saved_path.c_str()) && host_fs_read_file(saved_path.c_str(), &saved_data, &saved_size);
    if (have_saved)
    {
        parse_manifest(reinterpret_cast<const char*>(saved_data), saved_size, folders, count, &saved);
        delete[] saved_data;
    }
    std::vector<std::string> to_write;
    std::vector<std::string> to_remove;
    plan_copy(&shipped, &saved, have_saved, root, folders, count, &to_write, &to_remove);
    if (progress != nullptr)
    {
        SDL_SetAtomicInt(&progress->total, static_cast<int>(to_write.size()));
    }
    bool ok = true;
    for (size_t i = 0; i < to_write.size(); i++)
    {
        ok = copy_asset_file(&to_write[i], root) && ok;
        if (progress != nullptr)
        {
            SDL_AddAtomicInt(&progress->done, 1);
        }
    }
    for (size_t i = 0; i < to_remove.size(); i++)
    {
        std::string path = *root + to_remove[i];
        if ((host_fs_exists(path.c_str()) || host_fs_is_symlink(path.c_str())) && !remove_tree(&path))
        {
            ok = false;
        }
    }
    if (ok && !host_fs_write_file(saved_path.c_str(), manifest, manifest_size))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Assets: can't write %s", saved_path.c_str());
        ok = false;
    }
    if (ok)
    {
        write_stamp(root, stamp);
    }
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Assets: %u of %u files written, %u removed (%s), to %s",
                static_cast<unsigned>(to_write.size()), static_cast<unsigned>(shipped.size()),
                static_cast<unsigned>(to_remove.size()), have_saved ? "against the last copy's manifest" : "no manifest there: all",
                root->c_str());
    return ok;
}

// --- The copy -------------------------------------------------------------------

bool app_assets_copy_out_counted(const char* const* folders, uint32_t count, const char* destination, const char* stamp,
                                 AppAssetsProgress* progress)
{
    std::string root = destination;
    if (copy_is_current(folders, count, &root, stamp))
    {
        return true;
    }
    size_t manifest_size = 0;
    void* manifest = SDL_LoadFile(APP_ASSETS_MANIFEST, &manifest_size);
    if (manifest != nullptr)
    {
        bool done = copy_by_manifest(folders, count, &root, stamp, static_cast<const char*>(manifest), manifest_size, progress);
        SDL_free(manifest);
        return done;
    }
    // No manifest: the whole copy, listed through SDL.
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
    if (ok)
    {
        write_stamp(&root, stamp);
    }
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Assets: %u files copied to %s", copied, root.c_str());
    return ok;
}
