// Checks net_device_info_fill (net_device_info.h): the hello's fields, the
// name cut at a UTF-8 character, and the proof looked for once: on the
// desktop the program's place is always known (next to this test there is
// no "piccoletto", so the build reads as unsigned; "-dev" versions are
// never fetched, so nothing goes to the network).
//
// Exit code 0 = all checks passed. Each failure is printed.

#include <cstdio>
#include <cstring>
#include <string>

#include "net_device_info.h"

static int g_failures = 0;

static void check(bool condition, const char* what)
{
    if (!condition)
    {
        std::printf("FAIL %s\n", what);
        g_failures++;
    }
}

static void test_fields()
{
    NetDeviceInfo info;
    bool tried = false;
    net_device_info_fill(&info, "DESK (piccoletto)", NetAppKind::piccoletto, 0, NET_CAP_GAMEPAD | NET_CAP_STREAM,
                         "0.1.0-dev", "", &tried);
    check(std::strcmp(info.name, "DESK (piccoletto)") == 0, "name");
    check(info.kind == NetAppKind::piccoletto, "kind");
    check(info.offers == 0 && info.uses == (NET_CAP_GAMEPAD | NET_CAP_STREAM), "offers and uses");
    check(!tried && info.record_size == 0, "no cache folder: no proof, asked again");

    // The name changed in SETTINGS: the next fill says the new one; the
    // proof's fields are left as they were.
    info.record_size = 7;
    tried = true;
    net_device_info_fill(&info, "PHONE", NetAppKind::piccoletto, 0, NET_CAP_GAMEPAD, "0.1.0-dev", "/nowhere", &tried);
    check(std::strcmp(info.name, "PHONE") == 0, "new name");
    check(info.record_size == 7, "proof tried: its fields untouched");

    // Looked for once: unsigned (no program file to hash), not asked again.
    tried = false;
    info.record_size = 0;
    net_device_info_fill(&info, "PHONE", NetAppKind::piccoletto, 0, NET_CAP_GAMEPAD, "0.1.0-dev", "/nowhere", &tried);
    check(tried && info.record_size == 0, "proof looked for: tried, unsigned");
}

static void test_name_cut()
{
    // NET_DEVICE_NAME_MAX bytes, then a two-byte character across the limit.
    std::string name(NET_DEVICE_NAME_MAX - 1, 'a');
    name += "\xc3\xb1";   // n with tilde
    NetDeviceInfo info;
    bool tried = false;
    net_device_info_fill(&info, name.c_str(), NetAppKind::piccolo, 0, 0, "0.1.0-dev", "", &tried);
    check(std::strlen(info.name) == NET_DEVICE_NAME_MAX - 1, "a character across the limit is left out whole");

    std::string fits(NET_DEVICE_NAME_MAX, 'b');
    net_device_info_fill(&info, fits.c_str(), NetAppKind::piccolo, 0, 0, "0.1.0-dev", "", &tried);
    check(std::strlen(info.name) == NET_DEVICE_NAME_MAX, "a name of exactly the limit is kept");
}

static void test_default_name()
{
    char out[NET_DEVICE_NAME_MAX + 1];
    net_device_default_name("kitchen.local", out, sizeof(out));
    check(std::strcmp(out, "KITCHEN") == 0, "default name: first label, capitals, no app suffix");
    net_device_default_name("Mi-PC", out, sizeof(out));
    check(std::strcmp(out, "MI-PC") == 0, "default name: a plain host name");
    net_device_default_name("ca\xc3\xb1" "ada", out, sizeof(out));
    check(std::strcmp(out, "CA\xc3\xb1" "ADA") == 0, "default name: only ASCII letters change case");
    net_device_default_name("", out, sizeof(out));
    check(out[0] == '\0', "default name: no host name, nothing");
    net_device_default_name(".local", out, sizeof(out));
    check(out[0] == '\0', "default name: an empty first label, nothing");
    net_device_default_name("box", out, 1);
    check(out[0] == '\0', "default name: no room, nothing");

    // Cut at a character: 3 bytes = "A" + "\xc3\xb1" cut to "A".
    net_device_default_name("a\xc3\xb1", out, 3);
    check(std::strcmp(out, "A") == 0, "default name: cut at a character");
    std::string long_host(300, 'x');
    net_device_default_name(long_host.c_str(), out, sizeof(out));
    check(std::strlen(out) == NET_DEVICE_NAME_TYPED_MAX, "default name: a long host name fills a typed name's room");

    // The typed names' limit, in characters: a long model shortened.
    net_device_default_name("Galaxy S24 Ultra 5G Enterprise Edition", out, sizeof(out));
    check(std::strcmp(out, "GALAXY S24 ULTRA 5G ENTERPRISE E") == 0, "default name: a long model shortened to 32 characters");
    net_device_default_name("Galaxy S24 Ultra 5G Enterprise  Edition", out, sizeof(out));
    check(std::strcmp(out, "GALAXY S24 ULTRA 5G ENTERPRISE") == 0, "default name: no space left at the end");
    std::string enes;
    for (int i = 0; i < 40; i++)
    {
        enes += "\xc3\xb1";
    }
    net_device_default_name(enes.c_str(), out, sizeof(out));
    check(std::strlen(out) == 31 * 2, "default name: cut at a character, never inside one (31 two-byte characters fit the wire)");
    net_device_default_name("Pixel 8", out, sizeof(out));
    check(std::strcmp(out, "PIXEL 8") == 0, "default name: a short one as it is");

    // Typed names: cut at 32 characters, never inside one.
    char typed[NET_DEVICE_NAME_MAX + 1];
    std::snprintf(typed, sizeof(typed), "%s", "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789");
    net_device_name_cut_typed(typed);
    check(std::strcmp(typed, "ABCDEFGHIJKLMNOPQRSTUVWXYZ012345") == 0, "typed name: cut at 32 characters");
    std::snprintf(typed, sizeof(typed), "%s", "\xc3\xb1\xc3\xb1\xc3\xb1\xc3\xb1\xc3\xb1\xc3\xb1\xc3\xb1\xc3\xb1\xc3\xb1\xc3\xb1"
                                              "\xc3\xb1\xc3\xb1\xc3\xb1\xc3\xb1\xc3\xb1\xc3\xb1\xc3\xb1\xc3\xb1\xc3\xb1\xc3\xb1"
                                              "\xc3\xb1\xc3\xb1\xc3\xb1\xc3\xb1\xc3\xb1\xc3\xb1\xc3\xb1\xc3\xb1\xc3\xb1\xc3\xb1\xc3\xb1");
    check(std::strlen(typed) == 62, "typed name: (31 two-byte characters fit the wire)");
    net_device_name_cut_typed(typed);
    check(std::strlen(typed) == 62, "typed name: 31 characters are kept, whatever their bytes");
    check(net_device_name_fit("AB", 32) == 2, "typed name: a short one whole");

    // This machine: whatever its name, the rule's shape (or nothing).
    if (net_device_default_name_here(out, sizeof(out)))
    {
        check(std::strchr(out, '(') == nullptr && std::strchr(out, '.') == nullptr, "default name here: no suffix, first label");
    }
    else
    {
        check(out[0] == '\0', "default name here: none, empty");
    }
}

int main()
{
    test_fields();
    test_name_cut();
    test_default_name();
    if (g_failures == 0)
    {
        std::printf("net device info: all checks passed\n");
        return 0;
    }
    std::printf("net device info: %d check(s) failed\n", g_failures);
    return 1;
}
