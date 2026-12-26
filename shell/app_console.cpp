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

// The console Windows opened just for this program, if it has one.
static void set_up_own_console()
{
    DWORD processes[2] = {};
    if (GetConsoleWindow() == nullptr || GetConsoleProcessList(processes, 2) != 1)
    {
        return;   // none, or a terminal's: left as it is
    }
    SetConsoleOutputCP(CP_UTF8);
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    if (input != nullptr && input != INVALID_HANDLE_VALUE && GetConsoleMode(input, &mode))
    {
        mode &= ~static_cast<DWORD>(ENABLE_QUICK_EDIT_MODE);
        SetConsoleMode(input, mode | ENABLE_EXTENDED_FLAGS);
    }
}

void app_console_attach()
{
    set_up_own_console();
    bool out = redirected(STD_OUTPUT_HANDLE);
    bool err = redirected(STD_ERROR_HANDLE);
    if (out && err)
    {
        return;
    }
    if (!AttachConsole(ATTACH_PARENT_PROCESS))
    {
        return;   // a double click (no console to show anything in), or a console program: it has its own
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
