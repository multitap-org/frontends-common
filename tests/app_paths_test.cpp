// Checks the program folder rules (app_paths.h): the XDG rule, the
// subfolders and their creation.
//
// Usage: frontend_app_paths_test <scratch directory>
// Exit code 0 = all checks passed. Each failure is printed.

#include <cstdio>
#include <string>

#include "app_paths.h"
#include "host_fs.h"

static int g_failures = 0;

static void check(bool condition, const char* what)
{
    if (!condition)
    {
        std::printf("FAIL %s\n", what);
        g_failures++;
    }
}

static void check_root(const char* xdg, const char* home, const char* expected, const char* what)
{
    std::string root;
    bool found = app_paths_xdg_root(xdg, home, "piccolo", &root);
    bool same = expected == nullptr ? !found : found && root == expected;
    if (!same)
    {
        std::printf("FAIL %s: expected %s, got %s\n", what, expected != nullptr ? expected : "(none)",
                    found ? root.c_str() : "(none)");
        g_failures++;
    }
}

static void test_xdg_rule()
{
    check_root(nullptr, "/home/ana", "/home/ana/.local/share/piccolo", "no XDG_DATA_HOME: ~/.local/share");
    check_root("", "/home/ana/", "/home/ana/.local/share/piccolo", "empty XDG_DATA_HOME, home with a slash");
    check_root("/data/xdg", "/home/ana", "/data/xdg/piccolo", "absolute XDG_DATA_HOME");
    check_root("/data/xdg/", "/home/ana", "/data/xdg/piccolo", "XDG_DATA_HOME with a trailing slash");
    check_root("relative/dir", "/home/ana", "/home/ana/.local/share/piccolo", "relative XDG_DATA_HOME ignored");
    check_root(nullptr, nullptr, nullptr, "nothing to go on");

    AppPaths paths = {};
    paths.root = "/home/ana/.local/share/piccolo";
    app_paths_fill(&paths);
    check(paths.settings == "/home/ana/.local/share/piccolo/settings", "settings subfolder");
    check(paths.cores == "/home/ana/.local/share/piccolo/cores", "cores subfolder");
    check(paths.saves == "/home/ana/.local/share/piccolo/saves", "saves subfolder");
    check(paths.states == "/home/ana/.local/share/piccolo/states", "states subfolder");
    check(paths.system == "/home/ana/.local/share/piccolo/system", "system subfolder");
    check(paths.cache == "/home/ana/.local/share/piccolo/cache", "cache subfolder");
}

static void test_setup(const char* scratch)
{
    // CTest empties the scratch folder before this runs (a fixture in
    // CMakeLists.txt), so the folder doesn't exist yet.
    AppPaths paths = {};
    paths.root = std::string(scratch) + "/run/new/piccolo";
    app_paths_fill(&paths);
    check(!host_fs_exists(paths.root.c_str()), "the program folder doesn't exist yet");
    check(app_paths_setup(&paths), "setup creates the folders");
    check(host_fs_exists(paths.root.c_str()), "root created");
    check(host_fs_exists(paths.settings.c_str()), "settings folder created");
    check(host_fs_exists(paths.cores.c_str()), "cores folder created");
    check(host_fs_exists(paths.saves.c_str()), "saves folder created");
    check(host_fs_exists(paths.states.c_str()), "states folder created");
    check(host_fs_exists(paths.system.c_str()), "system folder created");
    check(app_paths_setup(&paths), "setup on folders that exist");
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf("usage: %s <scratch directory>\n", argv[0]);
        return 2;
    }

    test_xdg_rule();
    test_setup(argv[1]);

    if (g_failures == 0)
    {
        std::printf("app paths: all checks passed\n");
        return 0;
    }
    std::printf("app paths: %d check(s) failed\n", g_failures);
    return 1;
}
