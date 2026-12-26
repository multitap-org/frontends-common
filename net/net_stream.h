#pragma once

// Remote play's stream (netcode milestone 6, part two), as pure functions:
// piccolo's shown frames (frame_delta.h) and their audio, split into packets
// under the MTU on the stream channel (unreliable, sequenced), and put back
// together on the client.
//
// Stream channel (host -> client), little-endian:
//
//   video  type 1 | frame u32 | flags u8 (bit 0 keyframe) | chunk u16 | chunks u16 | bytes...
//   audio  type 2 | frame u32 | rate mHz u32 | first u16 | count u16 | count x { left i16 | right i16 }
//   input  type 3 | frame u32 | input u32
//
// `input` goes just before a frame's chunks: the newest state of this
// device's pad (net_input.h's counter) the game had when it ran that frame.
// The device knows when it sent that state, so from there to showing the
// frame is the whole latency, the network both ways included, on its own
// clock alone (Andrés, 2026-12-19). Not sent to a device without a pad. A
// client that doesn't know it drops it.
//
// `frame` is piccolo's loop number (with run-ahead the picture is the shown
// one and the audio the real frame's: both carry the loop's number). A coded
// frame goes in chunks of at most NET_STREAM_CHUNK bytes; a frame whose
// chunks don't all arrive is lost, and so is every delta after it until a
// keyframe: the client asks for one (keyframe_request) and drops deltas
// meanwhile. Audio pieces stand alone (each plays as it comes; a lost one is
// a gap): `first` is the piece's first sample in its frame.
//
// Control (STREAM access):
//
//   client -> host  stream_start      flags u8 (bit 0 video, bit 1 audio)
//   client -> host  stream_stop
//   client -> host  keyframe_request
//   host -> client  stream_info       width u16 | height u16 | format u8 | aspect | fps | sample rate
//                                     (the three numbers as text: they're doubles in libretro)
//
// stream_info comes at the start and whenever the picture's size, aspect,
// format or timing changes.
//
//   client -> host  stream_tuning         delay mode u8 | delay ms u8 | run-ahead frames u8
//   host -> client  stream_tuning_result  delay mode u8 | delay ms u8 | run-ahead frames u8 | flags u8
//
// stream_tuning: how the host should run while this client streams, for
// lower latency (Andrés: the client's pacing choice). Only in the host's
// memory, for this stream: its settings aren't changed or saved (a crash
// mustn't leave them changed), nor what AUTO learned for the game locally.
// The result says what's applied now (with AUTO the delay comes down as the
// host learns: sent again whenever it changes); flags bit 0 = the delay
// waits for present (piccolo's frame delay works only that way: turned on in
// memory for the stream if needed). Run-ahead: 0 until the host has it.
//
//   client -> host  go_headless     on u8 (1 = take the game, 0 = give it back)
//   host -> client  headless_state  on u8 | yours u8 (1 = this device holds it)
//
// GO HEADLESS (Andrés, 2026-11-20): a streaming device takes the game; the
// console it plays leaves the host's screen while it keeps running for the
// stream. Each device takes its own and gives it back; once all are away the
// host's window goes too (its MINIMIZE TO TRAY; Andrés, 2026-12-25). The host
// sends headless_state to the asker and whenever it changes on its side (the
// tray, the device leaving or stopping its stream: then the game pauses).
// A go_headless the host can't do (no game, not streaming, its window sent
// away from there: on, not yours) is answered with the current state.
//
//   host -> client  stream_console  number u8 | short name | full name
//
// Which console the stream shows (Andrés, 2026-12-16: a piccoletto guest
// plays the link cable console of its own port): number 1 is the game's own
// console, 2.. the link cable's (GBA 2, GAME BOY ADVANCE 2: the names come
// from the host, which knows the system). Sent with stream_info at the start
// and whenever the peer's console changes (a PORT MANAGER move, a console
// starting or stopping); a new console's picture starts with a keyframe.
// A host that runs one console may send it or not: no stream_console means
// console 1. A client that doesn't know the type ignores it (control
// messages it doesn't read are dropped), so old clients keep working.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "frame_delta.h"

