// app_assets_unpack and app_assets_shipped_folder on Android: the APK's asset
// folders copied out (app_assets.h; the copying: app_assets_copy.cpp).
// Elsewhere it is app_assets_none.cpp; CMake picks one.

#include "app_assets.h"

#include <string>

#include <SDL3/SDL.h>

#include "host_fs.h"

bool app_assets_unpack(const char* const* folders, uint32_t count, const char* destination, const char* stamp)
{
    return app_assets_copy_out(folders, count, destination, stamp);
}

std::string app_assets_shipped_folder(const char* const* folders, uint32_t count)
{
    return app_assets_shipped_folder_counted(folders, count, nullptr);
}

std::string app_assets_shipped_folder_counted(const char* const* folders, uint32_t count, AppAssetsProgress* progress)
{
    const char* internal = SDL_GetAndroidInternalStoragePath();   // SDL owns it
    std::string private_copy = internal != nullptr ? std::string(internal) + "/bundled/" : std::string();
    // Copied again only when the APK changed (the activity's stamp; without
    // one, every start copies). A failed copy is logged and tried again at
    // the next start; what was copied is still used.
    const char* media = SDL_getenv("MULTITAP_MEDIA_DIR");   // set by the activity
    if (media != nullptr && media[0] != '\0')
    {
        std::string destination = std::string(media) + "/bundled/";
        // Presets bring pictures: not for the gallery.
        std::string no_media = destination + ".nomedia";
        bool ready = host_fs_make_directories(destination.c_str()) &&
                     (host_fs_exists(no_media.c_str()) || host_fs_write_file(no_media.c_str(), "", 0));
        if (ready && app_assets_copy_out_counted(folders, count, destination.c_str(), app_assets_apk_stamp(), progress))
        {
            if (!private_copy.empty())
            {
                app_assets_remove_copy(folders, count, private_copy.c_str());   // an older version's
            }
            return destination;
        }
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Assets: can't use %s, the private storage instead", destination.c_str());
    }
    if (private_copy.empty())
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Assets: no internal storage (%s)", SDL_GetError());
        return "";
    }
    app_assets_copy_out_counted(folders, count, private_copy.c_str(), app_assets_apk_stamp(), progress);
    return private_copy;
}
