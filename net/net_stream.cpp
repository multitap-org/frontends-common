// Remote play's wire format (the packets) and the receiver that puts a frame back together (net_stream.h).

#include "net_stream.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "device_name.h"
#include "net_wire.h"

// ---------------------------------------------------------------------------
// Control
// ---------------------------------------------------------------------------

size_t net_stream_write_start(uint8_t* out, size_t capacity, uint8_t flags)
{
    if (capacity < 2)
    {
        return 0;
    }
    out[0] = NET_STREAM_START;
    out[1] = flags;
    return 2;
}

bool net_stream_read_start(const uint8_t* data, size_t size, uint8_t* flags)
{
    if (size != 2 || data[0] != NET_STREAM_START || data[1] > 3)
    {
        return false;
    }
    *flags = data[1];
    return true;
}

size_t net_stream_write_go_headless(uint8_t* out, size_t capacity, bool on)
{
    if (capacity < 2)
    {
        return 0;
    }
    out[0] = NET_STREAM_GO_HEADLESS;
    out[1] = on ? 1 : 0;
    return 2;
}

bool net_stream_read_go_headless(const uint8_t* data, size_t size, bool* on)
{
    if (size != 2 || data[0] != NET_STREAM_GO_HEADLESS || data[1] > 1)
    {
        return false;
    }
    *on = data[1] == 1;
    return true;
}

size_t net_stream_write_headless_state(uint8_t* out, size_t capacity, bool on, bool yours)
{
    if (capacity < 3)
    {
        return 0;
    }
    out[0] = NET_STREAM_HEADLESS_STATE;
    out[1] = on ? 1 : 0;
    out[2] = yours ? 1 : 0;
    return 3;
}

bool net_stream_read_headless_state(const uint8_t* data, size_t size, bool* on, bool* yours)
{
    if (size != 3 || data[0] != NET_STREAM_HEADLESS_STATE || data[1] > 1 || data[2] > 1)
    {
        return false;
    }
    *on = data[1] == 1;
    *yours = data[2] == 1;
    return true;
}

// stream_stats: the type, a count of fields, then each field 4 bytes (little
// endian), so a newer host may add fields at the end.
static constexpr uint32_t STATS_FIELDS = 11;

static void stats_fields(const NetStreamHostStats* stats, uint32_t* fields)
{
    fields[0] = stats->game_fps_100;
    fields[1] = stats->coded_fps_100;
    fields[2] = stats->code_ms_100;
    fields[3] = stats->code_max_ms_100;
    fields[4] = stats->replaced;
    fields[5] = stats->held;
    fields[6] = stats->too_big;
    fields[7] = stats->refused;
    fields[8] = stats->sent_fps_100;
    fields[9] = stats->kbps;
    fields[10] = stats->pending;
}

size_t net_stream_write_stats(uint8_t* out, size_t capacity, const NetStreamHostStats* stats)
{
    size_t size = 2 + STATS_FIELDS * 4;
    if (capacity < size)
    {
        return 0;
    }
    uint32_t fields[STATS_FIELDS];
    stats_fields(stats, fields);
    out[0] = NET_STREAM_STATS;
    out[1] = static_cast<uint8_t>(STATS_FIELDS);
    for (uint32_t i = 0; i < STATS_FIELDS; i++)
    {
        for (uint32_t b = 0; b < 4; b++)
        {
            out[2 + i * 4 + b] = static_cast<uint8_t>(fields[i] >> (8 * b));
        }
    }
    return size;
}

bool net_stream_read_stats(const uint8_t* data, size_t size, NetStreamHostStats* stats)
{
    if (size < 2 || data[0] != NET_STREAM_STATS || data[1] < STATS_FIELDS || size != 2 + static_cast<size_t>(data[1]) * 4)
    {
        return false;
    }
    uint32_t fields[STATS_FIELDS];
    for (uint32_t i = 0; i < STATS_FIELDS; i++)
    {
        fields[i] = 0;
        for (uint32_t b = 0; b < 4; b++)
        {
            fields[i] |= static_cast<uint32_t>(data[2 + i * 4 + b]) << (8 * b);
        }
    }
    *stats = NetStreamHostStats{};
    stats->game_fps_100 = fields[0];
    stats->coded_fps_100 = fields[1];
    stats->code_ms_100 = fields[2];
    stats->code_max_ms_100 = fields[3];
    stats->replaced = fields[4];
    stats->held = fields[5];
    stats->too_big = fields[6];
    stats->refused = fields[7];
    stats->sent_fps_100 = fields[8];
    stats->kbps = fields[9];
    stats->pending = fields[10];
    return true;
}