constexpr uint8_t NET_STREAM_START = 70;
constexpr uint8_t NET_STREAM_STOP = 71;
constexpr uint8_t NET_STREAM_KEYFRAME_REQUEST = 72;
constexpr uint8_t NET_STREAM_INFO = 73;
constexpr uint8_t NET_STREAM_TUNING = 74;
constexpr uint8_t NET_STREAM_TUNING_RESULT = 75;
constexpr uint8_t NET_STREAM_GO_HEADLESS = 76;
constexpr uint8_t NET_STREAM_HEADLESS_STATE = 77;
// 78 is NET_GUEST_PORT_MESSAGE (multitap-net's net_guest.h).
constexpr uint8_t NET_STREAM_CONSOLE = 79;
// console_offer (host -> a streaming device): the link cable console the
// device may start on its port (number | short name | full name; number 0 =
// none), sent when it changes. console_start (device -> host): start it
// (number); the host checks it's still the one offered.
constexpr uint8_t NET_STREAM_CONSOLE_OFFER = 80;
constexpr uint8_t NET_STREAM_CONSOLE_START = 81;
// stream_stats (host -> a streaming device), every second: what the host did
// with the frames the last second, for the device's STATS (Andrés,
// 2026-12-17: one look tells whether the host or the network is the limit).
// A client that doesn't know it drops it.
constexpr uint8_t NET_STREAM_STATS = 82;
// user_name (device -> host): the player's name, text; empty: none, the
// device's name stands for it. Sent with the stream's start and when it
// changes; guests too. Not checked: anybody may say any name. A host that
// doesn't know it drops it.
constexpr uint8_t NET_STREAM_USER_NAME = 83;
constexpr uint8_t NET_STREAM_MAX_DELAY_MS = 50;
constexpr uint8_t NET_STREAM_MAX_RUN_AHEAD = 4;

constexpr uint8_t NET_STREAM_VIDEO = 1;
constexpr uint8_t NET_STREAM_AUDIO = 2;
constexpr uint8_t NET_STREAM_INPUT = 3;
constexpr uint8_t NET_STREAM_WANT_VIDEO = 1;
constexpr uint8_t NET_STREAM_WANT_AUDIO = 2;

constexpr size_t   NET_STREAM_CHUNK = 1100;          // payload bytes per packet (under the MTU with every header)
constexpr size_t   NET_STREAM_VIDEO_HEADER = 10;
constexpr size_t   NET_STREAM_AUDIO_HEADER = 13;
constexpr size_t   NET_STREAM_INPUT_SIZE = 9;
constexpr uint32_t NET_STREAM_AUDIO_PIECE = 256;     // stereo samples per audio packet (1024 bytes)
constexpr uint32_t NET_STREAM_MAX_CHUNKS = 4096;     // a frame's chunks at most (4.5 MB)

struct NetStreamInfo
{
    uint32_t         width = 0;
    uint32_t         height = 0;
    FramePixelFormat format = FramePixelFormat::rgb565;
    double           aspect = 0.0;        // as the core's geometry says (0 = width / height)
    double           fps = 0.0;
    double           sample_rate = 0.0;
};

// stream_console's names are cut to this many bytes (on a UTF-8 boundary).
constexpr size_t NET_STREAM_CONSOLE_NAME_MAX = 64;

// The host's side of a stream, one second of it (stream_stats). Rates in
// hundredths of a frame a second, times in hundredths of a millisecond.
struct NetStreamHostStats
{
    uint32_t game_fps_100 = 0;    // frames the game handed over (its own rate while streamed)
    uint32_t coded_fps_100 = 0;   // frames coded
    uint32_t code_ms_100 = 0;     // the coding time, each (average)
    uint32_t code_max_ms_100 = 0; // the longest
    uint32_t replaced = 0;        // handed over before the last was coded (the host's thread fell behind)
    uint32_t held = 0;            // this device's frames not sent: waiting for a keyframe
    uint32_t too_big = 0;         // this device's frames over the chunks a frame may have
    uint32_t refused = 0;         // this device's packets the transport refused
    uint32_t sent_fps_100 = 0;    // frames sent to this device
    uint32_t kbps = 0;            // what went to this device
    uint32_t pending = 0;         // bytes WebRTC held for this device at most (0 on the LAN)
};

struct NetStreamConsole
{
    uint32_t    number = 1;    // 1 = the game's own console; 2.. the link cable's
    std::string short_name;    // GBA 2 ("" for console 1 alone: nothing to tell apart)
    std::string full_name;     // GAME BOY ADVANCE 2
};

enum class NetStreamDelay : uint8_t
{
    host = 0,     // whatever the host's settings say
    off = 1,
    automatic = 2,   // the host's AUTO search, for this stream (not saved)
    manual = 3,   // `delay_ms`
};
constexpr uint8_t NET_STREAM_DELAY_COUNT = 4;
constexpr uint8_t NET_STREAM_TUNING_WAITS_FOR_PRESENT = 1;

struct NetStreamTuning
{
    NetStreamDelay delay = NetStreamDelay::host;
    uint8_t        delay_ms = 0;     // manual: asked; result: in use now
    uint8_t        run_ahead = 0;    // frames
    uint8_t        flags = 0;        // result only
};

// --- control messages ---------------------------------------------------------

