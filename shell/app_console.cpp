// Windows: the text of a GUI program shown in the terminal that started it
// (app_console.h).

#include "app_console.h"

#ifdef _WIN32

#include <cstdio>

#include <windows.h>

// A handle the program inherited that already goes somewhere (a pipe, a file).
static bool redirected(DWORD which)
{
    HANDLE handle = GetStdHandle(which);
    if (handle == nullptr || handle == INVALID_HANDLE_VALUE)
    {
        return false;
    }
    DWORD type = GetFileType(handle);
    return type == FILE_TYPE_PIPE || type == FILE_TYPE_DISK;
}

void app_console_attach()
{
    bool out = redirected(STD_OUTPUT_HANDLE);
    bool err = redirected(STD_ERROR_HANDLE);
    if (out && err)
    {
        return;
    }
    if (!AttachConsole(ATTACH_PARENT_PROCESS))
    {
        return;   // a double click: no console to show anything in
    }
    FILE* stream = nullptr;
    if (!out)
    {
        freopen_s(&stream, "CONOUT$", "w", stdout);
    }
    if (!err)
    {
        freopen_s(&stream, "CONOUT$", "w", stderr);
    }
    if (!out)
    {
        std::fputs("\n", stdout);   // the prompt came back first (cmd doesn't wait): text starts on its own line
    }
}

#else

void app_console_attach()
{
}

#endif
