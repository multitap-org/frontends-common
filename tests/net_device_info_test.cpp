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
    net_device_default_name("kitchen.local", NetAppKind::piccolo, out, sizeof(out));
    check(std::strcmp(out, "KITCHEN (piccolo)") == 0, "default name: first label, capitals, suffix");
    net_device_default_name("Mi-PC", NetAppKind::piccoletto, out, sizeof(out));
    check(std::strcmp(out, "MI-PC (piccoletto)") == 0, "default name: piccoletto's suffix");
    net_device_default_name("ca\xc3\xb1" "ada", NetAppKind::piccolo, out, sizeof(out));
    check(std::strcmp(out, "CA\xc3\xb1" "ADA (piccolo)") == 0, "default name: only ASCII letters change case");
    net_device_default_name("", NetAppKind::piccolo, out, sizeof(out));
    check(out[0] == '\0', "default name: no host name, nothing");
    net_device_default_name(".local", NetAppKind::piccolo, out, sizeof(out));
    check(out[0] == '\0', "default name: an empty first label, nothing");
    net_device_default_name("box", NetAppKind::piccolo, out, 10);
    check(out[0] == '\0', "default name: no room for the suffix, nothing");

    // A long name keeps the suffix, cut at a character: 13 bytes = "A" + "\xc3\xb1" cut to "A".
    net_device_default_name("a\xc3\xb1", NetAppKind::piccolo, out, 13);
    check(std::strcmp(out, "A (piccolo)") == 0, "default name: cut at a character, suffix kept");
    std::string long_host(300, 'x');
    net_device_default_name(long_host.c_str(), NetAppKind::piccolo, out, sizeof(out));
    check(std::strlen(out) == NET_DEVICE_NAME_MAX && std::strstr(out, " (piccolo)") != nullptr,
          "default name: a long host name fills the room, suffix kept");

    // This machine: whatever its name, the rule's shape (or nothing).
    if (net_device_default_name_here(NetAppKind::piccolo, out, sizeof(out)))
    {
        size_t length = std::strlen(out);
        check(length > 10 && std::strcmp(out + length - 10, " (piccolo)") == 0, "default name here: ends with the suffix");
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
