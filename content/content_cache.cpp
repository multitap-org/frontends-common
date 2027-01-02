// The cache of files extracted from archives and of games copied from another device (content_cache.h).

#include "content_cache.h"

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <vector>

#include <SDL3/SDL.h>

#include "archive.h"
#include "host_fs.h"
#include "host_hash.h"

static const char* LAST_USED_NAME = "last_used";
constexpr size_t   KEY_LENGTH = 16;   // hex digits of a 64-bit hash

// The folders' names on disk come from this (host_hash.h): it can't change. Every field
// is followed by a separator so ("ab", "c") and ("a", "bc") hash differently.
static uint64_t hash_bytes(uint64_t hash, const void* data, size_t size)
{
    const uint8_t* bytes = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < size; i++)
    {
        hash = host_hash_mix(hash, bytes[i]);
    }
    return hash;
}

uint64_t content_cache_key_start()
{
    return HOST_HASH_START;
}

uint64_t content_cache_key_text(uint64_t key, const char* text)
{
    return hash_bytes(key, text, std::strlen(text) + 1);   // with its terminating zero
}

uint64_t content_cache_key_number(uint64_t key, uint64_t value)
{
    uint8_t bytes[8] = {};
    for (size_t i = 0; i < 8; i++)
    {
        bytes[i] = static_cast<uint8_t>(value >> (i * 8));   // fixed byte order on every platform
    }
    return hash_bytes(key, bytes, sizeof(bytes));
}

std::string content_cache_key_folder(const char* cache_directory, uint64_t key)
{
    char key_text[KEY_LENGTH + 1] = {};
    std::snprintf(key_text, sizeof(key_text), "%016" PRIx64, key);
    return std::string(cache_directory) + "/" + key_text;
}

int64_t content_cache_last_used(const char* folder)
{
    std::string path = std::string(folder) + "/" + LAST_USED_NAME;
    uint8_t* data = nullptr;
    size_t size = 0;
    if (!host_fs_exists(path.c_str()) || !host_fs_read_file(path.c_str(), &data, &size))
    {
        return 0;
    }
    std::string text(static_cast<const char*>(static_cast<const void*>(data)), size);
    delete[] data;
    return static_cast<int64_t>(SDL_strtoll(text.c_str(), nullptr, 10));
}

// Writes the current time into <folder>/last_used.
void content_cache_mark_used(const char* folder)
{
    SDL_Time now = 0;
    SDL_GetCurrentTime(&now);
    char text[32] = {};
    int length = std::snprintf(text, sizeof(text), "%" PRId64 "\n", static_cast<int64_t>(now));
    std::string path = std::string(folder) + "/" + LAST_USED_NAME;
    host_fs_write_file(path.c_str(), text, length > 0 ? static_cast<size_t>(length) : 0);
}

bool content_cache_extract(const char* cache_directory, const char* archive_path, const char* name,
                           std::string* out_path)
{
    SDL_PathInfo archive_info = {};
    if (!SDL_GetPathInfo(archive_path, &archive_info) || archive_info.type != SDL_PATHTYPE_FILE)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Content cache: no archive at %s", archive_path);
        return false;
    }
    std::vector<ArchiveEntry> entries;
    if (!archive_list(archive_path, &entries))
    {
        return false;
    }
    const ArchiveEntry* entry = nullptr;
    for (size_t i = 0; i < entries.size() && entry == nullptr; i++)
    {
        if (!entries[i].is_directory && entries[i].name == name)
        {
            entry = &entries[i];
        }
    }
    if (entry == nullptr)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Content cache: %s has no file \"%s\"", archive_path, name);
        return false;
    }

    uint64_t key = content_cache_key_start();
    key = content_cache_key_text(key, archive_path);
    key = content_cache_key_number(key, archive_info.size);
    key = content_cache_key_number(key, static_cast<uint64_t>(archive_info.modify_time));
    key = content_cache_key_text(key, name);
    key = content_cache_key_number(key, entry->size);
    key = content_cache_key_number(key, entry->crc32);

    const char* slash = std::strrchr(name, '/');
    const char* file_name = slash != nullptr ? slash + 1 : name;
    std::string folder = content_cache_key_folder(cache_directory, key);
    std::string path = folder + "/" + file_name;

    // Already there: the key covers the archive's contents, so a file of the
    // right size is the right file (extraction renames into place only when
    // complete and CRC-checked).
    SDL_PathInfo cached = {};
    if (SDL_GetPathInfo(path.c_str(), &cached) && cached.type == SDL_PATHTYPE_FILE && cached.size == entry->size)
    {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Content cache: %s#%s already extracted", archive_path, name);
    }
    else
    {
        if (!host_fs_make_directories(folder.c_str()))
        {
            return false;
        }
        uint64_t start = SDL_GetTicksNS();
        if (!archive_extract(archive_path, name, path.c_str()))
        {
            return false;
        }
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Content cache: extracted %s#%s (%" PRIu64 " KiB, %" PRIu64 " ms)",
                    archive_path, name, entry->size / 1024, (SDL_GetTicksNS() - start) / 1000000);
    }
    content_cache_mark_used(folder.c_str());
    *out_path = path;
    return true;
}

