#pragma once

// Games copied from another device into the content cache (content_cache.h):
// where each copy came from, what it is made of and whether all of it arrived.
// The cache's limit and its trimming are content_cache.h's, for these and for
// the files out of archives alike.
//
// Layout: <cache>/<key>/<folder>/<file>, plus <cache>/<key>/source.cfg and
// last_used. The key is a hash of the game's address (the device and the path
// on it) and of its file's size and date: a file that changed there gets a new
// key and the old copy just ages out, and two devices never share one.
// <folder> is the name of the folder the game is in on the other device,
// because SCOPED SAVES and the settings' folder layer read it from the path.
//
// A copy is started only while content_cache_source_ready says so: source.cfg
// is written before the first file, and `complete` only after the last.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct ContentCacheFile
{
    std::string name;            // inside <folder>, '/' separated ("Game.cue", "disc 1/Game.bin")
    uint64_t    size = 0;        // as the other device listed it
    uint64_t    mtime = 0;
    std::string hash;            // of the whole file, hex; "" = not told
    bool        here = false;    // arrived
};

struct ContentCacheSource
{
    std::string                   origin;        // the game's address, whole
    std::string                   device_name;   // as it was called then (to show it while it's away)
    std::string                   folder;        // <folder>
    std::vector<ContentCacheFile> files;         // [0] is the one that is loaded
    bool                          complete = false;
    // Whose saves were looked for on that device, as the app names them (a core,
    // and the game in the archive): with the device away, one that isn't here
    // may have a save there nobody has seen.
    std::vector<std::string>      saves_looked;
    int64_t                       last_used = 0;   // read from last_used (SDL_Time; 0 = unknown)
    std::string                   path;            // <cache>/<key>, filled when read
};

// <cache>/<key> for a game's address and its file as listed now.
std::string content_cache_source_path(const char* cache_directory, const char* origin, uint64_t size, uint64_t mtime);

// The path of a copy's file number `index`.
std::string content_cache_source_file(const ContentCacheSource* source, size_t index);

// Writes <source->path>/source.cfg (and makes the folder).
bool content_cache_source_save(const ContentCacheSource* source);

// Reads <path>/source.cfg. False if there is none, or it isn't one.
bool content_cache_source_load(const char* path, ContentCacheSource* source);

// Is all of it here? `complete`, and every file there with its size: a user
// may have deleted one.
bool content_cache_source_ready(const ContentCacheSource* source);

// The copy of the game at `origin` that can be started without asking its
// device, the last used if there are several (the file changed there). False if
// there is none.
bool content_cache_source_find(const char* cache_directory, const char* origin, ContentCacheSource* source);

// Every copy that is ready whose address starts with `origin_prefix` (a
// device, or a folder of it), one per address, the last used first.
void content_cache_source_list(const char* cache_directory, const char* origin_prefix,
                               std::vector<ContentCacheSource>* sources);