static void put_double(NetWriter* writer, double value)
{
    char text[40];
    std::snprintf(text, sizeof(text), "%.9g", value);
    net_wire_put_text(writer, text, std::strlen(text));
}

static double get_double(NetReader* reader)
{
    std::string text;
    net_wire_get_text(reader, &text);
    return std::strtod(text.c_str(), nullptr);
}

size_t net_stream_write_info(uint8_t* out, size_t capacity, const NetStreamInfo* info)
{
    NetWriter writer = {out, capacity, 0, true};
    net_wire_put_u8(&writer, NET_STREAM_INFO);
    net_wire_put_u16(&writer, static_cast<uint16_t>(info->width));
    net_wire_put_u16(&writer, static_cast<uint16_t>(info->height));
    net_wire_put_u8(&writer, static_cast<uint8_t>(info->format));
    put_double(&writer, info->aspect);
    put_double(&writer, info->fps);
    put_double(&writer, info->sample_rate);
    return writer.ok ? writer.size : 0;
}

bool net_stream_read_info(const uint8_t* data, size_t size, NetStreamInfo* info)
{
    NetReader reader;
    reader.data = data;
    reader.size = size;
    if (net_wire_get_u8(&reader) != NET_STREAM_INFO)
    {
        return false;
    }
    info->width = net_wire_get_u16(&reader);
    info->height = net_wire_get_u16(&reader);
    uint8_t format = net_wire_get_u8(&reader);
    info->aspect = get_double(&reader);
    info->fps = get_double(&reader);
    info->sample_rate = get_double(&reader);
    if (!net_wire_done(&reader) || format >= FRAME_PIXEL_FORMAT_COUNT)
    {
        return false;
    }
    info->format = static_cast<FramePixelFormat>(format);
    return true;
}

static void put_name(NetWriter* writer, const std::string* name)
{
    size_t length = net_wire_utf8_cut(name->c_str(), name->size(), NET_STREAM_CONSOLE_NAME_MAX);
    net_wire_put_text(writer, name->c_str(), length);
}

// stream_console and console_offer: type | number | short name | full name.
static size_t write_console(uint8_t* out, size_t capacity, uint8_t type, const NetStreamConsole* console)
{
    if (console->number > 255)
    {
        return 0;
    }
    NetWriter writer = {out, capacity, 0, true};
    net_wire_put_u8(&writer, type);
    net_wire_put_u8(&writer, static_cast<uint8_t>(console->number));
    put_name(&writer, &console->short_name);
    put_name(&writer, &console->full_name);
    return writer.ok ? writer.size : 0;
}

static bool read_console(const uint8_t* data, size_t size, uint8_t type, NetStreamConsole* console)
{
    NetReader reader;
    reader.data = data;
    reader.size = size;
    if (net_wire_get_u8(&reader) != type)
    {
        return false;
    }
    NetStreamConsole read;
    read.number = net_wire_get_u8(&reader);
    net_wire_get_text(&reader, &read.short_name);
    net_wire_get_text(&reader, &read.full_name);
    if (!net_wire_done(&reader) || read.short_name.size() > NET_STREAM_CONSOLE_NAME_MAX ||
        read.full_name.size() > NET_STREAM_CONSOLE_NAME_MAX)
    {
        return false;
    }
    *console = read;
    return true;
}

size_t net_stream_write_console(uint8_t* out, size_t capacity, const NetStreamConsole* console)
{
    return console->number == 0 ? 0 : write_console(out, capacity, NET_STREAM_CONSOLE, console);
}

