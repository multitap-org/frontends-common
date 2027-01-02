// Checks content_cache.h with tests/data/lzma2_solid.7z: a file is extracted
// once under its own name, found again the second time, and trimming removes
// the least recently used copies but never the one being kept. Then the copies
// of games from another device (content_cache_source.h): one is ready only when
// all its files are here, each device and each version has its own, they are
// found with the device away, and the limit counts both kinds.
//
// Usage: frontend_content_cache_test <tests/data folder> <scratch folder>
// (the scratch folder is emptied by a CTest fixture first).
// Exit code 0 = all checks passed. Each failure is printed.

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <SDL3/SDL.h>

#include "content_cache.h"
#include "content_cache_source.h"
#include "host_fs.h"
#include "test_check.h"

static uint64_t file_size(const char* path)
{
    SDL_PathInfo info = {};
    return SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_FILE ? info.size : 0;
}

static bool ends_with(const std::string* text, const char* suffix)
{
    size_t length = std::strlen(suffix);
    return text->size() >= length && text->compare(text->size() - length, length, suffix) == 0;
}

// A copy of a game of two files from `origin`, its files written.
static ContentCacheSource make_source(const std::string* cache, const char* origin, uint64_t mtime)
{
    ContentCacheSource source;
    source.origin = origin;
    source.device_name = " Living\nroom ";   // a name isn't trusted to fit a settings file
    source.folder = "psx";
    source.path = content_cache_source_path(cache->c_str(), origin, 5, mtime);
    ContentCacheFile cue;
    cue.name = "Game.cue";
    cue.size = 5;
    cue.mtime = mtime;
    cue.hash = "00ff";
    cue.here = true;
    ContentCacheFile track;
    track.name = "tracks/Game.bin";
    track.size = 1000;
    track.mtime = mtime;
    track.here = true;
    source.files.push_back(cue);
    source.files.push_back(track);
    std::string bytes(1000, 'b');
    host_fs_write_file(content_cache_source_file(&source, 0).c_str(), bytes.data(), 5);
    host_fs_write_file(content_cache_source_file(&source, 1).c_str(), bytes.data(), 1000);
    return source;
}

// last_used with a time of the test's: two marks may come in the same tick.
static void set_last_used(const std::string* folder, const char* text)
{
    host_fs_write_file((*folder + "/last_used").c_str(), text, std::strlen(text));
}

static void test_sources(const std::string* cache)
{
    const char* origin = "device:aa/ROMS/psx/Game.cue";
    ContentCacheSource source = make_source(cache, origin, 1700000000);
    ContentCacheSource found;
    check(!content_cache_source_find(cache->c_str(), origin, &found), "a folder without source.cfg isn't a copy");
    check(content_cache_source_save(&source), "source.cfg written");
    check(!content_cache_source_find(cache->c_str(), origin, &found), "one not complete isn't found");
    check(content_cache_source_load(source.path.c_str(), &found) && !found.complete && found.files.size() == 2 &&
              found.files[1].here && found.files[1].name == "tracks/Game.bin" && found.files[0].hash == "00ff",
          "but it can be read, to go on with the copy");
    source.complete = true;
    source.saves_looked = {"mGBA", "gpSP#dir/Game.gba"};
    check(content_cache_source_save(&source), "complete");
    check(content_cache_source_load(source.path.c_str(), &found) && found.saves_looked == source.saves_looked,
          "whose saves were looked for is remembered");
    set_last_used(&source.path, "1000");
    check(content_cache_source_find(cache->c_str(), origin, &found) && found.path == source.path &&
              found.device_name == "Living room" && found.folder == "psx" && found.last_used == 1000,
          "a complete one is found by its address");
    std::string start = content_cache_source_file(&found, 0);
    check(ends_with(&start, "/psx/Game.cue") && file_size(start.c_str()) == 5, "its file is inside the folder's name");
    check(!content_cache_source_find(cache->c_str(), "device:aa/ROMS/psx/Game.cu", &found), "only by the whole address");

    // The same path on another device, and a newer file on the first one.
    ContentCacheSource other = make_source(cache, "device:bb/ROMS/psx/Game.cue", 1700000000);
    other.complete = true;
    check(content_cache_source_save(&other) && other.path != source.path, "another device's game is another copy");
    set_last_used(&other.path, "3000");
    ContentCacheSource newer = make_source(cache, origin, 1700000500);
    newer.complete = true;
    check(content_cache_source_save(&newer) && newer.path != source.path, "a file that changed is another copy");
    set_last_used(&newer.path, "2000");
    check(content_cache_source_find(cache->c_str(), origin, &found) && found.path == newer.path,
          "of two versions, the one used last");
    std::vector<ContentCacheSource> listed;
    content_cache_source_list(cache->c_str(), "device:", &listed);
    check(listed.size() == 2 && listed[0].path == other.path && listed[1].path == newer.path,
          "all devices: one per game, the last used first");
    content_cache_source_list(cache->c_str(), "device:bb/", &listed);
    check(listed.size() == 1 && listed[0].path == other.path, "one device's");

    // A file the user deleted.
    host_fs_remove_file(content_cache_source_file(&newer, 1).c_str());
    check(content_cache_source_find(cache->c_str(), origin, &found) && found.path == source.path,
          "one with a file gone isn't ready");

    // The limit: the files in folders inside count, and go with theirs.
    uint64_t before = content_cache_size(cache->c_str());
    check(before > 3 * 1000, "the size counts the files inside folders");
    std::vector<std::string> keep = {content_cache_source_file(&source, 0), other.path};
    uint64_t after = content_cache_trim(cache->c_str(), 0, &keep);
    check(after < before && after == content_cache_size(cache->c_str()), "trim says what's left");
    check(!host_fs_exists(newer.path.c_str()), "a copy with folders inside goes whole");
    check(content_cache_source_ready(&source) && content_cache_source_ready(&other),
          "every game open now is kept, by its file or its folder");
    set_last_used(&source.path, "9000");
    content_cache_trim(cache->c_str(), after - 1, nullptr);
    check(!host_fs_exists(other.path.c_str()) && content_cache_source_ready(&source),
          "just over the limit: only the one used longest ago goes");
    content_cache_trim(cache->c_str(), 0, nullptr);
    check(content_cache_size(cache->c_str()) == 0, "emptied");
}

