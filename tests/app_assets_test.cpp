// Checks the APK's assets copied out (app_assets.h) with plain folders as the
// assets: the first copy (the destination isn't there yet), nothing done for
// the same stamp, a clean copy for another one (a file no longer shipped goes,
// a changed one changes), a folder the user removed comes back, files that
// aren't the copy's stay, the copy counted as it goes, and the copy taken away.
// With a manifest: only the files that changed (unchanged, changed, added,
// removed), a file changed or gone on disk, and no manifest from a last copy.
//
// Usage: frontend_app_assets_test <scratch folder>
// Exit code 0 = all checks passed. Each failure is printed.

#include <cstdio>
#include <cstring>
#include <string>

#include <unistd.h>

#include <SDL3/SDL.h>

#include "app_assets.h"
#include "host_fs.h"

static int g_failures = 0;

static void check(bool condition, const char* what)
{
    if (!condition)
    {
        std::printf("FAIL %s\n", what);
        g_failures++;
    }
}

static void write(const std::string& path, const char* text)
{
    host_fs_make_directories(path.substr(0, path.rfind('/')).c_str());
    check(host_fs_write_file(path.c_str(), text, std::strlen(text)), "test file written");
}

static bool holds(const std::string& path, const char* text)
{
    uint8_t* data = nullptr;
    size_t size = 0;
    if (!host_fs_exists(path.c_str()) || !host_fs_read_file(path.c_str(), &data, &size))
    {
        return false;
    }
    bool same = size == std::strlen(text) && std::memcmp(data, text, size) == 0;
    delete[] data;
    return same;
}

static bool copy_counted(const char* const* folders, const std::string& media, const char* stamp, int* total)
{
    AppAssetsProgress progress = {};
    bool ok = app_assets_copy_out_counted(folders, 2, media.c_str(), stamp, &progress);
    *total = SDL_GetAtomicInt(&progress.total);
    return ok && SDL_GetAtomicInt(&progress.done) == *total;
}