bool net_stream_read_console(const uint8_t* data, size_t size, NetStreamConsole* console)
{
    NetStreamConsole read;
    if (!read_console(data, size, NET_STREAM_CONSOLE, &read) || read.number == 0)
    {
        return false;
    }
    *console = read;
    return true;
}

size_t net_stream_write_console_offer(uint8_t* out, size_t capacity, const NetStreamConsole* console)
{
    return write_console(out, capacity, NET_STREAM_CONSOLE_OFFER, console);
}

bool net_stream_read_console_offer(const uint8_t* data, size_t size, NetStreamConsole* console)
{
    return read_console(data, size, NET_STREAM_CONSOLE_OFFER, console);
}

size_t net_stream_write_console_start(uint8_t* out, size_t capacity, uint32_t number)
{
    if (number == 0 || number > 255 || capacity < 2)
    {
        return 0;
    }
    out[0] = NET_STREAM_CONSOLE_START;
    out[1] = static_cast<uint8_t>(number);
    return 2;
}

bool net_stream_read_console_start(const uint8_t* data, size_t size, uint32_t* number)
{
    if (size != 2 || data[0] != NET_STREAM_CONSOLE_START || data[1] == 0)
    {
        return false;
    }
    *number = data[1];
    return true;
}

// A user name as it is kept and shown: no control characters, at most NET_DEVICE_NAME_TYPED_MAX characters.
static std::string clean_user_name(const char* name)
{
    std::string clean;
    for (const char* c = name; *c != '\0'; c++)
    {
        uint8_t byte = static_cast<uint8_t>(*c);
        if (byte >= 0x20 && byte != 0x7F)
        {
            clean.push_back(*c);
        }
    }
    clean.resize(net_device_name_fit(clean.c_str(), NET_DEVICE_NAME_TYPED_MAX));
    return clean;
}

size_t net_stream_write_user_name(uint8_t* out, size_t capacity, const char* name)
{
    std::string clean = clean_user_name(name);
    NetWriter writer = {out, capacity, 0, true};
    net_wire_put_u8(&writer, NET_STREAM_USER_NAME);
    net_wire_put_text(&writer, clean.c_str(), clean.size());
    return writer.ok ? writer.size : 0;
}

bool net_stream_read_user_name(const uint8_t* data, size_t size, std::string* name)
{
    NetReader reader;
    reader.data = data;
    reader.size = size;
    if (net_wire_get_u8(&reader) != NET_STREAM_USER_NAME)
    {
        return false;
    }
    std::string text;
    net_wire_get_text(&reader, &text);
    if (!net_wire_done(&reader))
    {
        return false;
    }
    *name = clean_user_name(text.c_str());
    return true;
}

size_t net_stream_write_tuning(uint8_t* out, size_t capacity, uint8_t type, const NetStreamTuning* tuning)
{
    if (capacity < 5)
    {
        return 0;
    }
    out[0] = type;
    out[1] = static_cast<uint8_t>(tuning->delay);
    out[2] = tuning->delay_ms;
    out[3] = tuning->run_ahead;
    out[4] = tuning->flags;
    return type == NET_STREAM_TUNING ? 4 : 5;
}

bool net_stream_read_tuning(const uint8_t* data, size_t size, uint8_t type, NetStreamTuning* tuning)
{
    size_t expected = type == NET_STREAM_TUNING ? 4 : 5;
    if (size != expected || data[0] != type || data[1] >= NET_STREAM_DELAY_COUNT)
    {
        return false;
    }
    tuning->delay = static_cast<NetStreamDelay>(data[1]);
    tuning->delay_ms = data[2] < NET_STREAM_MAX_DELAY_MS ? data[2] : NET_STREAM_MAX_DELAY_MS;
    tuning->run_ahead = data[3] < NET_STREAM_MAX_RUN_AHEAD ? data[3] : NET_STREAM_MAX_RUN_AHEAD;
    tuning->flags = type == NET_STREAM_TUNING ? 0 : data[4];
    return true;
}

// ---------------------------------------------------------------------------
// Sending
// ---------------------------------------------------------------------------

