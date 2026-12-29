// Netplay LINK mode through the services, on loopback, against the real
// `beacon` binary (argv[1]): a host (NetService) opens a netplay room, two
// piccolo guests (NetClientService) join it over UDP, say their core and get
// seats 1 and 2. Then each sink sees the right packets: guest -> host, host
// -> guest, guest -> guest through the host's relay, broadcasts reaching
// everyone but the sender; and a guest that leaves is off at the host (and
// at itself), the other guest's packets to it going nowhere.
//
// Usage: frontend_net_netplay_link_test <beacon binary> <scratch folder>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include "host_fs.h"
#include "net_client_service.h"
#include "net_service.h"
#include "test_check.h"

extern char** environ;

// What one side's sink was given (called on its network thread).
struct LinkGot
{
    uint16_t             from = 0;
    std::vector<uint8_t> data;
};

struct LinkLog
{
    std::mutex           lock;
    std::vector<LinkGot> got;
    bool                 on[NET_GUEST_NETPLAY_MAX_SEATS + 1] = {};   // by seat (0: the host)
    uint32_t             offs = 0;
};

static void log_deliver(void* user, uint16_t from, const uint8_t* data, size_t size)
{
    LinkLog* log = static_cast<LinkLog*>(user);
    log->lock.lock();
    LinkGot got;
    got.from = from;
    got.data.assign(data, data + size);
    log->got.push_back(got);
    log->lock.unlock();
}

static void log_peer(void* user, uint16_t seat, bool on)
{
    LinkLog* log = static_cast<LinkLog*>(user);
    log->lock.lock();
    if (seat <= NET_GUEST_NETPLAY_MAX_SEATS)
    {
        log->on[seat] = on;
    }
    if (!on)
    {
        log->offs++;
    }
    log->lock.unlock();
}

static NetLinkSink log_sink(LinkLog* log)
{
    NetLinkSink sink;
    sink.deliver = log_deliver;
    sink.peer = log_peer;
    sink.user = log;
    return sink;
}

static size_t log_count(LinkLog* log)
{
    log->lock.lock();
    size_t count = log->got.size();
    log->lock.unlock();
    return count;
}

static bool log_on(LinkLog* log, uint16_t seat)
{
    log->lock.lock();
    bool on = log->on[seat];
    log->lock.unlock();
    return on;
}

// The packet at `index` came from `from` and says `text`.
static bool log_has(LinkLog* log, size_t index, uint16_t from, const char* text)
{
    log->lock.lock();
    size_t size = std::strlen(text);
    bool ok = index < log->got.size() && log->got[index].from == from && log->got[index].data.size() == size &&
              std::memcmp(log->got[index].data.data(), text, size) == 0;
    log->lock.unlock();
    return ok;
}

struct Guest
{
    NetClientService* service = nullptr;
    LinkLog           log;
    bool              room = false;
    bool              core_ok = false;
    bool              closed = false;
    uint8_t           seat = 0;
};

struct World
{
    NetService*         host = nullptr;
    LinkLog             host_log;
    uint32_t            joined = 0;
    uint32_t            core_oks = 0;
    uint32_t            closed = 0;
    std::vector<Guest*> guests;
};

// Drains every service's queue (what the screens would see).
static void pump(World* world)
{
    net_service_lock(world->host);
    NetAccessEvent event;
    while (net_service_next(world->host, &event))
    {
        if (event.type == NetAccessEventType::guest_joined)
        {
            world->joined++;
        }
        else if (event.type == NetAccessEventType::netplay_core_ok)
        {
            world->core_oks++;
        }
        else if (event.type == NetAccessEventType::closed && event.guest)
        {
            world->closed++;
        }
        else if (event.type == NetAccessEventType::message && event.channel == NetChannel::link)
        {
            check(false, "a link frame never comes out of the host's queue");
        }
    }
    net_service_unlock(world->host);
    for (size_t i = 0; i < world->guests.size(); i++)
    {
        Guest* guest = world->guests[i];
        net_client_service_lock(guest->service);
        NetClientEvent guest_event;
        while (net_client_service_next(guest->service, &guest_event))
        {
            if (guest_event.type == NetClientEventType::netplay_room)
            {
                guest->room = true;
                guest->seat = guest_event.netplay_seat;
            }
            else if (guest_event.type == NetClientEventType::netplay_core_ok)
            {
                guest->core_ok = true;
            }
            else if (guest_event.type == NetClientEventType::closed || guest_event.type == NetClientEventType::refused)
            {
                guest->closed = true;
            }
            else if (guest_event.type == NetClientEventType::message && guest_event.channel == NetChannel::link)
            {
                check(false, "a link frame never comes out of a guest's queue");
            }
        }
        net_client_service_unlock(guest->service);
    }
}

