#pragma once

// A JSON document the program writes and its web page reads (piccolo's and
// piccoletto's pages). Written a piece at a time into a buffer of the
// program's, so a document written every frame never allocates; the last whole
// one is kept apart, and that one is what the page gets.
//
// The page reads on the browser's main thread, where the program's frames run
// too, so it never sees a document half written.

#include <cstddef>
#include <cstdint>

struct WebDocument
{
    char*       writing   = nullptr;   // the caller's, `size` bytes each
    char*       published = nullptr;   // the last whole document ("" before the first)
    size_t      size      = 0;
    size_t      used      = 0;         // bytes in `writing`
    bool        overflow  = false;     // it didn't fit: `published` keeps the one before
    bool        first     = true;      // the next item opens its object / array (no comma)
};

// `writing` and `published`: two different buffers of `size` bytes, which
// outlive the document.
void web_document_init(WebDocument* document, char* writing, char* published, size_t size);

// begin opens the document's object; end closes it and publishes it. False
// when it didn't fit: nothing is published, the caller logs it.
void web_document_begin(WebDocument* document);
bool web_document_end(WebDocument* document);

// The pieces, between begin and end. `key` is nullptr for an item of an
// array. Keys and strings are escaped; a null string is "".
void web_document_string(WebDocument* document, const char* key, const char* value);
void web_document_int(WebDocument* document, const char* key, int64_t value);
void web_document_bool(WebDocument* document, const char* key, bool value);
void web_document_number(WebDocument* document, const char* key, double value);   // not a finite one: null
void web_document_open(WebDocument* document, const char* key, char bracket);     // '{' or '['
void web_document_close(WebDocument* document, char bracket);                     // '}' or ']'