// With the APK's manifest: only what changed is written (the bar counts only
// those), what's no longer shipped goes, the user's own files stay.
static void check_manifest_copy(const std::string& scratch)
{
    std::string apk = scratch + "/apk-manifest/";
    std::string media = scratch + "/media-manifest/";
    const char* folders[2] = {"shaders", "themes"};
    app_assets_remove_copy(folders, 2, media.c_str());   // an earlier run's
    app_assets_remove_copy(folders, 2, apk.c_str());
    write(apk + "shaders/a.slangp", "a");
    write(apk + "shaders/presets/b.slangp", "bb");
    write(apk + "themes/t.cfg", "t");
    write(apk + "lang/es.po", "not copied");   // in the manifest, not in the folders asked for
    write(apk + APP_ASSETS_MANIFEST,
          "h-a 1 shaders/a.slangp\nh-b 2 shaders/presets/b.slangp\nh-t 1 themes/t.cfg\nh-l 10 lang/es.po\n");
    if (chdir(apk.c_str()) != 0)
    {
        std::printf("FAIL can't go to %s\n", apk.c_str());
        g_failures++;
        return;
    }
    write(media + "mine.txt", "mine");
    int total = -1;
    check(copy_counted(folders, media, "1", &total) && total == 3, "manifest: first copy writes the 3 files");
    check(holds(media + "shaders/a.slangp", "a") && holds(media + "shaders/presets/b.slangp", "bb") &&
              holds(media + "themes/t.cfg", "t") && holds(media + "stamp", "1") &&
              host_fs_exists((media + APP_ASSETS_MANIFEST).c_str()) && !host_fs_exists((media + "lang").c_str()),
          "manifest: first copy's files, its stamp and manifest, nothing outside the folders");
    check(copy_counted(folders, media, "1", &total) && total == 0, "manifest: same stamp, nothing written");

    // A new APK: a unchanged, b changed, t gone, n added. a's copy is marked
    // (same size) to see it isn't written again.
    write(media + "shaders/a.slangp", "x");
    write(apk + "shaders/presets/b.slangp", "BBB");
    SDL_RemovePath((apk + "themes/t.cfg").c_str());
    write(apk + "themes/n.cfg", "n");
    write(apk + APP_ASSETS_MANIFEST, "h-a 1 shaders/a.slangp\nh-b2 3 shaders/presets/b.slangp\nh-n 1 themes/n.cfg\n");
    check(copy_counted(folders, media, "2", &total) && total == 2, "manifest: update writes only the changed and added");
    check(holds(media + "shaders/a.slangp", "x"), "manifest: unchanged file not written again");
    check(holds(media + "shaders/presets/b.slangp", "BBB"), "manifest: changed file written");
    check(holds(media + "themes/n.cfg", "n"), "manifest: added file written");
    check(!host_fs_exists((media + "themes/t.cfg").c_str()), "manifest: file no longer shipped removed");
    check(holds(media + "mine.txt", "mine") && holds(media + "stamp", "2"), "manifest: other files stay, new stamp");

    // The user cut a file short (another size): written again.
    write(media + "shaders/a.slangp", "");
    check(copy_counted(folders, media, "3", &total) && total == 1 && holds(media + "shaders/a.slangp", "a"),
          "manifest: a file of another size on disk is written again");
    // A file gone: written again.
    SDL_RemovePath((media + "themes/n.cfg").c_str());
    check(copy_counted(folders, media, "4", &total) && total == 1 && holds(media + "themes/n.cfg", "n"),
          "manifest: a file gone from the copy is written again");

    // No manifest from a last copy (the first start after this change): every
    // file written once, and what's in the folders but not shipped removed.
    SDL_RemovePath((media + APP_ASSETS_MANIFEST).c_str());
    write(media + "themes/stray.cfg", "stray");
    check(copy_counted(folders, media, "5", &total) && total == 3, "manifest, none saved: every file written");
    check(!host_fs_exists((media + "themes/stray.cfg").c_str()) && holds(media + "mine.txt", "mine"),
          "manifest, none saved: files not shipped removed from the folders only");
    check(copy_counted(folders, media, "6", &total) && total == 0, "manifest saved again: next APK writes nothing");
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf("FAIL usage: frontend_app_assets_test <scratch folder>\n");
        return 1;
    }
    std::string scratch = argv[1];
    std::string apk = scratch + "/apk";
    std::string media = scratch + "/media/site.example/bundled/";
    std::string shaders = apk + "/shaders";
    std::string themes = apk + "/themes";
    const char* folders[2] = {"shaders", "themes"};
    app_assets_remove_copy(folders, 2, media.c_str());   // an earlier run's
    app_assets_remove_copy(folders, 2, (apk + "/").c_str());
    SDL_RemovePath((media + "mine.txt").c_str());

    write(shaders + "/pass0.slangp", "one");
    write(shaders + "/presets/crt/old.slangp", "old");
    write(themes + "/example.cfg", "theme");
    // Relative, as the APK's assets are.
    if (chdir(apk.c_str()) != 0)
    {
        std::printf("FAIL can't go to %s\n", apk.c_str());
        return 1;
    }
    check(app_assets_copy_out(folders, 2, media.c_str(), "1"), "first copy");
    check(holds(media + "shaders/pass0.slangp", "one") && holds(media + "shaders/presets/crt/old.slangp", "old") &&
              holds(media + "themes/example.cfg", "theme") && holds(media + "stamp", "1"),
          "first copy: every file, and the stamp");

    write(media + "mine.txt", "mine");
    write(media + "themes/example.cfg", "edited");
    check(app_assets_copy_out(folders, 2, media.c_str(), "1") && holds(media + "themes/example.cfg", "edited"),
          "same stamp: nothing copied");

    SDL_RemovePath((shaders + "/presets/crt/old.slangp").c_str());
    write(shaders + "/presets/crt/new.slangp", "new");
    write(shaders + "/pass0.slangp", "two");
    check(app_assets_copy_out(folders, 2, media.c_str(), "2"), "update");
    check(!host_fs_exists((media + "shaders/presets/crt/old.slangp").c_str()), "update: what's no longer shipped goes");
    check(holds(media + "shaders/presets/crt/new.slangp", "new") && holds(media + "shaders/pass0.slangp", "two") &&
              holds(media + "themes/example.cfg", "theme") && holds(media + "stamp", "2"),
          "update: the new files");
    check(holds(media + "mine.txt", "mine"), "update: other files stay");

    const char* one[1] = {"themes"};
    app_assets_remove_copy(one, 1, media.c_str());
    write(media + "stamp", "2");
    check(app_assets_copy_out(folders, 2, media.c_str(), "2") && holds(media + "themes/example.cfg", "theme"),
          "a folder gone: copied again");
    check(app_assets_copy_out(folders, 2, media.c_str(), "") && holds(media + "themes/example.cfg", "theme"), "no stamp: every time");

    // Counted: the total first, then one per file written; nothing for the same stamp.
    AppAssetsProgress progress = {};
    check(app_assets_copy_out_counted(folders, 2, media.c_str(), "3", &progress), "counted copy");
    int total = SDL_GetAtomicInt(&progress.total);
    check(total > 0 && SDL_GetAtomicInt(&progress.done) == total, "counted copy: every file counted");
    AppAssetsProgress again = {};
    check(app_assets_copy_out_counted(folders, 2, media.c_str(), "3", &again) && SDL_GetAtomicInt(&again.total) == 0 &&
              SDL_GetAtomicInt(&again.done) == 0,
          "counted, same stamp: nothing to count");

    app_assets_remove_copy(folders, 2, media.c_str());
    check(!host_fs_exists((media + "shaders").c_str()) && !host_fs_exists((media + "themes").c_str()) &&
              !host_fs_exists((media + "stamp").c_str()) && holds(media + "mine.txt", "mine"),
          "taken away: the copy only");
    check_manifest_copy(scratch);
    if (g_failures == 0)
    {
        std::printf("app assets: all checks passed\n");
    }
    return g_failures == 0 ? 0 : 1;
}