int main(int argc, char** argv)
{
    if (argc != 3)
    {
        std::printf("usage: %s <tests/data folder> <scratch folder>\n", argv[0]);
        return 2;
    }
    std::string archive = std::string(argv[1]) + "/lzma2_solid.7z";
    std::string cache = std::string(argv[2]) + "/cache";

    std::string game;
    check(content_cache_extract(cache.c_str(), archive.c_str(), "Game One.sfc", &game), "extracts");
    check(ends_with(&game, "/Game One.sfc"), "keeps the file's own name");
    check(file_size(game.c_str()) == 100000, "extracted size");
    std::string folder = game.substr(0, game.size() - std::strlen("/Game One.sfc"));
    check(host_fs_exists((folder + "/last_used").c_str()), "last_used written");

    // A changed copy of the right size would be taken as is (the key covers
    // the archive), so the second call must not extract: prove it by
    // replacing the copy with other bytes of the same size.
    std::string marker(100000, 'x');
    check(host_fs_write_file(game.c_str(), marker.data(), marker.size()), "replace the copy");
    std::string again;
    check(content_cache_extract(cache.c_str(), archive.c_str(), "Game One.sfc", &again) && again == game,
          "found again, same path");
    uint8_t* data = nullptr;
    size_t size = 0;
    check(host_fs_read_file(game.c_str(), &data, &size) && size == 100000 && data[0] == 'x',
          "second call reused the copy");
    delete[] data;

    // A copy of the wrong size (cut short) is extracted again.
    check(host_fs_write_file(game.c_str(), "short", 5), "cut the copy");
    check(content_cache_extract(cache.c_str(), archive.c_str(), "Game One.sfc", &again), "re-extracts");
    check(file_size(game.c_str()) == 100000, "re-extracted at full size");

    std::string second;
    check(content_cache_extract(cache.c_str(), archive.c_str(), "sub/G\xC3\xA2me Two.md", &second),
          "second file extracts");
    check(second != game, "different files, different folders");
    check(!content_cache_extract(cache.c_str(), archive.c_str(), "nope.bin", &again), "missing file fails");
    std::string missing = std::string(argv[2]) + "/missing.7z";
    check(!content_cache_extract(cache.c_str(), missing.c_str(), "Game One.sfc", &again), "missing archive fails");

    // A folder that isn't ours is never touched.
    std::string foreign = cache + "/not-a-key";
    check(host_fs_write_file((foreign + "/file").c_str(), "keep", 4), "foreign folder");

    // Over budget: the game is kept (running), the other copy goes.
    std::vector<std::string> open_games = {game};
    content_cache_trim(cache.c_str(), 1, &open_games);
    check(file_size(game.c_str()) == 100000, "trim keeps the running game");
    check(!host_fs_exists(second.c_str()), "trim removes the other copy");
    check(host_fs_exists((foreign + "/file").c_str()), "trim leaves unknown folders alone");

    // Within budget: nothing goes.
    content_cache_trim(cache.c_str(), 1024 * 1024, nullptr);
    check(file_size(game.c_str()) == 100000, "within budget, nothing removed");

    // No keep: everything of ours goes.
    content_cache_trim(cache.c_str(), 0, nullptr);
    check(!host_fs_exists(folder.c_str()), "trim to 0 removes the folder");

    // A running game out of an archive that is a copy in the cache itself:
    // CLEAR leaves both, so it can start over.
    ContentCacheSource pack = make_source(&cache, "device:aa/ROMS/snes/pack.7z", 1700000000);
    std::string pack_path = pack.path + "/psx/pack.7z";
    check(host_fs_read_file(archive.c_str(), &data, &size) && host_fs_write_file(pack_path.c_str(), data, size), "a copied archive");
    delete[] data;
    check(content_cache_source_save(&pack) && content_cache_extract(cache.c_str(), pack_path.c_str(), "Game One.sfc", &game),
          "its game is taken out");
    std::vector<std::string> running;
    content_cache_keep_game(&running, (pack_path + "#Game One.sfc").c_str(), game.c_str());
    content_cache_trim(cache.c_str(), 0, &running);
    check(content_cache_extract(cache.c_str(), pack_path.c_str(), "Game One.sfc", &again) && again == game,
          "the running game starts over after CLEAR");
    content_cache_trim(cache.c_str(), 0, nullptr);

    test_sources(&cache);

    return test_result("content cache");
}
