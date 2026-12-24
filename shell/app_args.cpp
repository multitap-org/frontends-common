// Command-line options, --help and --version for every frontend (app_args.h).

#include "app_args.h"

#include <cstdio>
#include <cstring>

#include "app_links.h"

static bool is(const char* text, const char* option)
{
    return std::strcmp(text, option) == 0;
}

static void fail(const AppArgsSpec* spec, AppArgs* args, const std::string* what)
{
    args->result = AppArgsResult::error;
    args->text = std::string(spec->program) + ": " + *what + "\nTry '" + spec->program + " --help'.\n";
}

void app_args_parse(int argc, char** argv, const AppArgsSpec* spec, AppArgs* args)
{
    *args = AppArgs{};
    for (int i = 1; i < argc; i++)
    {
        const char* arg = argv[i];
        if (is(arg, "-h") || is(arg, "--help"))
        {
            args->result = AppArgsResult::help;
            args->text = app_args_help(spec);
            return;
        }
        if (is(arg, "--version"))
        {
            args->result = AppArgsResult::version;
            args->text = std::string(spec->program) + " " + (spec->version != nullptr ? spec->version : "") + "\n";
            return;
        }
        if (spec->scheme != nullptr && app_links_is_link(arg, spec->scheme))
        {
            if (args->link == nullptr)
            {
                args->link = arg;
            }
            continue;
        }
        if (std::strncmp(arg, "-psn_", 5) == 0)
        {
            continue;   // macOS (older): Finder's process number
        }
        const AppArgOption* option = nullptr;
        uint32_t index = 0;
        for (uint32_t k = 0; k < spec->option_count; k++)
        {
            if (is(arg, spec->options[k].name))
            {
                option = &spec->options[k];
                index = k;
                break;
            }
        }
        if (option == nullptr)
        {
            std::string what = arg[0] == '-' ? std::string("unknown option '") + arg + "'"
                                             : std::string("unexpected argument '") + arg + "'";
            fail(spec, args, &what);
            return;
        }
        if (i + static_cast<int>(option->count) >= argc)
        {
            std::string what = std::string(option->name) + " needs " + (option->values != nullptr ? option->values : "a value");
            fail(spec, args, &what);
            return;
        }
        AppArgFound found;
        found.option = index;
        for (uint32_t v = 0; v < option->count && v < 2; v++)
        {
            found.values[v] = argv[i + 1 + static_cast<int>(v)];
        }
        args->found.push_back(found);
        i += static_cast<int>(option->count);
    }
}

// One row of the help: the option, then what it does, in columns.
static void help_line(std::string* text, const char* left, const char* help)
{
    char row[512] = {};
    std::snprintf(row, sizeof(row), "  %-28s %s\n", left, help);
    *text += row;
}

std::string app_args_help(const AppArgsSpec* spec)
{
    std::string text = std::string("Usage: ") + spec->program + " [OPTION]...";
    if (spec->scheme != nullptr)
    {
        text += std::string(" [") + spec->scheme + "://LINK]";
    }
    text += "\n";
    if (spec->summary != nullptr)
    {
        text += std::string(spec->summary) + "\n";
    }
    text += "\nOptions:\n";
    help_line(&text, "-h, --help", "show this help and exit");
    help_line(&text, "--version", "show the version and exit");
    for (uint32_t k = 0; k < spec->option_count; k++)
    {
        const AppArgOption* option = &spec->options[k];
        std::string left = option->name;
        if (option->values != nullptr)
        {
            left += std::string(" ") + option->values;
        }
        help_line(&text, left.c_str(), option->help != nullptr ? option->help : "");
    }
    if (spec->scheme != nullptr)
    {
        text += std::string("\nA ") + spec->scheme + "://... link (an invite, a pairing) opens it here; when " +
                spec->program + " is already running, that copy gets it.\n";
    }
    return text;
}

int app_args_finish(const AppArgs* args)
{
    switch (args->result)
    {
        case AppArgsResult::run:
            return -1;
        case AppArgsResult::help:
        case AppArgsResult::version:
            std::fputs(args->text.c_str(), stdout);
            std::fflush(stdout);
            return 0;
        case AppArgsResult::error:
            std::fputs(args->text.c_str(), stderr);
            return 2;
    }
    return -1;
}
