// net_probe: the network from the command line, without a frontend: discovery,
// pairing, the beacon, pads, settings, remote play, piccolo-share. piccolino's
// end-to-end test uses it as its client.
//
//   net_probe [--port N] [--seconds S]          ask the LAN who's there (broadcast)
//   net_probe [--port N] --at ADDRESS           ask one machine
//   net_probe [--port N] --listen NAME          be a host: answer discovery; a
//                                               pairing request prints the code
//                                               to type on the other device
//                                               (and grants --give)
//   --pairing-code  with --listen: GENERATE PAIRING CODE: show a code and wait
//               for the device that types it, on this network and (with
//               --beacon) in its slot's room; it gets --give
//   net_probe [--port N] --pair ADDRESS         pair: the host pops up a code;
//                                               type it here (stdin, or --code)
//   net_probe --pair internet --code CODE --beacon SERVER
//                                               pair with the code a host shows
//                                               (GENERATE PAIRING CODE there)
//   --role CAPS what this device uses (default share,settings): gamepad,
//               stream, settings, share, comma separated
//   --give CAPS what the other device may use here (a host's grant; a
//               client's grant once paired; default nothing)
//   --code CODE with --pair: the code, instead of asking on stdin
//   net_probe [--port N] --connect ADDRESS      connect as an already paired
//                                               device, send a message on
//                                               each channel
//   --pad       with --connect / --pair: once in, act as a gamepad for
//               --seconds: START (joins a port), then the d-pad, A and the
//               left stick in turn, 60 states a second
//   --cores     with --connect: list the host's cores (needs the SETTINGS capability)
//   --list PATH with --connect: list a folder of the host's game folders
//               ("" = the game folders themselves; net_content.h)
//   --load CORE PATH  with --connect: start a game ("" = the core alone)
//   (what the host runs is printed whenever it says: at connection and on changes)
//   --settings  with --connect: the host's settings, page by page (SETTINGS capability)
//   --set LAYER KEY VALUE  with --connect: change one (LAYER global, core or game;
//               VALUE "-" = reset that layer)
//   --actions   with --connect: what this device may trigger
//   --action KEY  with --connect: trigger it (a hold action is held for a second)
//   --lang CODE the language to ask for (default "en")
//   --retropad  like --pad, but RetroPad states (net_input type 2: START, then
//               RIGHT, B, the left stick), as an app that maps its controls itself
//   --controllers  with --connect: what the core expects on each port
//   --port-device PAD DEVICE  with --connect: change the device on the port
//               this device's PAD plays on (DEVICE: a RETRO_DEVICE_* number)
//   --ping      with --connect: the connection's round trip, jitter and loss, each second
//   --speedtest with --connect: rising rates down (host -> us) then up, one second
//               each, until the loss passes 2% (needs the STREAM capability)
//   --watch     with --connect: remote play: receive the stream (video and
//               audio), decode it, print frames / Mbit/s / losses each second
//               (needs the STREAM capability; a game must be running on the host)
//   --save FILE with --watch: write the last frame shown as a PPM picture
//   --tuning T  with --watch: ask for a frame delay while streaming: host, off,
//               auto or a number of ms (stream_tuning; prints what's applied)
//   --headless  with --watch: GO HEADLESS once the stream runs (the host's
//               window goes away, the game keeps running for us); prints
//               headless_state. Leaving gives it back (the host pauses).
//   --run-ahead N  with --watch: run-ahead frames in the stream's tuning
//               (applies when --tuning isn't "host")
//   --drop P    with --watch: throw away P% of the stream's packets (a bad
//               network, to see keyframe requests and recovery)
//   --devices   with --connect: who plays on the host's ports, and each change
//               (SETTINGS capability)
//   --device-port C D P  with --connect: a second in, move controller C (device
//               D, from --devices) to port P (1-4, 0 = on none)
//   --unpair    with --connect: once in, unpair (the host forgets us too)
//   --beacon SERVER  across the internet (net_beacon.h): with --listen, register
//               the paired devices with that beacon and show its status; with
//               --connect #N, meet paired host N (in our list) through it
//               ("beacon.get-piccolo.app", "host:port", "[v6]:port"); UDP first,
//               then WebRTC through its signaling (wss://<name>/signal, or a
//               full ws:// / wss:// URL given as SERVER is used for signaling)
//   --forget N  forget paired host N (0 = the first) here only, without connecting
//   --dir DIR   where net_probe keeps its device key and paired devices
//               (net_probe_identity.cfg, net_probe_devices.cfg; default ".")
//
// piccolo-share (net_share.h; needs the SHARE capability), with --connect / --pair,
// through net_share_link as piccolo's SHARE does; --seconds is the time
// limit (at least 30):
//   --share-list PATH   list a folder of the host's shared folders ("" = the
//                       shared folders themselves: game folders, SAVES, STATES,
//                       SCREENSHOTS)
//   --share-get PATH    copy the host's file PATH into --share-dir
//   --share-put NAME PATH  copy the file NAME of --share-dir to the host's PATH
//                       ("ROMS/gba/Game.gba"; missing folders are made there)
//   --share-replace     a get or put may replace another file with that name
//   --share-dir DIR     our side's one shared folder (default --dir)
//   --share-host NAME   be a piccolo-share host instead (net_service, as
//                       piccolo runs it): --share-dir as its game folder,
//                       --share-saves DIR / --share-states DIR /
//                       --share-screenshots DIR, pairing open (it prints each
//                       request's code), every device that connects given
//                       everything (a test tool: never on a network you don't
//                       trust). Ctrl+C stops
//
// A piccolo with networking on is a host like --listen: --pair asks for the
// code its pairing pop-up shows.

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "host_fs.h"
#include "host_log.h"
#include "net_access.h"
#include "net_client.h"
#include "net_content.h"
#include "net_link.h"
#include "net_build.h"
#include "net_service.h"
#include "net_settings.h"
#include "net_share_link.h"
#include "net_speed.h"
#include "net_stream.h"
#include "net_session.h"
#include "input_devices.h"
#include "net_input.h"
#include "net_trust.h"
#include "net_probe.h"

