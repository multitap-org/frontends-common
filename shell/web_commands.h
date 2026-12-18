#pragma once

// What a web page asks its program for (piccolo's and piccoletto's pages):
// queued by the functions the page calls, run by the program at the start of
// its next frame. Each program has its own commands; here they are numbers.
// Both ends run on the browser's main thread, so there is no lock.

#include <cstddef>
#include <cstdint>

constexpr size_t  WEB_COMMAND_KEY_SIZE  = 128;
constexpr size_t  WEB_COMMAND_TEXT_SIZE = 1024;
constexpr int32_t WEB_COMMAND_QUEUE_MAX = 32;

struct WebCommandEntry
{
    int32_t command = 0;
    int32_t a = 0;
    int32_t b = 0;
    char    key[WEB_COMMAND_KEY_SIZE] = {};     // what it is about (a setting's key), "" when nothing
    char    text[WEB_COMMAND_TEXT_SIZE] = {};
};

struct WebCommandQueue
{
    WebCommandEntry entries[WEB_COMMAND_QUEUE_MAX];
    int32_t         count = 0;
};

// Queues a command. `key` and `text` may be nullptr (""). False when the queue
// is full, or when either doesn't fit: half a value is never run.
//
// `replace`: when the newest command waiting has the same command, key and `a`,
// this one takes its place (a slider being dragged sends many, only the last
// counts). Only the newest: past another command, the order would change.
bool web_commands_push(WebCommandQueue* queue, int32_t command, int32_t a, int32_t b, const char* key, const char* text,
                       bool replace);

// The next one, oldest first. False when none is left.
bool web_commands_next(WebCommandQueue* queue, WebCommandEntry* out);
