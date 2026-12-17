#pragma once

// The command line of a frontend (piccolo, piccoletto): one table of options,
// read the same way and listed the same way by --help (Andrés, 2026-12-17:
// "no tenemos --help en piccolo ni piccoletto, esto si es importante").
//
// Every frontend gets these for free:
//   -h, --help      the usage, the options, the link; exit 0
//   --version       "<program> <version>"; exit 0
// An option not in the table, or one missing its values, is an error:
// "<program>: <what>" and "Try '<program> --help'.", exit 2.
// Arguments that aren't options: a link of the frontend's scheme
// (piccolo://...) is taken (app_links_from_args finds it); anything else is an
// error. macOS's old "-psn_..." (Finder's process number) is skipped.
//
// No SDL, no printing here: the frontend prints what comes back (stdout for
// help and version, stderr for an error), so it's testable.

#include <cstdint>
#include <string>
#include <vector>

struct AppArgOption
{
    const char* name = nullptr;     // "--game"
    const char* values = nullptr;   // what follows it, for --help ("CORE CONTENT"); nullptr: a flag
    uint32_t    count = 0;          // how many values follow (the words in `values`)
    const char* help = nullptr;     // one line
};

struct AppArgsSpec
{
    const char*         program = nullptr;   // "piccolo"
    const char*         version = nullptr;   // PICCOLO_VERSION
    const char*         scheme = nullptr;    // "piccolo": its links are taken; nullptr: none
    const char*         summary = nullptr;   // one line under the usage line
    const AppArgOption* options = nullptr;
    uint32_t            option_count = 0;
};

// One option found: its index in the table and its values (pointers into argv).
struct AppArgFound
{
    uint32_t    option = 0;
    const char* values[2] = {};
};

enum class AppArgsResult : uint8_t
{
    run,    // go on: `found` and `link` hold what was asked
    help,   // print `text` to stdout, exit 0
    version,
    error,  // print `text` to stderr, exit 2
};

struct AppArgs
{
    AppArgsResult            result = AppArgsResult::run;
    std::vector<AppArgFound> found;
    const char*              link = nullptr;
    std::string              text;   // help, version or error
};

void app_args_parse(int argc, char** argv, const AppArgsSpec* spec, AppArgs* args);
std::string app_args_help(const AppArgsSpec* spec);

// Prints what app_args_parse left (help/version to stdout, an error to stderr)
// and returns the exit code; -1: run on.
int app_args_finish(const AppArgs* args);