static void put32(uint8_t* out, uint32_t value)
{
    for (uint32_t i = 0; i < 4; i++)
    {
        out[i] = static_cast<uint8_t>(value >> (8 * i));
    }
}

static void put16(uint8_t* out, uint32_t value)
{
    out[0] = static_cast<uint8_t>(value);
    out[1] = static_cast<uint8_t>(value >> 8);
}

static uint32_t get32(const uint8_t* data)
{
    return static_cast<uint32_t>(data[0]) | (static_cast<uint32_t>(data[1]) << 8) |
           (static_cast<uint32_t>(data[2]) << 16) | (static_cast<uint32_t>(data[3]) << 24);
}

static uint32_t get16(const uint8_t* data)
{
    return static_cast<uint32_t>(data[0]) | (static_cast<uint32_t>(data[1]) << 8);
}

uint32_t net_stream_chunk_count(size_t size)
{
    return size == 0 ? 1u : static_cast<uint32_t>((size + NET_STREAM_CHUNK - 1) / NET_STREAM_CHUNK);
}

size_t net_stream_write_video(uint8_t* out, size_t capacity, uint32_t frame, bool keyframe, const uint8_t* coded,
                              size_t coded_size, uint32_t chunk)
{
    uint32_t chunks = net_stream_chunk_count(coded_size);
    if (chunk >= chunks || chunks > NET_STREAM_MAX_CHUNKS)
    {
        return 0;
    }
    size_t offset = static_cast<size_t>(chunk) * NET_STREAM_CHUNK;
    size_t length = coded_size - offset < NET_STREAM_CHUNK ? coded_size - offset : NET_STREAM_CHUNK;
    if (capacity < NET_STREAM_VIDEO_HEADER + length)
    {
        return 0;
    }
    out[0] = NET_STREAM_VIDEO;
    put32(out + 1, frame);
    out[5] = keyframe ? 1 : 0;
    put16(out + 6, chunk);
    put16(out + 8, chunks);
    std::memcpy(out + NET_STREAM_VIDEO_HEADER, coded + offset, length);
    return NET_STREAM_VIDEO_HEADER + length;
}

size_t net_stream_write_audio(uint8_t* out, size_t capacity, uint32_t frame, double sample_rate,
                              const int16_t* samples, uint32_t first, uint32_t count)
{
    size_t size = NET_STREAM_AUDIO_HEADER + static_cast<size_t>(count) * 4;
    if (count == 0 || count > NET_STREAM_AUDIO_PIECE || first > 0xFFFF || capacity < size)
    {
        return 0;
    }
    out[0] = NET_STREAM_AUDIO;
    put32(out + 1, frame);
    put32(out + 5, static_cast<uint32_t>(sample_rate * 1000.0 + 0.5));
    put16(out + 9, first);
    put16(out + 11, count);
    uint8_t* at = out + NET_STREAM_AUDIO_HEADER;
    for (uint32_t i = 0; i < count * 2; i++)
    {
        put16(at + 2 * i, static_cast<uint16_t>(samples[static_cast<size_t>(first) * 2 + i]));
    }
    return size;
}

size_t net_stream_write_input(uint8_t* out, size_t capacity, uint32_t frame, uint32_t input)
{
    if (capacity < NET_STREAM_INPUT_SIZE)
    {
        return 0;
    }
    out[0] = NET_STREAM_INPUT;
    put32(out + 1, frame);
    put32(out + 5, input);
    return NET_STREAM_INPUT_SIZE;
}

// ---------------------------------------------------------------------------
// Receiving
// ---------------------------------------------------------------------------

bool net_stream_read_input(const uint8_t* data, size_t size, uint32_t* frame, uint32_t* input)
{
    if (size != NET_STREAM_INPUT_SIZE || data[0] != NET_STREAM_INPUT)
    {
        return false;
    }
    *frame = get32(data + 1);
    *input = get32(data + 5);
    return true;
}

