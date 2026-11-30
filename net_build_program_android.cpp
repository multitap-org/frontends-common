// Where the program is, on Android: the native activity's library, libmain.so
// (net_build.h). Desktop is net_build_program.cpp, the browser's
// net_build_program_web.cpp; CMake picks one.

#include "net_build.h"

#include <cstdio>

#include <dlfcn.h>

#include "host_log.h"

// Its address is inside the library this code is linked into: libmain.so.
static const char LIBRARY_MARK = 0;

// The file mapped at `address`, from /proc/self/maps ("start-end perms offset
// dev inode path"): for an Android whose dladdr gives the library's name
// without its folder.
static bool mapped_file(const void* address, std::string* out)
{
    FILE* maps = std::fopen("/proc/self/maps", "r");
    if (maps == nullptr)
    {
        return false;
    }
    uintptr_t at = reinterpret_cast<uintptr_t>(address);
    char line[1024];
    bool found = false;
    while (!found && std::fgets(line, sizeof(line), maps) != nullptr)
    {
        unsigned long long start = 0;
        unsigned long long end = 0;
        int path_at = 0;
        if (std::sscanf(line, "%llx-%llx %*s %*s %*s %*s %n", &start, &end, &path_at) >= 2 && path_at > 0 &&
            at >= start && at < end && line[path_at] == '/')
        {
            std::string path = line + path_at;
            while (!path.empty() && (path.back() == '\n' || path.back() == ' '))
            {
                path.pop_back();
            }
            *out = path;
            found = true;
        }
    }
    std::fclose(maps);
    return found;
}

bool net_build_find_program(const char* program, NetBuildIdentity* build)
{
    (void)program;   // the activity's library, whatever the app is called
    build->exe_sha256.clear();
    build->exe_path.clear();
    Dl_info info = {};
    if (dladdr(&LIBRARY_MARK, &info) != 0 && info.dli_fname != nullptr && info.dli_fname[0] == '/')
    {
        build->exe_path = info.dli_fname;
    }
    else if (!mapped_file(&LIBRARY_MARK, &build->exe_path))
    {
        host_log(LogLevel::warning, "Network: can't find this app's own library (unsigned)");
    }
    return true;
}
