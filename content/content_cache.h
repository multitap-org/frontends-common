#pragma once

// Copies kept so loading the same game again is quick: files extracted from
// archives (archive.h; a 7z solid block can take seconds), and games that live
// on another device (content_cache_source.h). One folder, one limit for both.
// Read-only copies: nothing is ever written back into an archive, so cores
// must keep their saves in the saves folder, as libretro expects.
//
// Layout of an extracted file: <cache>/<key>/<file name>, plus <cache>/<key>/last_used (the
// time it was last handed out, for trimming). The file keeps its own name
// ("Chrono Trigger (USA).sfc") because cores name their saves after it. The
// key (16 hex digits) is a hash of the archive's path, size and modification
// time and the file's name, size and CRC: a changed archive gets a new key
// and its old copy just ages out.

#include <cstdint>
#include <string>
#include <vector>

// Extracts `name` from `archive_path` into the cache (or finds it there
// already) and gives the extracted file's path. Creates `cache_directory`.
bool content_cache_extract(const char* cache_directory, const char* archive_path, const char* name,
                           std::string* out_path);

// Removes the least recently used copies until the cache holds at most
// `max_bytes`. The copies holding the paths in `keep` (may be nullptr) are
// never removed: the games open now, one being copied. Folders it doesn't
// recognize are left alone. 0 empties it. Returns the bytes it holds after.
uint64_t content_cache_trim(const char* cache_directory, uint64_t max_bytes, const std::vector<std::string>* keep);

// What an open game uses, added to `keep`: the file its core loaded, and the
// archive it came out of (`content_path` names it: "a.zip#Game.gba"), which may
// be a copy in the cache too and is read again when the game starts over.
void content_cache_keep_game(std::vector<std::string>* keep, const char* content_path, const char* loaded_path);

// The bytes its copies take (what content_cache_trim counts). It reads every
// folder: not for the main thread while a game runs.
uint64_t content_cache_size(const char* cache_directory);

// --- For content_cache_source.h ---

// A copy's folder name is a hash of what it was made from: each field is mixed
// in, always in the same order.
uint64_t    content_cache_key_start();
uint64_t    content_cache_key_text(uint64_t key, const char* text);
uint64_t    content_cache_key_number(uint64_t key, uint64_t value);
std::string content_cache_key_folder(const char* cache_directory, uint64_t key);

// The copies' folders (<cache>/<key>), in no particular order.
void content_cache_folders(const char* cache_directory, std::vector<std::string>* folders);

// When a copy was last handed out (SDL_Time; 0 = unknown), and that it is now.
int64_t content_cache_last_used(const char* folder);
void    content_cache_mark_used(const char* folder);