size_t net_stream_write_start(uint8_t* out, size_t capacity, uint8_t flags);
bool   net_stream_read_start(const uint8_t* data, size_t size, uint8_t* flags);
size_t net_stream_write_info(uint8_t* out, size_t capacity, const NetStreamInfo* info);
bool   net_stream_read_info(const uint8_t* data, size_t size, NetStreamInfo* info);
size_t net_stream_write_tuning(uint8_t* out, size_t capacity, uint8_t type, const NetStreamTuning* tuning);
// `type`: NET_STREAM_TUNING or NET_STREAM_TUNING_RESULT. Values come back capped.
bool   net_stream_read_tuning(const uint8_t* data, size_t size, uint8_t type, NetStreamTuning* tuning);
// stream_stop and keyframe_request are their type byte alone.
size_t net_stream_write_go_headless(uint8_t* out, size_t capacity, bool on);
bool   net_stream_read_go_headless(const uint8_t* data, size_t size, bool* on);
size_t net_stream_write_headless_state(uint8_t* out, size_t capacity, bool on, bool yours);
bool   net_stream_read_headless_state(const uint8_t* data, size_t size, bool* on, bool* yours);
size_t net_stream_write_console(uint8_t* out, size_t capacity, const NetStreamConsole* console);
// False on a damaged message or a number 0.
bool   net_stream_read_console(const uint8_t* data, size_t size, NetStreamConsole* console);
// The same fields; number 0 (nothing offered) allowed.
size_t net_stream_write_console_offer(uint8_t* out, size_t capacity, const NetStreamConsole* console);
bool   net_stream_read_console_offer(const uint8_t* data, size_t size, NetStreamConsole* console);
size_t net_stream_write_stats(uint8_t* out, size_t capacity, const NetStreamHostStats* stats);
// False on a damaged message. Fields a newer host adds after these are ignored.
bool   net_stream_read_stats(const uint8_t* data, size_t size, NetStreamHostStats* stats);
size_t net_stream_write_console_start(uint8_t* out, size_t capacity, uint32_t number);
// False on a damaged message or a number 0.
bool   net_stream_read_console_start(const uint8_t* data, size_t size, uint32_t* number);
// Both keep to NET_DEVICE_NAME_TYPED_MAX characters (device_name.h) and leave control characters out.
size_t net_stream_write_user_name(uint8_t* out, size_t capacity, const char* name);
// False on a damaged message.
bool   net_stream_read_user_name(const uint8_t* data, size_t size, std::string* name);

// --- sending ------------------------------------------------------------------

// How many packets a coded frame of `size` bytes takes.
uint32_t net_stream_chunk_count(size_t size);

// Chunk `chunk` of a coded frame as a stream packet into `out`
// (NET_STREAM_VIDEO_HEADER + NET_STREAM_CHUNK bytes). Returns its size.
size_t net_stream_write_video(uint8_t* out, size_t capacity, uint32_t frame, bool keyframe, const uint8_t* coded,
                              size_t coded_size, uint32_t chunk);

// An audio piece: samples [first, first + count) of a frame's (stereo pairs),
// count at most NET_STREAM_AUDIO_PIECE. Returns its size.
size_t net_stream_write_audio(uint8_t* out, size_t capacity, uint32_t frame, double sample_rate,
                              const int16_t* samples, uint32_t first, uint32_t count);

// The pad state a frame was run with. Returns its size.
size_t net_stream_write_input(uint8_t* out, size_t capacity, uint32_t frame, uint32_t input);

// --- receiving ----------------------------------------------------------------

// False unless it's exactly an input packet.
bool net_stream_read_input(const uint8_t* data, size_t size, uint32_t* frame, uint32_t* input);

struct NetStreamAudio
{
    uint32_t       frame = 0;
    double         sample_rate = 0.0;
    uint32_t       first = 0;
    uint32_t       count = 0;
    const int16_t* samples = nullptr;   // count stereo pairs; valid until the next call
};

// An audio packet. (Samples are copied into `storage`.)
bool net_stream_read_audio(const uint8_t* data, size_t size, NetStreamAudio* audio, std::vector<int16_t>* storage);

struct NetStreamReceiver
{
    FrameDeltaDecoder    decoder;
    // The frame being put together.
    bool                 assembling = false;
    uint32_t             frame = 0;
    bool                 keyframe = false;
    uint32_t             chunks = 0;
    uint32_t             received = 0;
    std::vector<uint8_t> have;          // per chunk: arrived
    std::vector<uint8_t> coded;         // chunks * NET_STREAM_CHUNK
    size_t               coded_size = 0;
    // Since a frame was lost, only a keyframe helps.
    bool                 need_keyframe = true;   // until the first keyframe
    bool                 asked = false;          // a keyframe_request is owed (net_stream_receive set it)
    uint32_t             last_shown = 0;         // the newest frame decoded
    uint32_t             shown = 0;              // frames decoded
    uint32_t             lost = 0;               // frames that didn't all arrive, or were deltas without their frame
};

enum class NetStreamResult
{
    nothing,   // not a video packet, or one that leaves the frame incomplete
    frame,     // a whole frame arrived and decoded: receiver->decoder.frame is the picture
    lost,      // a frame was lost (or a delta was useless): ask for a keyframe (`asked` is set)
};

// A video packet from the stream channel.
NetStreamResult net_stream_receive_video(NetStreamReceiver* receiver, const uint8_t* data, size_t size);
