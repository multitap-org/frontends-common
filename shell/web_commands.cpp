// The queue of what the web page asks its program for (web_commands.h).

#include "web_commands.h"

#include <cstring>

bool web_commands_push(WebCommandQueue* queue, int32_t command, int32_t a, int32_t b, const char* key, const char* text,
                       bool replace)
{
    const char* key_text = key != nullptr ? key : "";
    const char* value = text != nullptr ? text : "";
    size_t key_size = std::strlen(key_text) + 1;
    size_t value_size = std::strlen(value) + 1;
    if (key_size > WEB_COMMAND_KEY_SIZE || value_size > WEB_COMMAND_TEXT_SIZE)
    {
        return false;
    }
    WebCommandEntry* entry = nullptr;
    if (replace && queue->count > 0)
    {
        WebCommandEntry* newest = &queue->entries[queue->count - 1];
        if (newest->command == command && newest->a == a && std::strcmp(newest->key, key_text) == 0)
        {
            entry = newest;
        }
    }
    if (entry == nullptr)
    {
        if (queue->count >= WEB_COMMAND_QUEUE_MAX)
        {
            return false;
        }
        entry = &queue->entries[queue->count];
        queue->count++;
    }
    entry->command = command;
    entry->a = a;
    entry->b = b;
    std::memcpy(entry->key, key_text, key_size);
    std::memcpy(entry->text, value, value_size);
    return true;
}

bool web_commands_next(WebCommandQueue* queue, WebCommandEntry* out)
{
    if (queue->count == 0)
    {
        return false;
    }
    *out = queue->entries[0];
    for (int32_t i = 1; i < queue->count; i++)
    {
        queue->entries[i - 1] = queue->entries[i];
    }
    queue->count--;
    return true;
}
