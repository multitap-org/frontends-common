#pragma once

// What a frontend's debug build leaves behind for a bug report (Andrés,
// 2026-12-25; piccolo's and piccoletto's tools/build-windows.sh --debug).

// Windows, built with MULTITAP_DRMINGW: a crash leaves a report, <program>.RPT
// next to the program: which module, and the stack with functions and lines
// (Dr. Mingw's exchndl). The first thing main does: only what crashes after it
// is reported. In any other build it does nothing.
void app_crash_log_start();

// Every line of the log (SDL's and host_log's) to the file `path` too, emptied
// first, each one flushed. For a frontend with no log setting of its own.
// Called once; the file stays open until the program ends.
void app_debug_log_start(const char* path);
