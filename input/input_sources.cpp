// Sources: one physical control, its value on a device, and its text form for
// settings files ("key:Z", "button:south", "axis:left_x+"...). Declared in
// input_devices.h (Sources); the devices themselves are in input_devices.cpp.

#include "input_devices.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

bool input_source_equal(InputSource a, InputSource b)
{
    return a.type == b.type && (a.type == InputSourceType::none || a.code == b.code);
}

float input_source_value(const InputDevice* device, InputSource source)
{
    switch (source.type)
    {
    case InputSourceType::key:
    case InputSourceType::button:
    case InputSourceType::mouse:
        if (source.code >= INPUT_KEY_COUNT)
        {
            return 0.0f;
        }
        if (device->held[source.code] == 0 && device->tapped[source.code] == 0)
        {
            return 0.0f;
        }
        return source.percent >= 100 || source.percent == 0 ? 1.0f : static_cast<float>(source.percent) / 100.0f;
    case InputSourceType::axis_plus:
    case InputSourceType::axis_minus:
    {
        if (source.code >= INPUT_AXIS_COUNT)
        {
            return 0.0f;
        }
        float value = device->axes[source.code];
        value = source.type == InputSourceType::axis_plus ? value : -value;
        return value > 0.0f ? value : 0.0f;
    }
    case InputSourceType::none:
        break;
    }
    return 0.0f;
}

// ---------------------------------------------------------------------------
// Names
// ---------------------------------------------------------------------------

struct KeyName
{
    uint16_t    code;
    const char* name;
};

// The keys that type no character, by HID usage id (the keyboard page): the
// same on every layout. Return, Escape, Backspace, Tab and Space are here
// too (SDL gives them control characters), and the keypad's keys (its own,
// whatever they type).
static const KeyName KEY_NAMES[] = {
    {40, "Return"}, {41, "Escape"}, {42, "Backspace"}, {43, "Tab"}, {44, "Space"},
    {57, "CapsLock"},
    {58, "F1"}, {59, "F2"}, {60, "F3"}, {61, "F4"}, {62, "F5"}, {63, "F6"}, {64, "F7"}, {65, "F8"},
    {66, "F9"}, {67, "F10"}, {68, "F11"}, {69, "F12"},
    {70, "PrintScreen"}, {71, "ScrollLock"}, {72, "Pause"}, {73, "Insert"}, {74, "Home"}, {75, "PageUp"},
    {76, "Delete"}, {77, "End"}, {78, "PageDown"}, {79, "Right"}, {80, "Left"}, {81, "Down"}, {82, "Up"},
    {83, "NumLock"}, {84, "KeypadDivide"}, {85, "KeypadMultiply"}, {86, "KeypadMinus"}, {87, "KeypadPlus"},
    {88, "KeypadEnter"}, {89, "Keypad1"}, {90, "Keypad2"}, {91, "Keypad3"}, {92, "Keypad4"}, {93, "Keypad5"},
    {94, "Keypad6"}, {95, "Keypad7"}, {96, "Keypad8"}, {97, "Keypad9"}, {98, "Keypad0"}, {99, "KeypadPeriod"},
    {224, "LeftCtrl"}, {225, "LeftShift"}, {226, "LeftAlt"}, {227, "LeftGui"},
    {228, "RightCtrl"}, {229, "RightShift"}, {230, "RightAlt"}, {231, "RightGui"},
};
constexpr size_t KEY_NAME_COUNT = sizeof(KEY_NAMES) / sizeof(KEY_NAMES[0]);

struct KeyPlace
{
    uint16_t    usage;
    char        character;
    const char* old_name;   // its name in files from before keys were by character (nullptr: a letter or digit's own)
};

// The US layout's characters by HID usage, for old files ("key:#47",
// "key:LeftBracket") and for keys whose character isn't Latin-1. The two ISO
// keys (50 and 100) are the US layout's backslash, as SDL's default keymap.
static const KeyPlace US_PLACES[] = {
    {45, '-', "Minus"}, {46, '=', "Equals"}, {47, '[', "LeftBracket"}, {48, ']', "RightBracket"},
    {49, '\\', "Backslash"}, {50, '\\', nullptr}, {51, ';', "Semicolon"}, {52, '\'', "Apostrophe"},
    {53, '`', "Grave"}, {54, ',', "Comma"}, {55, '.', "Period"}, {56, '/', "Slash"}, {100, '\\', nullptr},
};
constexpr size_t US_PLACE_COUNT = sizeof(US_PLACES) / sizeof(US_PLACES[0]);