static bool pump_until(World* world, const bool* flag, int milliseconds)
{
    for (int i = 0; i < milliseconds / 5 && !*flag; i++)
    {
        pump(world);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return *flag;
}

static bool wait_count(World* world, LinkLog* log, size_t count, int milliseconds)
{
    for (int i = 0; i < milliseconds / 5 && log_count(log) < count; i++)
    {
        pump(world);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return log_count(log) >= count;
}

static bool wait_on(World* world, LinkLog* log, uint16_t seat, bool on, int milliseconds)
{
    for (int i = 0; i < milliseconds / 5 && log_on(log, seat) != on; i++)
    {
        pump(world);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return log_on(log, seat) == on;
}

static void pump_for(World* world, int milliseconds)
{
    for (int i = 0; i < milliseconds / 5; i++)
    {
        pump(world);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

static bool wait_for_listener(uint16_t port, int milliseconds)
{
    for (int i = 0; i < milliseconds / 20; i++)
    {
        int fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0)
        {
            return false;
        }
        sockaddr_in address = {};
        address.sin_family = AF_INET;
        address.sin_port = htons(port);
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        bool connected = connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0;
        close(fd);
        if (connected)
        {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return false;
}

static NetDeviceInfo piccolo_device(const char* name)
{
    NetDeviceInfo info;
    net_device_info_set_name(&info, name);
    info.kind = NetAppKind::piccolo;
    info.offers = NET_CAPS_ALL;
    info.uses = NET_CAPS_ALL;
    return info;
}

static bool send_text(NetLinkPipe* pipe, uint16_t to, const char* text)
{
    return net_link_pipe_send(pipe, to, reinterpret_cast<const uint8_t*>(text), std::strlen(text));
}

// A piccolo guest joins over UDP, waits for its room, says its core and
// waits for the host to take it.
static Guest* join_guest(World* world, const char* name, const NetGuestLink* link, const NetAddress* beacon,
                         const NetGuestCore* core)
{
    Guest* guest = new Guest();
    guest->service = new NetClientService();
    world->guests.push_back(guest);
    NetKeypair key;
    net_keypair_generate(&key);
    NetDeviceInfo info = piccolo_device(name);
    check(net_client_service_start(guest->service, &key, &info, ""), "a guest's service starts");
    net_keypair_wipe(&key);
    NetLinkSink sink = log_sink(&guest->log);
    net_link_pipe_set_sink(&guest->service->link, &sink);
    net_client_service_lock(guest->service);
    check(net_client_join_guest(&guest->service->client, link, beacon, 1), "it joins over UDP");
    net_client_service_unlock(guest->service);
    check(pump_until(world, &guest->room, 15000), "the room and its seat come");
    net_client_service_lock(guest->service);
    check(net_client_guest_send_core(&guest->service->client, core), "it says its core");
    net_client_service_unlock(guest->service);
    check(pump_until(world, &guest->core_ok, 5000), "the host takes it");
    return guest;
}

static void test_netplay_link(const char* beacon_path, const std::string& dir)
{
    uint16_t port = static_cast<uint16_t>(40000 + (getpid() % 2500) * 2);
    uint16_t signal_port = static_cast<uint16_t>(port + 1);
    std::string port_text = std::to_string(port);
    std::string signal_text = std::to_string(signal_port);
    const char* beacon_argv[] = {beacon_path, "--bind", "127.0.0.1", "--port", port_text.c_str(), "--secondary-port",
                                 "0", "--signal-port", signal_text.c_str(), "--stats-interval", "0", "--log-level",
                                 "warning", "--public-url", "http://127.0.0.1", nullptr};
    pid_t beacon = 0;
    if (posix_spawn(&beacon, beacon_path, nullptr, nullptr, const_cast<char**>(beacon_argv), environ) != 0)
    {
        check(false, "beacon started");
        return;
    }
    check(wait_for_listener(signal_port, 10000), "beacon listening");
    std::string url = "ws://127.0.0.1:" + signal_text + "/signal";
    std::string stun = "stun:127.0.0.1:" + port_text;
    NetAddress beacon_address;
    net_address_from_text("127.0.0.1", port, &beacon_address);

    World world;
    world.host = new NetService();
    NetKeypair host_key;
    net_keypair_generate(&host_key);
    std::string trust = dir + "/netplay_host_devices.cfg";
    host_fs_remove_file(trust.c_str());
    NetDeviceInfo host_info = piccolo_device("LIVING ROOM");
    check(net_service_start(world.host, 0, &host_info, &host_key, trust.c_str()), "host service started");
    NetLinkSink host_sink = log_sink(&world.host_log);
    net_link_pipe_set_sink(&world.host->link, &host_sink);

    NetGuestLink link;
    check(net_guest_link_make(&link), "a link");
    NetGuestNetplayRoom room;
    check(net_guest_core_set(&room.core, "mGBA", "0.10.3", "a1b2c3"), "the host's core");
    net_service_lock(world.host);
    world.host->access.accept_pairing = false;
    net_access_set_beacon(&world.host->access, &beacon_address, 1);
    check(net_access_set_signal(&world.host->access, url.c_str(), stun.c_str()), "host signaling on");
    net_access_guest_open(&world.host->access, &link, 3, 0);
    net_access_guest_set_netplay(&world.host->access, &room);
    net_service_unlock(world.host);
    bool reachable = false;
    for (int i = 0; i < 2000 && !reachable; i++)
    {
        net_service_lock(world.host);
        reachable = net_access_beacon_status(&world.host->access) == NetBeaconStatus::registered &&
                    net_access_guest_ready(&world.host->access);
        net_service_unlock(world.host);
        pump(&world);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    check(reachable, "the room is on the beacon");

    Guest* a = join_guest(&world, "DESK", &link, &beacon_address, &room.core);
    Guest* b = join_guest(&world, "SOFA", &link, &beacon_address, &room.core);
    check(a->seat == 1 && b->seat == 2, "seats 1 and 2");
    NetClientServiceNetplay netplay;
    net_client_service_lock(b->service);
    net_client_service_netplay(b->service, &netplay);
    net_client_service_unlock(b->service);
    check(netplay.room && netplay.seat == 2 && netplay.core_ok && !netplay.unverified && netplay.info.seats == 3 &&
              std::strcmp(netplay.info.core.library_name, "mGBA") == 0,
          "a guest reads its room: seat, core taken, the host's core");
    check(wait_on(&world, &world.host_log, 1, true, 2000) && wait_on(&world, &world.host_log, 2, true, 2000),
          "the host's sink: seats 1 and 2 on");
    check(!log_on(&world.host_log, 3), "seat 3 isn't");
    check(wait_on(&world, &a->log, 0, true, 2000) && wait_on(&world, &b->log, 0, true, 2000),
          "each guest's sink: the host on");
    check(world.core_oks == 2, "netplay_core_ok still reaches the host's screens");

    // Guest -> host.
    check(send_text(&a->service->link, NET_GUEST_NETPLAY_HOST, "a to host"), "A sends to the host");
    check(wait_count(&world, &world.host_log, 1, 3000) && log_has(&world.host_log, 0, 1, "a to host"),
          "the host's core gets it, from 1");
    // Host -> guest.
    check(send_text(&world.host->link, 2, "host to b"), "the host sends to seat 2");
    check(wait_count(&world, &b->log, 1, 3000) && log_has(&b->log, 0, 0, "host to b"), "B gets it, from 0");
    // Guest -> guest, through the host.
    check(send_text(&a->service->link, 2, "a to b"), "A sends to seat 2");
    check(wait_count(&world, &b->log, 2, 3000) && log_has(&b->log, 1, 1, "a to b"), "B gets it, from 1");
    pump_for(&world, 150);
    check(log_count(&world.host_log) == 1 && log_count(&a->log) == 0, "nobody else got those");

    // Broadcasts: everyone but the sender.
    check(send_text(&a->service->link, NET_GUEST_NETPLAY_BROADCAST, "a to all"), "A broadcasts");
    check(wait_count(&world, &world.host_log, 2, 3000) && log_has(&world.host_log, 1, 1, "a to all"),
          "the host gets A's broadcast");
    check(wait_count(&world, &b->log, 3, 3000) && log_has(&b->log, 2, 1, "a to all"), "B gets A's broadcast");
    check(send_text(&world.host->link, NET_GUEST_NETPLAY_BROADCAST, "host to all"), "the host broadcasts");
    check(wait_count(&world, &a->log, 1, 3000) && log_has(&a->log, 0, 0, "host to all"), "A gets it");
    check(wait_count(&world, &b->log, 4, 3000) && log_has(&b->log, 3, 0, "host to all"), "B gets it");
    pump_for(&world, 150);
    check(log_count(&world.host_log) == 2 && log_count(&a->log) == 1 && log_count(&b->log) == 4,
          "no one gets its own broadcast");
    // The unreliable ones, routed the same (loopback loses none of so few).
    const uint8_t pads[4] = {'p', 'a', 'd', 's'};
    check(net_link_pipe_send_fast(&a->service->link, NET_GUEST_NETPLAY_BROADCAST, pads, 4), "A broadcasts a fast one");
    check(wait_count(&world, &world.host_log, 3, 3000) && log_has(&world.host_log, 2, 1, "pads"),
          "the host gets A's fast one, from 1");
    check(wait_count(&world, &b->log, 5, 3000) && log_has(&b->log, 4, 1, "pads"), "B gets it, from 1");
    check(net_link_pipe_send_fast(&world.host->link, 1, pads, 4), "the host sends A a fast one");
    check(wait_count(&world, &a->log, 2, 3000) && log_has(&a->log, 1, 0, "pads"), "A gets it, from 0");
    NetLinkPipeStats stats;
    net_link_pipe_stats(&world.host->link, &stats);
    check(stats.relayed == 3 && stats.delivered == 3 && stats.dropped == 0, "the host relayed A's three to B");

    // A leaves: off at the host and at A, B's packets to it go nowhere.
    net_client_service_lock(a->service);
    net_client_close(&a->service->client);
    net_client_service_unlock(a->service);
    check(wait_on(&world, &world.host_log, 1, false, 5000), "the host's sink: seat 1 off");
    check(log_on(&world.host_log, 2), "seat 2 still on");
    check(wait_on(&world, &a->log, 0, false, 2000), "A's sink: the host off");
    net_link_pipe_stats(&world.host->link, &stats);
    uint32_t unrouted = stats.unrouted;
    check(send_text(&b->service->link, 1, "b to a"), "B sends to seat 1");
    check(send_text(&b->service->link, NET_GUEST_NETPLAY_BROADCAST, "b to all"), "B broadcasts");
    check(wait_count(&world, &world.host_log, 4, 3000) && log_has(&world.host_log, 3, 2, "b to all"),
          "the host gets B's broadcast");
    pump_for(&world, 200);
    net_link_pipe_stats(&world.host->link, &stats);
    check(log_count(&a->log) == 2 && log_count(&world.host_log) == 4 && stats.unrouted == unrouted + 1,
          "B's packet to the empty seat went nowhere (counted)");
    check(send_text(&a->service->link, NET_GUEST_NETPLAY_HOST, "too late"), "A's outbox still takes a packet");
    pump_for(&world, 100);
    NetLinkPipeStats a_stats;
    net_link_pipe_stats(&a->service->link, &a_stats);
    check(a_stats.unrouted == 1 && log_count(&world.host_log) == 4, "but it goes nowhere once closed");

    for (size_t i = 0; i < world.guests.size(); i++)
    {
        net_client_service_stop(world.guests[i]->service);
        delete world.guests[i]->service;
        delete world.guests[i];
    }
    world.guests.clear();
    net_service_stop(world.host);
    delete world.host;
    net_keypair_wipe(&host_key);
    kill(beacon, SIGTERM);
    int status_code = 0;
    waitpid(beacon, &status_code, 0);
}

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        std::printf("FAIL usage: frontend_net_netplay_link_test <beacon binary> <scratch folder>\n");
        return 1;
    }
    host_fs_make_directories(argv[2]);
    net_init();
    test_netplay_link(argv[1], argv[2]);
    net_shutdown();
    return test_result("net netplay link");
}
