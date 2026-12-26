// A debug build's crash report and log file (app_crash_log.h).

#include "app_crash_log.h"

#include <cstdio>

#include <SDL3/SDL_log.h>

#include "host_log.h"

#if defined(MULTITAP_DRMINGW)
#include <exchndl.h>
#endif

void app_crash_log_start()
{
#if defined(MULTITAP_DRMINGW)
    ExcHndlInit();
    SDL_Log("Crash log: a crash writes a .RPT file with this program's name next to it (Dr. Mingw)");
#endif
}

// Where SDL wrote its lines before (stderr). Set once, before any other
// thread runs: SDL's log callback has no other way to reach it.
struct DebugLogOutput
{
    SDL_LogOutputFunction before = nullptr;
    void*                 before_data = nullptr;
};
static DebugLogOutput g_output;

static void SDLCALL write_line(void* data, int category, SDL_LogPriority priority, const char* message)
{
    const DebugLogOutput* output = static_cast<const DebugLogOutput*>(data);
    if (output->before != nullptr)
    {
        output->before(output->before_data, category, priority, message);
    }
    host_log_file_write(message);
}

void app_debug_log_start(const char* path)
{
    if (!host_log_file_open(path))
    {
        return;   // (it said why)
    }
    SDL_GetLogOutputFunction(&g_output.before, &g_output.before_data);
    SDL_SetLogOutputFunction(write_line, &g_output);
}