// Latin-1's printable characters (no space, no soft hyphen).
static constexpr bool printable_latin1(uint32_t c)
{
    return (c > 0x20 && c < 0x7f) || (c >= 0xa1 && c <= 0xff && c != 0xad);
}

static constexpr uint32_t lower_latin1(uint32_t c)
{
    bool upper = (c >= 'A' && c <= 'Z') || (c >= 0xc0 && c <= 0xde && c != 0xd7);
    return upper ? c + 0x20 : c;
}

static constexpr uint32_t upper_latin1(uint32_t c)
{
    bool lower = (c >= 'a' && c <= 'z') || (c >= 0xe0 && c <= 0xfe && c != 0xf7);
    return lower ? c - 0x20 : c;
}

// Each character key's name: the character in upper case, in UTF-8.
struct KeyCharacterNames
{
    char names[256][4] = {};
};

static constexpr KeyCharacterNames key_character_names()
{
    KeyCharacterNames table = {};
    for (uint32_t c = 0; c < 256; c++)
    {
        if (!printable_latin1(c))
        {
            continue;
        }
        uint32_t u = upper_latin1(c);
        if (u < 0x80)
        {
            table.names[c][0] = static_cast<char>(u);
        }
        else
        {
            table.names[c][0] = static_cast<char>(0xc0 | (u >> 6));
            table.names[c][1] = static_cast<char>(0x80 | (u & 0x3f));
        }
    }
    return table;
}

static constexpr KeyCharacterNames KEY_CHARACTER_NAMES = key_character_names();

uint16_t input_key_character(uint32_t character)
{
    if (character == ' ')
    {
        return 44;   // Space
    }
    if (!printable_latin1(character))
    {
        return 0;
    }
    return static_cast<uint16_t>(INPUT_KEY_CHARACTER + lower_latin1(character));
}

uint32_t input_key_character_of(uint32_t code)
{
    if (code < INPUT_KEY_CHARACTER || code >= INPUT_KEY_COUNT)
    {
        return 0;
    }
    return code - INPUT_KEY_CHARACTER;
}

uint16_t input_key_from_us_usage(uint32_t usage)
{
    if (usage >= 4 && usage <= 29)
    {
        return input_key_character('a' + (usage - 4));
    }
    if (usage >= 30 && usage <= 38)
    {
        return input_key_character('1' + (usage - 30));
    }
    if (usage == 39)
    {
        return input_key_character('0');
    }
    for (size_t i = 0; i < US_PLACE_COUNT; i++)
    {
        if (US_PLACES[i].usage == usage)
        {
            return input_key_character(static_cast<uint32_t>(US_PLACES[i].character));
        }
    }
    return static_cast<uint16_t>(usage < INPUT_KEY_CHARACTER ? usage : 0);
}

// One character in UTF-8 and nothing after it (Latin-1 needs at most two
// bytes); 0 if the text is something else.
static uint32_t single_character(const char* text)
{
    uint32_t first = static_cast<unsigned char>(text[0]);
    if (first == 0)
    {
        return 0;
    }
    if (first < 0x80)
    {
        return text[1] == '\0' ? first : 0;
    }
    uint32_t second = static_cast<unsigned char>(text[1]);
    if ((first & 0xe0) != 0xc0 || (second & 0xc0) != 0x80 || text[2] != '\0')
    {
        return 0;
    }
    return ((first & 0x1f) << 6) | (second & 0x3f);
}

static const char* const BUTTON_NAMES[INPUT_BUTTON_COUNT] = {
    "south", "east", "west", "north", "back", "guide", "start", "left_stick", "right_stick",
    "left_shoulder", "right_shoulder", "dpad_up", "dpad_down", "dpad_left", "dpad_right", "misc1",
    "right_paddle1", "left_paddle1", "right_paddle2", "left_paddle2", "touchpad", "misc2", "misc3", "misc4", "misc5", "misc6",
};

