// Where the program is, in the browser: the page's hash of this build
// (net_build.h). Desktop is net_build_program.cpp, Android's
// net_build_program_android.cpp; CMake picks one.

#include "net_build.h"

#include <emscripten/emscripten.h>

EM_JS_DEPS(net_build, "$stringToUTF8,$UTF8ToString,$FS");

// The page's hash of this build (web/multitap-page.js), into `out`: its
// length (0 when the page has none), or -1 while the page works it out. On
// the page's main thread, where the frontend's loop runs.
EM_JS(int, net_build_web_hash, (char* out, int size), {
    var hash = globalThis.multitap_build_sha256;
    if (hash === undefined)
    {
        return -1;
    }
    stringToUTF8(hash, out, size);
    return hash.length;
});

bool net_build_find_program(const char* program, NetBuildIdentity* build)
{
    (void)program;
    char hash[96] = {};
    int length = net_build_web_hash(hash, static_cast<int>(sizeof(hash)));
    if (length < 0)
    {
        return false;
    }
    build->exe_path.clear();
    build->exe_sha256 = length == 64 ? hash : "";
    return true;
}
