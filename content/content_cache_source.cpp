// Games copied from another device into the content cache (content_cache_source.h).

#include "content_cache_source.h"

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <SDL3/SDL.h>

#include "content_cache.h"
#include "host_fs.h"
#include "settings_file.h"

static const char* SOURCE_NAME = "source.cfg";
static const char* SOURCE_HEADER = "A game copied from another device. Deleting this folder only frees its space.";
constexpr size_t   SOURCE_FILES_MAX = 4096;   // a source.cfg that says more isn't ours

std::string content_cache_source_path(const char* cache_directory, const char* origin, uint64_t size, uint64_t mtime)
{
    uint64_t key = content_cache_key_start();
    key = content_cache_key_text(key, origin);
    key = content_cache_key_number(key, size);
    key = content_cache_key_number(key, mtime);
    return content_cache_key_folder(cache_directory, key);
}

std::string content_cache_source_file(const ContentCacheSource* source, size_t index)
{
    return source->path + "/" + source->folder + "/" + source->files[index].name;
}

static std::string number_text(uint64_t value)
{
    char text[32] = {};
    std::snprintf(text, sizeof(text), "%" PRIu64, value);
    return text;
}

static std::string file_section(size_t index)
{
    return "file:" + number_text(index);
}

static std::string looked_key(size_t index)
{
    return "saves_looked_" + number_text(index + 1);
}

bool content_cache_source_save(const ContentCacheSource* source)
{
    SettingsFile file = {};
    std::string device_name = settings_file_flat_text(source->device_name.c_str());
    bool written = settings_file_set(&file, "", "origin", source->origin.c_str()) &&
                   settings_file_set(&file, "", "device", device_name.c_str()) &&
                   settings_file_set(&file, "", "folder", source->folder.c_str()) &&
                   settings_file_set(&file, "", "files", number_text(source->files.size()).c_str()) &&
                   settings_file_set(&file, "", "complete", source->complete ? "true" : "false");
    for (size_t i = 0; i < source->files.size() && written; i++)
    {
        const ContentCacheFile* entry = &source->files[i];
        std::string section = file_section(i);
        written = settings_file_set(&file, section.c_str(), "name", entry->name.c_str()) &&
                  settings_file_set(&file, section.c_str(), "size", number_text(entry->size).c_str()) &&
                  settings_file_set(&file, section.c_str(), "date", number_text(entry->mtime).c_str()) &&
                  settings_file_set(&file, section.c_str(), "hash", entry->hash.c_str()) &&
                  settings_file_set(&file, section.c_str(), "here", entry->here ? "true" : "false");
    }
    for (size_t i = 0; i < source->saves_looked.size() && written; i++)
    {
        written = settings_file_set(&file, "", looked_key(i).c_str(), settings_file_flat_text(source->saves_looked[i].c_str()).c_str());
    }
    std::string path = source->path + "/" + SOURCE_NAME;
    return written && settings_file_save(&file, path.c_str(), SOURCE_HEADER);
}

static std::string text_of(const SettingsFile* file, const char* section, const char* key)
{
    const char* value = settings_file_get(file, section, key);
    return value != nullptr ? value : "";
}

static uint64_t number_of(const SettingsFile* file, const char* section, const char* key)
{
    const char* value = settings_file_get(file, section, key);
    return value != nullptr ? std::strtoull(value, nullptr, 10) : 0;
}

bool content_cache_source_load(const char* path, ContentCacheSource* source)
{
    *source = ContentCacheSource();
    std::string file_path = std::string(path) + "/" + SOURCE_NAME;
    SettingsFile file = {};
    if (!host_fs_exists(file_path.c_str()) || !settings_file_load(&file, file_path.c_str()))
    {
        return false;
    }
    source->path = path;
    source->origin = text_of(&file, "", "origin");
    source->device_name = text_of(&file, "", "device");
    source->folder = text_of(&file, "", "folder");
    source->complete = text_of(&file, "", "complete") == "true";
    uint64_t count = number_of(&file, "", "files");
    if (source->origin.empty() || source->folder.empty() || count == 0 || count > SOURCE_FILES_MAX)
    {
        return false;
    }
    for (size_t i = 0; i < count; i++)
    {
        std::string section = file_section(i);
        ContentCacheFile entry;
        entry.name = text_of(&file, section.c_str(), "name");
        entry.size = number_of(&file, section.c_str(), "size");
        entry.mtime = number_of(&file, section.c_str(), "date");
        entry.hash = text_of(&file, section.c_str(), "hash");
        entry.here = text_of(&file, section.c_str(), "here") == "true";
        if (entry.name.empty())
        {
            return false;
        }
        source->files.push_back(entry);
    }
    for (size_t i = 0; i < SOURCE_FILES_MAX && settings_file_get(&file, "", looked_key(i).c_str()) != nullptr; i++)
    {
        source->saves_looked.push_back(text_of(&file, "", looked_key(i).c_str()));
    }
    source->last_used = content_cache_last_used(path);
    return true;
}

bool content_cache_source_ready(const ContentCacheSource* source)
{
    bool ready = source->complete && !source->files.empty();
    for (size_t i = 0; i < source->files.size() && ready; i++)
    {
        uint64_t size = 0;
        uint64_t mtime = 0;
        std::string path = content_cache_source_file(source, i);
        ready = host_fs_file_info(path.c_str(), &size, &mtime) && size == source->files[i].size;
    }
    return ready;
}

// std::sort's comparator (the library forces references here).
static bool used_later(const ContentCacheSource& a, const ContentCacheSource& b)
{
    return a.last_used > b.last_used;
}

void content_cache_source_list(const char* cache_directory, const char* origin_prefix,
                               std::vector<ContentCacheSource>* sources)
{
    sources->clear();
    std::vector<std::string> folders;
    content_cache_folders(cache_directory, &folders);
    std::vector<ContentCacheSource> found;
    size_t prefix_length = std::strlen(origin_prefix);
    for (size_t i = 0; i < folders.size(); i++)
    {
        ContentCacheSource source;
        if (content_cache_source_load(folders[i].c_str(), &source) &&
            source.origin.compare(0, prefix_length, origin_prefix) == 0 && content_cache_source_ready(&source))
        {
            found.push_back(source);
        }
    }
    std::sort(found.begin(), found.end(), used_later);
    for (size_t i = 0; i < found.size(); i++)
    {
        bool listed = false;
        for (size_t other = 0; other < sources->size() && !listed; other++)
        {
            listed = (*sources)[other].origin == found[i].origin;
        }
        if (!listed)
        {
            sources->push_back(found[i]);
        }
    }
}

bool content_cache_source_find(const char* cache_directory, const char* origin, ContentCacheSource* source)
{
    std::vector<ContentCacheSource> sources;
    content_cache_source_list(cache_directory, origin, &sources);
    for (size_t i = 0; i < sources.size(); i++)
    {
        if (sources[i].origin == origin)   // not only the start of it
        {
            *source = sources[i];
            return true;
        }
    }
    return false;
}
