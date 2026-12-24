// The JSON document the web page reads, written without allocating
// (web_document.h).

#include "web_document.h"

#include <cinttypes>
#include <cmath>
#include <cstdio>
#include <cstring>

void web_document_init(WebDocument* document, char* writing, char* published, size_t size)
{
    *document = WebDocument{};
    document->writing = writing;
    document->published = published;
    document->size = size;
    document->writing[0] = '\0';
    document->published[0] = '\0';
}

static void put(WebDocument* document, const char* text, size_t size)
{
    if (document->overflow || document->used + size + 1 > document->size)
    {
        document->overflow = true;
        return;
    }
    std::memcpy(document->writing + document->used, text, size);
    document->used += size;
    document->writing[document->used] = '\0';
}

static void put_text(WebDocument* document, const char* text)
{
    put(document, text, std::strlen(text));
}

// A JSON string: quotes, backslashes and control characters escaped (names
// are typed by people: piccolo's, the phone's).
static void put_quoted(WebDocument* document, const char* text)
{
    put(document, "\"", 1);
    for (const char* c = text; *c != '\0'; c++)
    {
        unsigned char byte = static_cast<unsigned char>(*c);
        if (byte == '"' || byte == '\\')
        {
            char escaped[2] = {'\\', static_cast<char>(byte)};
            put(document, escaped, 2);
        }
        else if (byte < 0x20)
        {
            char escaped[8];
            int size = std::snprintf(escaped, sizeof(escaped), "\\u%04x", static_cast<unsigned>(byte));
            put(document, escaped, static_cast<size_t>(size));
        }
        else
        {
            put(document, c, 1);
        }
    }
    put(document, "\"", 1);
}

static void put_key(WebDocument* document, const char* key)
{
    if (!document->first)
    {
        put_text(document, ",");
    }
    document->first = false;
    if (key != nullptr)
    {
        put_quoted(document, key);
        put_text(document, ":");
    }
}

void web_document_begin(WebDocument* document)
{
    document->used = 0;
    document->overflow = false;
    document->writing[0] = '\0';
    document->first = true;
    put_text(document, "{");
}

void web_document_string(WebDocument* document, const char* key, const char* value)
{
    put_key(document, key);
    put_quoted(document, value != nullptr ? value : "");
}

void web_document_int(WebDocument* document, const char* key, int64_t value)
{
    put_key(document, key);
    char text[32];
    int size = std::snprintf(text, sizeof(text), "%" PRId64, value);
    put(document, text, static_cast<size_t>(size));
}

void web_document_bool(WebDocument* document, const char* key, bool value)
{
    put_key(document, key);
    put_text(document, value ? "true" : "false");
}

void web_document_number(WebDocument* document, const char* key, double value)
{
    put_key(document, key);
    if (!std::isfinite(value))
    {
        put_text(document, "null");   // JSON has no infinity
        return;
    }
    char text[48];
    int size = std::snprintf(text, sizeof(text), "%.10g", value);
    put(document, text, static_cast<size_t>(size));
}

void web_document_open(WebDocument* document, const char* key, char bracket)
{
    put_key(document, key);
    char text[2] = {bracket, '\0'};
    put_text(document, text);
    document->first = true;
}

void web_document_close(WebDocument* document, char bracket)
{
    char text[2] = {bracket, '\0'};
    put_text(document, text);
    document->first = false;
}

bool web_document_end(WebDocument* document)
{
    put_text(document, "}");
    if (document->overflow)
    {
        return false;
    }
    std::memcpy(document->published, document->writing, document->used + 1);
    return true;
}
