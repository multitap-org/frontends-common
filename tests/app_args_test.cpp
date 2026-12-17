// Checks app_args.h: --help / -h / --version, the table's flags and values,
// the link taken, an unknown option and a missing value as errors, and every
// table option listed by --help.
//
// Usage: frontend_app_args_test. Exit code 0 = all checks passed.

#include <cstdio>
#include <string>
#include <vector>

#include "app_args.h"

static int g_failures = 0;

static void check(bool condition, const char* what)
{
    if (!condition)
    {
        std::printf("FAIL %s\n", what);
        g_failures++;
    }
}

static const AppArgOption OPTIONS[] = {
    {"--mobile", nullptr, 0, "a phone-shaped window"},
    {"--menu", "NAME", 1, "run a menu item at start"},
    {"--game", "CORE CONTENT", 2, "start that game"},
};

static AppArgsSpec spec()
{
    AppArgsSpec spec;
    spec.program = "piccolo";
    spec.version = "1.2.3";
    spec.scheme = "piccolo";
    spec.summary = "A libretro frontend.";
    spec.options = OPTIONS;
    spec.option_count = 3;
    return spec;
}

static AppArgs parse(std::vector<const char*> words)
{
    words.insert(words.begin(), "piccolo");
    AppArgsSpec s = spec();
    AppArgs args;
    app_args_parse(static_cast<int>(words.size()), const_cast<char**>(words.data()), &s, &args);
    return args;
}

int main()
{
    AppArgs args = parse({});
    check(args.result == AppArgsResult::run && args.found.empty() && args.link == nullptr, "nothing: run");

    args = parse({"--help"});
    check(args.result == AppArgsResult::help, "--help");
    check(app_args_finish(&args) == 0, "--help exits 0");
    for (const char* word : {"Usage: piccolo", "-h, --help", "--version", "--mobile", "--menu NAME",
                             "--game CORE CONTENT", "start that game", "piccolo://LINK"})
    {
        check(args.text.find(word) != std::string::npos, word);
    }
    check(parse({"--mobile", "-h"}).result == AppArgsResult::help, "-h after an option");

    args = parse({"--version"});
    check(args.result == AppArgsResult::version && args.text == "piccolo 1.2.3\n", "--version");

    args = parse({"--mobile", "--game", "core.so", "game.gba", "piccolo://join/abc", "--menu", "SOUND"});
    check(args.result == AppArgsResult::run, "options: run");
    check(args.found.size() == 3, "three found");
    if (args.found.size() == 3)
    {
        check(args.found[0].option == 0, "--mobile");
        check(args.found[1].option == 2 && std::string(args.found[1].values[0]) == "core.so" &&
                  std::string(args.found[1].values[1]) == "game.gba",
              "--game's two values");
        check(args.found[2].option == 1 && std::string(args.found[2].values[0]) == "SOUND", "--menu's value");
    }
    check(args.link != nullptr && std::string(args.link) == "piccolo://join/abc", "the link");

    args = parse({"--nope"});
    check(args.result == AppArgsResult::error && args.text.find("unknown option '--nope'") != std::string::npos &&
              args.text.find("Try 'piccolo --help'.") != std::string::npos,
          "unknown option");
    check(app_args_finish(&args) == 2, "an error exits 2");
    check(parse({"stray"}).result == AppArgsResult::error, "a stray argument");
    args = parse({"--game", "core.so"});
    check(args.result == AppArgsResult::error && args.text.find("--game needs CORE CONTENT") != std::string::npos,
          "a missing value");
    check(parse({"-psn_0_12345"}).result == AppArgsResult::run, "macOS's -psn_ skipped");

    if (g_failures == 0)
    {
        std::printf("app args: all checks passed\n");
        return 0;
    }
    return 1;
}