static void usage()
{
    std::printf("usage: net_probe [--port N] [--seconds S] [--dir DIR]\n"
                "                 [--at ADDRESS | --listen NAME [--pairing-code] | --pair ADDRESS [--code CODE] |\n"
                "                  --pair internet --code CODE | --connect ADDRESS | --connect #N]\n"
                "                 [--role CAPS] [--give CAPS]\n"
                "                 [--beacon SERVER]\n"
                "                 [--pad | --cores | --list PATH | --load CORE PATH]\n");
}

int main(int argc, char** argv)
{
    uint16_t port = NET_DEFAULT_PORT;
    double seconds = 1.0;
    const char* at = nullptr;
    const char* listen = nullptr;
    const char* beacon = nullptr;
    const char* connect = nullptr;
    const char* pair_code = nullptr;
    std::string dir = ".";
    bool pad = false;
    bool retropad = false;
    bool ping = false;
    bool speedtest = false;
    WatchProbe watch;   // a few vectors: fine here
    int forget = -1;
    ContentProbe content;
    ShareProbe share;
    const char* share_host = nullptr;
    for (int i = 1; i < argc; i++)
    {
        bool has_value = i + 1 < argc;
        if (std::strcmp(argv[i], "--port") == 0 && has_value)
        {
            port = static_cast<uint16_t>(std::atoi(argv[++i]));
        }
        else if (std::strcmp(argv[i], "--seconds") == 0 && has_value)
        {
            seconds = std::atof(argv[++i]);
        }
        else if (std::strcmp(argv[i], "--at") == 0 && has_value)
        {
            at = argv[++i];
        }
        else if (std::strcmp(argv[i], "--pair") == 0 && i + 1 < argc)
        {
            connect = argv[++i];
            pair_code = "";   // pairing: the code comes from the host's screen (--code or stdin)
        }
        else if (std::strcmp(argv[i], "--code") == 0 && i + 1 < argc)
        {
            net_probe_typed_code = argv[++i];
        }
        else if (std::strcmp(argv[i], "--pairing-code") == 0)
        {
            net_probe_show_pairing_code = true;
        }
        else if ((std::strcmp(argv[i], "--role") == 0 || std::strcmp(argv[i], "--give") == 0) && i + 1 < argc)
        {
            NetCaps* caps = std::strcmp(argv[i], "--role") == 0 ? &net_probe_role_uses : &net_probe_give;
            if (!net_caps_parse(argv[++i], caps))
            {
                std::printf("%s: gamepad, stream, settings, share (comma separated)\n", argv[i - 1]);
                return 1;
            }
        }
        else if (std::strcmp(argv[i], "--pad") == 0)
        {
            pad = true;
        }
        else if (std::strcmp(argv[i], "--cores") == 0)
        {
            content.ask = ContentAsk::cores;
        }
        else if (std::strcmp(argv[i], "--list") == 0 && has_value)
        {
            content.ask = ContentAsk::list;
            content.path = argv[++i];
        }
        else if (std::strcmp(argv[i], "--load") == 0 && i + 2 < argc)
        {
            content.ask = ContentAsk::load;
            content.core = argv[++i];
            content.path = argv[++i];
        }
        else if (std::strcmp(argv[i], "--retropad") == 0)
        {
            pad = true;
            retropad = true;
        }
        else if (std::strcmp(argv[i], "--controllers") == 0)
        {
            content.ask = ContentAsk::controllers;
        }
        else if (std::strcmp(argv[i], "--port-device") == 0 && i + 2 < argc)
        {
            content.ask = ContentAsk::port_device;
            content.pad_index = static_cast<uint32_t>(std::atoi(argv[++i]));
            content.device = static_cast<uint32_t>(std::atoi(argv[++i]));
        }
        else if (std::strcmp(argv[i], "--watch") == 0)
        {
            watch.on = true;
        }
        else if (std::strcmp(argv[i], "--headless") == 0)
        {
            watch.headless = true;
        }
        else if (std::strcmp(argv[i], "--tuning") == 0 && has_value)
        {
            const char* value = argv[++i];
            watch.tuning = true;
            if (std::strcmp(value, "host") == 0)
            {
                watch.tuning_asked.delay = NetStreamDelay::host;
            }
            else if (std::strcmp(value, "off") == 0)
            {
                watch.tuning_asked.delay = NetStreamDelay::off;
            }
            else if (std::strcmp(value, "auto") == 0)
            {
                watch.tuning_asked.delay = NetStreamDelay::automatic;
            }
            else
            {
                watch.tuning_asked.delay = NetStreamDelay::manual;
                watch.tuning_asked.delay_ms = static_cast<uint8_t>(std::atoi(value));
            }
        }
        else if (std::strcmp(argv[i], "--run-ahead") == 0 && has_value)
        {
            watch.tuning = true;
            watch.tuning_asked.run_ahead = static_cast<uint8_t>(std::atoi(argv[++i]));
        }
        else if (std::strcmp(argv[i], "--drop") == 0 && has_value)
        {
            watch.drop_percent = static_cast<uint32_t>(std::atoi(argv[++i]));
        }
        else if (std::strcmp(argv[i], "--save") == 0 && has_value)
        {
            watch.save = argv[++i];
        }
        else if (std::strcmp(argv[i], "--ping") == 0)
        {
            ping = true;
        }
        else if (std::strcmp(argv[i], "--speedtest") == 0)
        {
            speedtest = true;
        }
        else if (std::strcmp(argv[i], "--devices") == 0)
        {
            content.ask = ContentAsk::devices;
        }
        else if (std::strcmp(argv[i], "--device-port") == 0 && i + 3 < argc)
        {
            content.ask = ContentAsk::device_port;
            content.controller = static_cast<uint32_t>(std::atoi(argv[++i]));
            content.device = static_cast<uint32_t>(std::atoi(argv[++i]));
            content.port = std::atoi(argv[++i]);
        }
        else if (std::strcmp(argv[i], "--unpair") == 0)
        {
            content.ask = ContentAsk::unpair;
        }
        else if (std::strcmp(argv[i], "--forget") == 0 && has_value)
        {
            forget = std::atoi(argv[++i]);
        }
        else if (std::strcmp(argv[i], "--settings") == 0)
        {
            content.ask = ContentAsk::settings;
        }
        else if (std::strcmp(argv[i], "--set") == 0 && i + 3 < argc)
        {
            content.ask = ContentAsk::set;
            content.layer = argv[++i];
            content.key = argv[++i];
            content.value = argv[++i];
        }
        else if (std::strcmp(argv[i], "--actions") == 0)
        {
            content.ask = ContentAsk::actions;
        }
        else if (std::strcmp(argv[i], "--action") == 0 && has_value)
        {
            content.ask = ContentAsk::action;
            content.key = argv[++i];
        }
        else if (std::strcmp(argv[i], "--lang") == 0 && has_value)
        {
            content.language = argv[++i];
        }
        else if (std::strcmp(argv[i], "--dir") == 0 && has_value)
        {
            dir = argv[++i];
        }
        else if (std::strcmp(argv[i], "--connect") == 0 && has_value)
        {
            connect = argv[++i];
        }
        else if (std::strcmp(argv[i], "--listen") == 0 && has_value)
        {
            listen = argv[++i];
        }
        else if (std::strcmp(argv[i], "--beacon") == 0 && has_value)
        {
            beacon = argv[++i];
        }
        else if (std::strcmp(argv[i], "--share-list") == 0 && has_value)
        {
            share.active = true;
            share.list = true;
            share.list_path = argv[++i];
        }
        else if (std::strcmp(argv[i], "--share-get") == 0 && has_value)
        {
            share.active = true;
            share.get = argv[++i];
        }
        else if (std::strcmp(argv[i], "--share-put") == 0 && i + 2 < argc)
        {
            share.active = true;
            share.put_name = argv[++i];
            share.put_path = argv[++i];
        }
        else if (std::strcmp(argv[i], "--share-replace") == 0)
        {
            share.replace = true;
        }
        else if (std::strcmp(argv[i], "--share-dir") == 0 && has_value)
        {
            share.dir = argv[++i];
        }
        else if (std::strcmp(argv[i], "--share-saves") == 0 && has_value)
        {
            share.saves = argv[++i];
        }
        else if (std::strcmp(argv[i], "--share-states") == 0 && has_value)
        {
            share.states = argv[++i];
        }
        else if (std::strcmp(argv[i], "--share-screenshots") == 0 && has_value)
        {
            share.screenshots = argv[++i];
        }
        else if (std::strcmp(argv[i], "--share-host") == 0 && has_value)
        {
            share_host = argv[++i];
        }
        else
        {
            usage();
            return 1;
        }
    }
    if (!net_init())
    {
        return 1;
    }
    if (forget >= 0)
    {
        // Only our list: nothing is sent (the offline case of unpairing).
        NetKeypair identity;
        NetClient* client = new NetClient();
        std::string devices = dir + "/net_probe_devices.cfg";
        NetDeviceInfo info = net_probe_info("NET PROBE");
        bool ok = net_probe_load_identity(&dir, &identity) && net_client_create(client, &identity, &info, devices.c_str()) &&
                  net_client_unpair(client, static_cast<uint32_t>(forget));
        std::printf(ok ? "forgotten here\n" : "no such host\n");
        net_client_destroy(client);
        delete client;
        net_shutdown();
        return ok ? 0 : 1;
    }
    int result = 0;
    if (share_host != nullptr)
    {
        result = net_probe_run_share_host(port, share_host, &dir, &share);
    }
    else if (listen != nullptr)
    {
        result = net_probe_run_listener(port, listen, &dir, beacon);
    }
    else if (connect != nullptr && share.active)
    {
        result = net_probe_run_share(port, seconds < 30.0 ? 30.0 : seconds, connect, pair_code, &dir, &share);
    }
    else if (connect != nullptr)
    {
        result = net_probe_run_client(port, seconds < 3.0 ? 3.0 : seconds, connect, pair_code, &dir, pad, retropad, &content, ping, speedtest, &watch, beacon);
    }
    else
    {
        result = net_probe_run_probe(port, seconds, at);
    }
    net_shutdown();
    return result;
}
