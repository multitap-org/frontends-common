// What a program and its web page say to each other, without a browser: the
// document (web_document.h: commas, nesting, escapes, one too long) and the
// commands (web_commands.h: their order, a full queue, replaced ones).

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "web_commands.h"
#include "web_document.h"

static int g_failures = 0;

static void check(bool ok, const char* what)
{
    if (!ok)
    {
        std::fprintf(stderr, "FAIL: %s\n", what);
        g_failures++;
    }
}

static void test_document()
{
    char writing[160];
    char published[160];
    WebDocument document;
    web_document_init(&document, writing, published, sizeof(writing));
    check(std::strcmp(published, "") == 0, "document: empty before the first");

    web_document_begin(&document);
    web_document_string(&document, "name", "PHONE");
    web_document_int(&document, "port", -3);
    web_document_bool(&document, "on", true);
    web_document_number(&document, "rate", 1.5);
    web_document_open(&document, "hosts", '[');
    web_document_open(&document, nullptr, '{');
    web_document_string(&document, "name", "A");
    web_document_close(&document, '}');
    web_document_open(&document, nullptr, '{');
    web_document_close(&document, '}');
    web_document_string(&document, nullptr, "B");
    web_document_close(&document, ']');
    web_document_bool(&document, "last", false);
    check(web_document_end(&document), "document: fits");
    const char* expected = "{\"name\":\"PHONE\",\"port\":-3,\"on\":true,\"rate\":1.5,\"hosts\":[{\"name\":\"A\"},{},\"B\"],\"last\":false}";
    check(std::strcmp(published, expected) == 0, "document: keys, values, nesting, commas");

    // Names are typed by people: quotes, backslashes and control characters
    // are escaped, UTF-8 goes through, no string is "".
    web_document_begin(&document);
    web_document_string(&document, "n", "A\"B\\C\nD\tE\xC3\xB1");
    web_document_string(&document, "none", nullptr);
    web_document_end(&document);
    check(std::strcmp(published, "{\"n\":\"A\\\"B\\\\C\\u000aD\\u0009E\xC3\xB1\",\"none\":\"\"}") == 0, "document: escapes");

    // Small steps and large numbers keep their digits.
    web_document_begin(&document);
    web_document_number(&document, "step", 0.0005);
    web_document_number(&document, "rate", 12345678.0);
    web_document_number(&document, "none", std::nan(""));
    web_document_end(&document);
    check(std::strcmp(published, "{\"step\":0.0005,\"rate\":12345678,\"none\":null}") == 0, "document: numbers");

    // One too long is not published: the page keeps the last whole one.
    std::string last = published;
    std::string long_text(50, 'X');
    web_document_begin(&document);
    for (int32_t i = 0; i < 4; i++)
    {
        web_document_string(&document, "k", long_text.c_str());
    }
    check(!web_document_end(&document) && document.overflow && last == published, "document: too long, the last whole one stays");
    web_document_begin(&document);
    web_document_int(&document, "a", 1);
    check(web_document_end(&document) && std::strcmp(published, "{\"a\":1}") == 0, "document: the next one that fits is published");
}

static void test_commands()
{
    static WebCommandQueue queue;   // (37 KB: not on the stack)
    WebCommandEntry entry;
    check(!web_commands_next(&queue, &entry), "commands: none at first");
    bool in_order = true;
    for (int32_t i = 0; i < WEB_COMMAND_QUEUE_MAX; i++)
    {
        in_order = in_order && web_commands_push(&queue, 7, i, -i, nullptr, "T", false);
    }
    check(!web_commands_push(&queue, 7, 99, 0, nullptr, nullptr, false), "commands: a full queue takes no more");
    check(!web_commands_push(&queue, 7, 99, 0, nullptr, nullptr, true), "commands: nor one that replaces nothing");
    for (int32_t i = 0; i < WEB_COMMAND_QUEUE_MAX; i++)
    {
        in_order = in_order && web_commands_next(&queue, &entry) && entry.command == 7 && entry.a == i && entry.b == -i &&
                   std::strcmp(entry.key, "") == 0 && std::strcmp(entry.text, "T") == 0;
    }
    check(in_order && !web_commands_next(&queue, &entry), "commands: oldest first, then empty");

    // A slider: the last value alone. Another key or another `a` is another
    // command, and nothing jumps over the one in between.
    web_commands_push(&queue, 1, 0, 0, "volume", "10", true);
    web_commands_push(&queue, 1, 0, 0, "volume", "20", true);
    web_commands_push(&queue, 1, 1, 0, "volume", "30", true);
    web_commands_push(&queue, 1, 1, 0, "latency", "40", true);
    web_commands_push(&queue, 1, 1, 0, "volume", "50", true);
    const char* texts[4] = {"20", "30", "40", "50"};
    bool replaced = queue.count == 4;
    for (int32_t i = 0; i < 4; i++)
    {
        replaced = replaced && web_commands_next(&queue, &entry) && std::strcmp(entry.text, texts[i]) == 0;
    }
    check(replaced, "commands: the newest is replaced, only by its own");

    web_commands_push(&queue, 2, 0, 0, "reset", nullptr, false);
    web_commands_push(&queue, 2, 0, 0, "reset", nullptr, false);
    check(queue.count == 2, "commands: not replaced unless asked");
    queue.count = 0;

    std::string long_text(WEB_COMMAND_TEXT_SIZE, 'X');
    std::string long_key(WEB_COMMAND_KEY_SIZE, 'K');
    check(!web_commands_push(&queue, 1, 0, 0, "k", long_text.c_str(), false) &&
              !web_commands_push(&queue, 1, 0, 0, long_key.c_str(), "v", false) && queue.count == 0,
          "commands: a text or a key too long is refused");
    long_text.pop_back();
    check(web_commands_push(&queue, 1, 0, 0, "k", long_text.c_str(), false) && web_commands_next(&queue, &entry) &&
              long_text == entry.text,
          "commands: the longest that fits");
}

int main()
{
    test_document();
    test_commands();
    std::printf("%s\n", g_failures == 0 ? "web bridge: all checks passed" : "web bridge: FAILED");
    return g_failures == 0 ? 0 : 1;
}
