#pragma once

// Files packed in an Android APK as assets (layouts, themes, shader presets)
// can be read through SDL (SDL_LoadFile, SDL_GlobDirectory with relative
// paths) but not by host_fs (hosts have no SDL) or librashader, which want
// plain files. So frontends copy them out once, into their own storage.
// piccolo and piccoletto did this each their own way (a stamp from the
// activity vs a version string plus a file list made at build time).

#include <cstdint>
#include <string>

#include <SDL3/SDL_atomic.h>

// How far a copy has got, for a loading screen drawn on another thread
// while it runs (piccolo, 2026-12-04): files written of files to write.
// Both 0 until the copy knows it has to copy; then `total` first.
struct AppAssetsProgress
{
    SDL_AtomicInt done;
    SDL_AtomicInt total;
};

// The list of the files the APK ships, at the assets' root: one line per
// file, "<sha256> <size> <path>" (path from the assets' root, "/" between
// folders), made at build time (piccolo's android/build-apk.sh). A copy keeps
// it next to its files, so the next APK's copy writes only what differs.
constexpr const char* APP_ASSETS_MANIFEST = "bundled-files.txt";

// Android: copies every file under each asset folder in `folders` (e.g.
// "layouts", "shaders"; subfolders kept) to destination/<folder>/, unless
// `stamp` is the one this function left in destination/stamp last time.
// `stamp` says which APK this is (its install time from the activity, or
// the version); "" copies at every start. `destination` ends with a
// separator. Nothing an older APK shipped stays behind: with the APK's
// manifest (APP_ASSETS_MANIFEST) only the files that differ from the last
// copy's manifest are written and the ones no longer shipped removed
// (listing nothing through SDL, which parses the whole APK); without it the
// copy there was goes first and everything is copied. A file or folder gone
// from it (the user can reach Android/media) copies again too. False if a file couldn't be written (logged); the stamp is then not
// written, so the next start tries again.
//
// Elsewhere (desktop, the browser): nothing to do, true.
bool app_assets_unpack(const char* const* folders, uint32_t count, const char* destination, const char* stamp);

// The copying itself, on every platform (asset folders are plain folders
// elsewhere: tests/app_assets_test.cpp).
bool app_assets_copy_out(const char* const* folders, uint32_t count, const char* destination, const char* stamp);
// The same, counting into `progress` as it goes (nullptr: not counted).
bool app_assets_copy_out_counted(const char* const* folders, uint32_t count, const char* destination, const char* stamp,
                                 AppAssetsProgress* progress);

// Takes that copy away: `folders` and the stamp under `destination`, nothing else.
void app_assets_remove_copy(const char* const* folders, uint32_t count, const char* destination);

// The stamp to pass above: the APK's install time, which the frontend's
// activity puts in the environment as MULTITAP_APK_STAMP (from
// PackageInfo.lastUpdateTime) before SDL_main runs. "" if it didn't.
const char* app_assets_apk_stamp();

// The folder that holds the files shipped with the program (layouts/,
// themes/, shaders/...), ending with a separator; "" if there's none.
// Desktop and the browser: the program's folder (SDL_GetBasePath; "/" in the
// browser, where the page's preloaded files are). Android: a copy of the
// APK's asset folders in `folders` (app_assets_unpack) in
// MULTITAP_MEDIA_DIR/bundled/ (the activity sets it to Android/media/<package>,
// where the user can look at it; Andrés, 2026-12-03), else in the app's private
// storage, <internal storage>/bundled/; copied again only when the APK
// changed (app_assets_apk_stamp). It is the program's: an update replaces it,
// the user's own files go in their own folder. `folders` is unused elsewhere.
std::string app_assets_shipped_folder(const char* const* folders, uint32_t count);
// The same, counting the copy into `progress` (nullptr: not counted; off
// Android nothing is copied, so it stays 0). Safe on a thread of its own.
std::string app_assets_shipped_folder_counted(const char* const* folders, uint32_t count, AppAssetsProgress* progress);