static const char* const AXIS_NAMES[INPUT_AXIS_COUNT] = {
    "left_x", "left_y", "right_x", "right_y", "left_trigger", "right_trigger",
};

static const char* const MOUSE_BUTTON_NAMES[INPUT_MOUSE_BUTTON_COUNT] = {
    "left", "right", "middle", "x1", "x2", "wheel_up", "wheel_down",
};

const char* input_key_name(uint32_t code)
{
    uint32_t character = input_key_character_of(code);
    if (character != 0)
    {
        return KEY_CHARACTER_NAMES.names[character][0] != '\0' ? KEY_CHARACTER_NAMES.names[character] : nullptr;
    }
    for (size_t i = 0; i < KEY_NAME_COUNT; i++)
    {
        if (KEY_NAMES[i].code == code)
        {
            return KEY_NAMES[i].name;
        }
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// Text form
// ---------------------------------------------------------------------------

static bool format_control(InputSource source, char* out, size_t out_size)
{
    int written = 0;
    switch (source.type)
    {
    case InputSourceType::key:
    {
        const char* name = input_key_name(source.code);
        if (name == nullptr && source.code >= INPUT_KEY_CHARACTER)
        {
            return false;   // (no character key is without a name)
        }
        written = name != nullptr ? std::snprintf(out, out_size, "key:%s", name)
                                  : std::snprintf(out, out_size, "key:#%u", static_cast<unsigned>(source.code));
        break;
    }
    case InputSourceType::button:
        if (source.code >= INPUT_BUTTON_COUNT)
        {
            return false;
        }
        written = std::snprintf(out, out_size, "button:%s", BUTTON_NAMES[source.code]);
        break;
    case InputSourceType::axis_plus:
    case InputSourceType::axis_minus:
        if (source.code >= INPUT_AXIS_COUNT)
        {
            return false;
        }
        written = std::snprintf(out, out_size, "axis:%s%c", AXIS_NAMES[source.code],
                                source.type == InputSourceType::axis_plus ? '+' : '-');
        break;
    case InputSourceType::mouse:
        if (source.code >= INPUT_MOUSE_BUTTON_COUNT)
        {
            return false;
        }
        written = std::snprintf(out, out_size, "mouse:%s", MOUSE_BUTTON_NAMES[source.code]);
        break;
    case InputSourceType::none:
        written = std::snprintf(out, out_size, "none");
        break;
    }
    return written > 0 && static_cast<size_t>(written) < out_size;
}

bool input_source_format(InputSource source, char* out, size_t out_size)
{
    if (!format_control(source, out, out_size))
    {
        return false;
    }
    bool digital = source.type == InputSourceType::key || source.type == InputSourceType::button ||
                   source.type == InputSourceType::mouse;
    if (digital && source.percent > 0 && source.percent < 100)
    {
        size_t length = std::strlen(out);
        int written = std::snprintf(out + length, out_size - length, "@%u", static_cast<unsigned>(source.percent));
        if (written <= 0 || static_cast<size_t>(written) >= out_size - length)
        {
            return false;
        }
    }
    if (digital && source.turbo > 0)
    {
        size_t length = std::strlen(out);
        int written = std::snprintf(out + length, out_size - length, "*%u", static_cast<unsigned>(source.turbo));
        return written > 0 && static_cast<size_t>(written) < out_size - length;
    }
    return true;
}

static bool parse_control(const char* text, InputSource* source)
{
    *source = InputSource{};
    if (std::strcmp(text, "none") == 0)
    {
        return true;
    }
    if (std::strncmp(text, "key:", 4) == 0)
    {
        const char* name = text + 4;
        if (name[0] == '#' && name[1] >= '0' && name[1] <= '9')
        {
            // A HID usage: a key with no name, or a key by place from an
            // older file (read as the US layout's character there).
            char* end = nullptr;
            unsigned long usage = std::strtoul(name + 1, &end, 10);
            if (*end != '\0' || usage >= INPUT_KEY_CHARACTER)
            {
                return false;
            }
            source->type = InputSourceType::key;
            source->code = input_key_from_us_usage(static_cast<uint32_t>(usage));
            return source->code != 0;
        }
        for (size_t i = 0; i < KEY_NAME_COUNT; i++)
        {
            if (std::strcmp(KEY_NAMES[i].name, name) == 0)
            {
                source->type = InputSourceType::key;
                source->code = KEY_NAMES[i].code;
                return true;
            }
        }
        for (size_t i = 0; i < US_PLACE_COUNT; i++)
        {
            if (US_PLACES[i].old_name != nullptr && std::strcmp(US_PLACES[i].old_name, name) == 0)
            {
                source->type = InputSourceType::key;
                source->code = input_key_character(static_cast<uint32_t>(US_PLACES[i].character));
                return true;
            }
        }
        uint16_t code = input_key_character(single_character(name));
        if (code == 0)
        {
            return false;
        }
        source->type = InputSourceType::key;
        source->code = code;
        return true;
    }
    if (std::strncmp(text, "button:", 7) == 0)
    {
        for (uint32_t i = 0; i < INPUT_BUTTON_COUNT; i++)
        {
            if (std::strcmp(BUTTON_NAMES[i], text + 7) == 0)
            {
                source->type = InputSourceType::button;
                source->code = static_cast<uint16_t>(i);
                return true;
            }
        }
        return false;
    }
    if (std::strncmp(text, "mouse:", 6) == 0)
    {
        for (uint32_t i = 0; i < INPUT_MOUSE_BUTTON_COUNT; i++)
        {
            if (std::strcmp(MOUSE_BUTTON_NAMES[i], text + 6) == 0)
            {
                source->type = InputSourceType::mouse;
                source->code = static_cast<uint16_t>(i);
                return true;
            }
        }
        return false;
    }
    if (std::strncmp(text, "axis:", 5) == 0)
    {
        const char* name = text + 5;
        size_t length = std::strlen(name);
        if (length < 2 || (name[length - 1] != '+' && name[length - 1] != '-'))
        {
            return false;
        }
        for (uint32_t i = 0; i < INPUT_AXIS_COUNT; i++)
        {
            if (std::strlen(AXIS_NAMES[i]) == length - 1 && std::strncmp(AXIS_NAMES[i], name, length - 1) == 0)
            {
                source->type = name[length - 1] == '+' ? InputSourceType::axis_plus : InputSourceType::axis_minus;
                source->code = static_cast<uint16_t>(i);
                return true;
            }
        }
        return false;
    }
    return false;
}

// "<control>@<percent>" (the percent optional).
// Where a suffix ('@' or '*') may start: after "key:" and the key's first
// byte, which may be that very character ("key:*", "key:@50").
static const char* suffix_search_start(const char* text)
{
    return std::strncmp(text, "key:", 4) == 0 && text[4] != '\0' ? text + 5 : text;
}

static bool parse_with_percent(const char* text, InputSource* source)
{
    const char* at = std::strchr(suffix_search_start(text), '@');
    if (at == nullptr)
    {
        return parse_control(text, source);
    }
    char control[96] = {};
    size_t length = static_cast<size_t>(at - text);
    if (length == 0 || length >= sizeof(control))
    {
        return false;
    }
    std::memcpy(control, text, length);
    char* end = nullptr;
    unsigned long percent = std::strtoul(at + 1, &end, 10);
    if (end == at + 1 || *end != '\0' || percent < 1 || percent > 100 || !parse_control(control, source))
    {
        return false;
    }
    source->percent = static_cast<uint8_t>(percent);
    return true;
}

bool input_source_parse(const char* text, InputSource* source)
{
    // "...*<frames>": the turbo apart.
    const char* star = std::strchr(suffix_search_start(text), '*');
    if (star == nullptr)
    {
        return parse_with_percent(text, source);
    }
    char rest[112] = {};
    size_t length = static_cast<size_t>(star - text);
    if (length == 0 || length >= sizeof(rest))
    {
        return false;
    }
    std::memcpy(rest, text, length);
    char* end = nullptr;
    unsigned long frames = std::strtoul(star + 1, &end, 10);
    if (end == star + 1 || *end != '\0' || frames < 1 || frames > 60 || !parse_with_percent(rest, source))
    {
        return false;
    }
    source->turbo = static_cast<uint8_t>(frames);
    return true;
}
