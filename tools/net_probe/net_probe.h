#pragma once

// net_probe's parts (net_probe.cpp is main and the usage; the files beside it
// hold one family of commands each): the state main fills and the run_*
// functions use, the pairing options, and what the parts share.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "frame_delta.h"
#include "net_access.h"
#include "net_client.h"
#include "net_content.h"
#include "net_link.h"
#include "net_session.h"
#include "net_settings.h"
#include "net_share_link.h"
#include "net_speed.h"
#include "net_stream.h"
#include "net_trust.h"

// --- what each command keeps while it runs -----------------------------------

struct SpeedProbe
{
    bool              on = false;
    bool              waiting = false;   // a request is out, its report not in yet
    NetSpeedDirection direction = NetSpeedDirection::down;
    uint32_t          step = 0;          // into SPEED_RATES_KBPS
    uint32_t          next_id = 1;
    NetSpeedReceiver  receiver;          // down
    NetSpeedSender    sender;            // up
    bool              done = false;
};

// --watch: the stream, decoded, and what it took.
struct WatchProbe
{
    bool              on = false;
    const char*       save = nullptr;
    NetStreamReceiver receiver;
    NetStreamInfo     info;
    bool              has_info = false;
    uint64_t          bytes = 0;            // this second's stream payload
    uint64_t          total_bytes = 0;
    uint32_t          frames = 0;           // this second's
    uint32_t          audio_samples = 0;    // this second's (stereo pairs)
    uint32_t          keyframe_requests = 0;
    double            last_request = 0.0;
    uint32_t          drop_percent = 0;
    bool              tuning = false;
    NetStreamTuning   tuning_asked;
    bool              headless = false;      // --headless
    bool              headless_sent = false;
    uint32_t          random = 1;
    uint32_t          dropped = 0;
    std::vector<int16_t> audio_storage;
};

// --cores / --list / --load: one request, its pages printed as they come.
enum class ContentAsk
{
    none,
    cores,
    list,
    load,
    settings,
    set,
    actions,
    action,
    controllers,
    port_device,
    unpair,
    devices,
    device_port,
};

struct ContentProbe
{
    ContentAsk  ask = ContentAsk::none;
    const char* path = "";
    const char* core = "";
    const char* layer = "global";
    const char* key = "";
    const char* value = "";
    const char* language = "en";
    uint32_t    pad_index = 0;
    uint32_t    device = 0;
    uint32_t    controller = 0;
    int32_t     port = 0;
    uint32_t    received = 0;
};

// piccolo-share (--share-*, --get, --put...).
struct ShareProbe
{
    bool        active = false;
    bool        list = false;
    std::string list_path;
    std::string get;          // the host's file
    std::string put_name;     // ours, in `dir`
    std::string put_path;     // where on the host
    bool        replace = false;
    std::string dir;          // "" = --dir
    std::string saves;        // --share-host: its SAVES / STATES / SCREENSHOTS ("" = none)
    std::string states;
    std::string screenshots;
};

// --- pairing options (net_probe_common.cpp; main fills them) -------------------

extern NetCaps     net_probe_role_uses;
extern NetCaps     net_probe_give;
extern bool        net_probe_show_pairing_code;
extern const char* net_probe_typed_code;

// --- shared by every part (net_probe_common.cpp) -------------------------------

void net_probe_print_key(const char* what, const uint8_t* key);
void net_probe_print_message(NetChannel channel, const uint8_t* data, size_t size);
bool net_probe_load_identity(const std::string* dir, NetKeypair* identity);
std::string net_probe_caps_text(NetCaps caps);
NetDeviceInfo net_probe_info(const char* name);
bool net_probe_read_code(const char* host_name, char* out, size_t capacity);
const char* net_probe_refusal_text(NetClientRefusal refusal);

// --- the commands, one family per file ----------------------------------------

// net_probe_discover.cpp
int net_probe_run_probe(uint16_t port, double seconds, const char* at);

// net_probe_host.cpp
int net_probe_run_listener(uint16_t port, const char* name, const std::string* dir, const char* beacon);
int net_probe_run_share_host(uint16_t port, const char* name, const std::string* dir, const ShareProbe* share);

// net_probe_client.cpp
int net_probe_run_client(uint16_t port, double seconds, const char* at, const char* code, const std::string* dir,
                         bool pad, bool retropad, ContentProbe* content, bool ping, bool speedtest, WatchProbe* watch,
                         const char* beacon);

// net_probe_speed.cpp
void net_probe_speed_next(NetClient* client, SpeedProbe* speed);
void net_probe_speed_report(NetClient* client, SpeedProbe* speed, const NetSpeedReport* report);

// net_probe_watch.cpp
void net_probe_watch_packet(NetClient* client, WatchProbe* watch, const uint8_t* data, size_t size);
void net_probe_watch_save(const WatchProbe* watch);

// net_probe_content.cpp
void net_probe_content_send(NetClient* client, ContentProbe* probe);
bool net_probe_content_receive(NetClient* client, ContentProbe* probe, const uint8_t* data, size_t size);

// net_probe_share.cpp
int net_probe_run_share(uint16_t port, double seconds, const char* at, const char* code, const std::string* dir,
                        const ShareProbe* share);