bool net_stream_read_audio(const uint8_t* data, size_t size, NetStreamAudio* audio, std::vector<int16_t>* storage)
{
    if (size < NET_STREAM_AUDIO_HEADER || data[0] != NET_STREAM_AUDIO)
    {
        return false;
    }
    uint32_t count = get16(data + 11);
    if (count == 0 || count > NET_STREAM_AUDIO_PIECE || size != NET_STREAM_AUDIO_HEADER + static_cast<size_t>(count) * 4)
    {
        return false;
    }
    audio->frame = get32(data + 1);
    audio->sample_rate = static_cast<double>(get32(data + 5)) / 1000.0;
    audio->first = get16(data + 9);
    audio->count = count;
    storage->resize(static_cast<size_t>(count) * 2);
    for (uint32_t i = 0; i < count * 2; i++)
    {
        (*storage)[i] = static_cast<int16_t>(get16(data + NET_STREAM_AUDIO_HEADER + 2 * i));
    }
    audio->samples = storage->data();
    return true;
}

// Is frame number `a` after `b`? (They wrap after 2^32.)
static bool newer(uint32_t a, uint32_t b)
{
    return static_cast<int32_t>(a - b) > 0;
}

static NetStreamResult lose(NetStreamReceiver* receiver)
{
    receiver->lost++;
    receiver->need_keyframe = true;
    receiver->asked = true;
    return NetStreamResult::lost;
}

NetStreamResult net_stream_receive_video(NetStreamReceiver* receiver, const uint8_t* data, size_t size)
{
    if (size < NET_STREAM_VIDEO_HEADER || data[0] != NET_STREAM_VIDEO || data[5] > 1)
    {
        return NetStreamResult::nothing;
    }
    uint32_t frame = get32(data + 1);
    bool keyframe = data[5] == 1;
    uint32_t chunk = get16(data + 6);
    uint32_t chunks = get16(data + 8);
    size_t length = size - NET_STREAM_VIDEO_HEADER;
    if (chunks == 0 || chunks > NET_STREAM_MAX_CHUNKS || chunk >= chunks || length > NET_STREAM_CHUNK ||
        (chunk + 1 < chunks && length != NET_STREAM_CHUNK))
    {
        return NetStreamResult::nothing;
    }
    NetStreamResult result = NetStreamResult::nothing;
    if (receiver->assembling && frame != receiver->frame)
    {
        if (!newer(frame, receiver->frame))
        {
            return NetStreamResult::nothing;   // a late piece of a frame already given up
        }
        receiver->assembling = false;          // the one being put together won't finish
        result = lose(receiver);
    }
    if (!receiver->assembling)
    {
        if (receiver->shown > 0 && !newer(frame, receiver->last_shown))
        {
            return result;   // a late piece of a frame already shown
        }
        receiver->assembling = true;
        receiver->frame = frame;
        receiver->keyframe = keyframe;
        receiver->chunks = chunks;
        receiver->received = 0;
        receiver->have.assign(chunks, 0);
        receiver->coded.resize(static_cast<size_t>(chunks) * NET_STREAM_CHUNK);
        receiver->coded_size = 0;
    }
    if (chunks != receiver->chunks || receiver->have[chunk] != 0)
    {
        return result;   // inconsistent, or a duplicate
    }
    std::memcpy(receiver->coded.data() + static_cast<size_t>(chunk) * NET_STREAM_CHUNK, data + NET_STREAM_VIDEO_HEADER,
                length);
    receiver->have[chunk] = 1;
    receiver->received++;
    if (chunk + 1 == chunks)
    {
        receiver->coded_size = static_cast<size_t>(chunk) * NET_STREAM_CHUNK + length;
    }
    if (receiver->received < chunks)
    {
        return result;
    }
    receiver->assembling = false;
    if (receiver->need_keyframe && !receiver->keyframe)
    {
        return lose(receiver);   // a delta against a frame we don't have
    }
    if (!frame_delta_decode(&receiver->decoder, receiver->coded.data(), receiver->coded_size))
    {
        return lose(receiver);
    }
    receiver->need_keyframe = false;
    receiver->shown++;
    receiver->last_shown = frame;
    return NetStreamResult::frame;
}