// --- Trimming -------------------------------------------------------------------

struct CacheFolder
{
    std::string path;
    uint64_t    bytes = 0;
    int64_t     last_used = 0;   // SDL_Time; 0 = unknown (oldest)
};

static bool is_key_name(const char* name)
{
    if (std::strlen(name) != KEY_LENGTH)
    {
        return false;
    }
    for (size_t i = 0; i < KEY_LENGTH; i++)
    {
        char c = name[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
        {
            return false;
        }
    }
    return true;
}

// std::sort's comparator (the library forces references here).
static bool used_earlier(const CacheFolder& a, const CacheFolder& b)
{
    return a.last_used < b.last_used;
}

void content_cache_folders(const char* cache_directory, std::vector<std::string>* folders)
{
    folders->clear();
    int count = 0;
    char** names = SDL_GlobDirectory(cache_directory, "*", 0, &count);   // nullptr: no cache yet
    for (int i = 0; names != nullptr && i < count; i++)
    {
        if (is_key_name(names[i]))
        {
            folders->push_back(std::string(cache_directory) + "/" + names[i]);
        }
    }
    SDL_free(names);
}

// Everything inside a copy's folder, its folders too (a game of several files
// has its own), as paths inside it.
static void folder_contents(const CacheFolder* folder, std::vector<std::string>* contents)
{
    int count = 0;
    char** names = SDL_GlobDirectory(folder->path.c_str(), nullptr, 0, &count);   // no pattern: all of it, at any depth
    for (int i = 0; names != nullptr && i < count; i++)
    {
        contents->push_back(names[i]);
    }
    SDL_free(names);
}

static void read_folder(CacheFolder* folder)
{
    std::vector<std::string> contents;
    folder_contents(folder, &contents);
    for (size_t i = 0; i < contents.size(); i++)
    {
        std::string path = folder->path + "/" + contents[i];
        SDL_PathInfo info = {};
        if (SDL_GetPathInfo(path.c_str(), &info) && info.type == SDL_PATHTYPE_FILE)
        {
            folder->bytes += info.size;
        }
    }
    folder->last_used = content_cache_last_used(folder->path.c_str());
}

// True when it's gone.
static bool remove_folder(const CacheFolder* folder)
{
    std::vector<std::string> contents;
    folder_contents(folder, &contents);
    std::sort(contents.begin(), contents.end());
    for (size_t i = contents.size(); i > 0; i--)   // from the last name: "gba/Game.gba" before "gba"
    {
        std::string path = folder->path + "/" + contents[i - 1];
        SDL_RemovePath(path.c_str());
    }
    if (!SDL_RemovePath(folder->path.c_str()))
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Content cache: can't remove %s: %s", folder->path.c_str(),
                    SDL_GetError());
        return false;
    }
    return true;
}

// Is one of `keep` this copy's folder, or a file inside it?
static bool is_kept(const std::string* folder, const std::vector<std::string>* keep)
{
    std::string prefix = *folder + "/";
    bool kept = false;
    for (size_t i = 0; keep != nullptr && i < keep->size() && !kept; i++)
    {
        const std::string* path = &(*keep)[i];
        kept = *path == *folder || path->compare(0, prefix.size(), prefix) == 0;
    }
    return kept;
}

static uint64_t read_folders(const char* cache_directory, std::vector<CacheFolder>* folders)
{
    std::vector<std::string> paths;
    content_cache_folders(cache_directory, &paths);
    uint64_t total = 0;
    for (size_t i = 0; i < paths.size(); i++)
    {
        CacheFolder folder = {};
        folder.path = paths[i];
        read_folder(&folder);
        total += folder.bytes;
        folders->push_back(folder);
    }
    return total;
}

uint64_t content_cache_size(const char* cache_directory)
{
    std::vector<CacheFolder> folders;
    return read_folders(cache_directory, &folders);
}

void content_cache_keep_game(std::vector<std::string>* keep, const char* content_path, const char* loaded_path)
{
    std::string archive;
    std::string inside;
    keep->push_back(loaded_path);
    keep->push_back(archive_split_path(content_path, &archive, &inside) ? archive : std::string(content_path));
}

uint64_t content_cache_trim(const char* cache_directory, uint64_t max_bytes, const std::vector<std::string>* keep)
{
    std::vector<CacheFolder> folders;
    uint64_t total = read_folders(cache_directory, &folders);
    std::sort(folders.begin(), folders.end(), used_earlier);
    for (size_t i = 0; i < folders.size() && total > max_bytes; i++)
    {
        if (is_kept(&folders[i].path, keep))
        {
            continue;
        }
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Content cache: removing %s (%" PRIu64 " KiB, least recently used)",
                    folders[i].path.c_str(), folders[i].bytes / 1024);
        if (remove_folder(&folders[i]))
        {
            total -= folders[i].bytes;
        }
    }
    return total;
}
