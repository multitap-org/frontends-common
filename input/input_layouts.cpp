// Controller layouts (layouts/<Maker>/<model>.cfg): read, listed, found by
// id, extension or SDL type.

#include "input_layouts.h"

#include <SDL3/SDL.h>

#include <cstdlib>
#include <cstring>

// The controls a layout names in [labels] (the d-pad and the stick axes
// have no label; dpad / sticks say whether the pad has them).
static bool labelled(InputMapControl control)
{
    switch (control)
    {
    case InputMapControl::dpad_up:
    case InputMapControl::dpad_down:
    case InputMapControl::dpad_left:
    case InputMapControl::dpad_right:
    case InputMapControl::left_x:
    case InputMapControl::left_y:
    case InputMapControl::right_x:
    case InputMapControl::right_y:
        return false;
    default:
        return true;
    }
}

static void sort_layouts(InputLayouts* layouts)
{
    // Insertion sort: a handful of layouts.
    for (size_t i = 1; i < layouts->layouts.size(); i++)
    {
        for (size_t j = i; j > 0; j--)
        {
            const InputLayout* a = &layouts->layouts[j - 1];
            const InputLayout* b = &layouts->layouts[j];
            if (a->order < b->order || (a->order == b->order && a->name <= b->name))
            {
                break;
            }
            InputLayout moved = layouts->layouts[j];
            layouts->layouts[j] = layouts->layouts[j - 1];
            layouts->layouts[j - 1] = moved;
        }
    }
}

// The words of a space-separated value ("switchpro joyconpair").
static void words(const char* text, std::vector<std::string>* out)
{
    std::string all = text != nullptr ? text : "";
    size_t start = 0;
    while (start < all.size())
    {
        size_t end = all.find(' ', start);
        end = end == std::string::npos ? all.size() : end;
        if (end > start)
        {
            out->push_back(all.substr(start, end - start));
        }
        start = end + 1;
    }
}

// The names of a value separated by " | " (they have spaces).
static void names(const char* text, std::vector<std::string>* out)
{
    std::string all = text != nullptr ? text : "";
    size_t start = 0;
    while (start < all.size())
    {
        size_t end = all.find(" | ", start);
        end = end == std::string::npos ? all.size() : end;
        out->push_back(all.substr(start, end - start));
        start = end + 3;
    }
}

// A touch pad only layout names no control: its buttons are [touch]'s ("b:B
// a:A", RetroPad button : letter), in the places the RetroPad gives them. Not
// a keypad's keys or a second d-pad's: those only borrow the RetroPad's buttons.
static void labels_from_touch(InputLayout* layout)
{
    struct RetroPadPlace
    {
        const char*     name;
        InputMapControl control;
    };
    static const RetroPadPlace PLACES[] = {
        {"b", InputMapControl::south},           {"a", InputMapControl::east},
        {"y", InputMapControl::west},            {"x", InputMapControl::north},
        {"l", InputMapControl::left_shoulder},   {"r", InputMapControl::right_shoulder},
        {"l2", InputMapControl::left_trigger},   {"r2", InputMapControl::right_trigger},
        {"select", InputMapControl::back},       {"start", InputMapControl::start},
    };
    for (size_t t = 0; t < layout->touch.size(); t++)
    {
        const std::string* key = &layout->touch[t].key;
        if (*key != "buttons" && *key != "left" && *key != "right" && *key != "middle")
        {
            continue;
        }
        std::vector<std::string> buttons;
        words(layout->touch[t].value.c_str(), &buttons);
        for (size_t b = 0; b < buttons.size(); b++)
        {
            size_t colon = buttons[b].find(':');
            for (size_t p = 0; colon != std::string::npos && p < sizeof(PLACES) / sizeof(PLACES[0]); p++)
            {
                if (buttons[b].compare(0, colon, PLACES[p].name) == 0)
                {
                    layout->labels[static_cast<uint32_t>(PLACES[p].control)] = buttons[b].substr(colon + 1);
                }
            }
        }
    }
}

bool input_layouts_add(InputLayouts* layouts, const char* maker, const char* model, const SettingsFile* file)
{
    InputLayout layout = {};
    layout.maker = maker;
    layout.id = std::string(maker) + "/" + model;
    const char* name = settings_file_get(file, "layout", "name");
    layout.name = name != nullptr ? name : model;
    const char* order = settings_file_get(file, "layout", "order");
    if (order != nullptr)
    {
        layout.order = static_cast<int32_t>(std::strtol(order, nullptr, 10));
    }
    words(settings_file_get(file, "layout", "sdl_types"), &layout.sdl_types);
    words(settings_file_get(file, "layout", "extensions"), &layout.extensions);
    words(settings_file_get(file, "layout", "cores"), &layout.cores);
    names(settings_file_get(file, "layout", "controllers"), &layout.controllers);
    const char* pad = settings_file_get(file, "layout", "pad");
    layout.touch_only = pad != nullptr && std::strcmp(pad, "no") == 0;
    int32_t touch = settings_file_find_section(file, "touch");
    for (size_t e = 0; touch >= 0 && e < file->sections[static_cast<size_t>(touch)].entries.size(); e++)
    {
        layout.touch.push_back(file->sections[static_cast<size_t>(touch)].entries[e]);
    }
    layout.drawing_only = layout.touch_only && layout.touch.empty();
    const char* picture = settings_file_get(file, "layout", "picture");
    layout.picture = picture != nullptr ? picture : "";
    const char* dpad = settings_file_get(file, "layout", "dpad");
    layout.dpad = dpad == nullptr || std::strcmp(dpad, "no") != 0;
    const char* face = settings_file_get(file, "layout", "face");
    layout.six_face = face != nullptr && std::strcmp(face, "six") == 0;
    const char* sticks = settings_file_get(file, "layout", "sticks");
    if (sticks != nullptr)
    {
        long count = std::strtol(sticks, nullptr, 10);
        layout.sticks = count <= 0 ? 0u : (count >= 2 ? 2u : 1u);
    }
    for (uint32_t c = 0; c < INPUT_MAP_CONTROL_COUNT; c++)
    {
        InputMapControl control = static_cast<InputMapControl>(c);
        const char* label = labelled(control) ? settings_file_get(file, "labels", input_map_control_sdl_name(control)) : nullptr;
        layout.labels[c] = label != nullptr ? label : "";
    }
    if (settings_file_find_section(file, "labels") < 0)
    {
        labels_from_touch(&layout);
    }
    for (size_t l = 0; l < layouts->layouts.size(); l++)
    {
        if (layouts->layouts[l].id == layout.id)
        {
            layouts->layouts[l] = layout;
            sort_layouts(layouts);
            return true;
        }
    }
    layouts->layouts.push_back(layout);
    sort_layouts(layouts);
    return true;
}

void input_layouts_load_directory(InputLayouts* layouts, const char* directory)
{
    int count = 0;
    char** files = SDL_GlobDirectory(directory, "*/*.cfg", 0, &count);
    for (int f = 0; files != nullptr && f < count; f++)
    {
        std::string relative = files[f];   // "<Maker>/<model>.cfg"
        for (size_t i = 0; i < relative.size(); i++)
        {
            relative[i] = relative[i] == '\\' ? '/' : relative[i];
        }
        size_t slash = relative.rfind('/');
        if (slash == std::string::npos || slash == 0 || relative.size() <= slash + 5)
        {
            continue;
        }
        std::string maker = relative.substr(0, slash);
        std::string model = relative.substr(slash + 1, relative.size() - slash - 5);   // without ".cfg"
        std::string path = std::string(directory) + "/" + relative;
        SettingsFile file = {};
        if (settings_file_load(&file, path.c_str()))
        {
            input_layouts_add(layouts, maker.c_str(), model.c_str(), &file);
        }
    }
    SDL_free(files);
}

void input_layouts_makers(const InputLayouts* layouts, std::vector<std::string>* makers)
{
    makers->clear();
    for (size_t l = 0; l < layouts->layouts.size(); l++)
    {
        bool seen = layouts->layouts[l].touch_only;
        for (size_t m = 0; m < makers->size() && !seen; m++)
        {
            seen = (*makers)[m] == layouts->layouts[l].maker;
        }
        if (!seen)
        {
            makers->push_back(layouts->layouts[l].maker);
        }
    }
}

const InputLayout* input_layouts_find(const InputLayouts* layouts, const char* id)
{
    for (size_t l = 0; id != nullptr && l < layouts->layouts.size(); l++)
    {
        if (layouts->layouts[l].id == id)
        {
            return &layouts->layouts[l];
        }
    }
    return nullptr;
}

void input_layouts_ensure_generic(InputLayouts* layouts)
{
    if (input_layouts_find(layouts, "Generic/generic") != nullptr)
    {
        return;
    }
    static const char TEXT[] =
        "[layout]\nname = GENERIC\norder = 0\n"
        "[labels]\na = BOTTOM\nb = RIGHT\nx = LEFT\ny = TOP\nleftshoulder = L\nrightshoulder = R\n"
        "lefttrigger = L2\nrighttrigger = R2\nback = SELECT\nstart = START\nguide = HOME\nleftstick = L3\nrightstick = R3\n";
    SettingsFile file = {};
    settings_file_parse(&file, TEXT, sizeof(TEXT) - 1, "built-in generic layout");
    input_layouts_add(layouts, "Generic", "generic", &file);
}

static char lower_char(char c)
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool input_same_core(const char* a, const char* b)
{
    for (;;)
    {
        while (*a == ' ' || *a == '_' || *a == '-')
        {
            a++;
        }
        while (*b == ' ' || *b == '_' || *b == '-')
        {
            b++;
        }
        if (*a == '\0' || *b == '\0')
        {
            return *a == *b;
        }
        if (lower_char(*a) != lower_char(*b))
        {
            return false;
        }
        a++;
        b++;
    }
}

const InputLayout* input_layouts_for_controller(const InputLayouts* layouts, const char* controller)
{
    for (size_t l = 0; controller != nullptr && l < layouts->layouts.size(); l++)
    {
        for (size_t c = 0; c < layouts->layouts[l].controllers.size(); c++)
        {
            if (layouts->layouts[l].controllers[c] == controller)
            {
                return &layouts->layouts[l];
            }
        }
    }
    return nullptr;
}

static bool lists_core(const InputLayout* layout, const char* core)
{
    for (size_t c = 0; core != nullptr && core[0] != '\0' && c < layout->cores.size(); c++)
    {
        if (input_same_core(layout->cores[c].c_str(), core))
        {
            return true;
        }
    }
    return false;
}

static bool lists_extension(const InputLayout* layout, const char* extension)
{
    for (size_t e = 0; extension != nullptr && extension[0] != '\0' && e < layout->extensions.size(); e++)
    {
        if (layout->extensions[e] == extension)
        {
            return true;
        }
    }
    return false;
}

const InputLayout* input_layouts_for_core(const InputLayouts* layouts, const char* core)
{
    for (size_t l = 0; l < layouts->layouts.size(); l++)
    {
        const InputLayout* layout = &layouts->layouts[l];
        if (!layout->drawing_only && lists_core(layout, core))
        {
            return layout;
        }
    }
    return nullptr;
}

const InputLayout* input_layouts_for_extension(const InputLayouts* layouts, const char* extension)
{
    for (size_t l = 0; l < layouts->layouts.size(); l++)
    {
        const InputLayout* layout = &layouts->layouts[l];
        if (!layout->drawing_only && lists_extension(layout, extension))
        {
            return layout;
        }
    }
    return nullptr;
}

const InputLayout* input_layouts_picture_for(const InputLayouts* layouts, const char* extension, const char* core)
{
    const InputLayout* by_core = nullptr;
    for (size_t l = 0; l < layouts->layouts.size(); l++)
    {
        const InputLayout* layout = &layouts->layouts[l];
        if (layout->picture.empty())
        {
            continue;
        }
        if (lists_extension(layout, extension))
        {
            return layout;
        }
        if (by_core == nullptr && lists_core(layout, core))
        {
            by_core = layout;
        }
    }
    return by_core;
}

const InputLayout* input_layouts_for_type(const InputLayouts* layouts, const char* sdl_type)
{
    for (size_t l = 0; sdl_type != nullptr && l < layouts->layouts.size(); l++)
    {
        for (size_t t = 0; t < layouts->layouts[l].sdl_types.size(); t++)
        {
            if (layouts->layouts[l].sdl_types[t] == sdl_type)
            {
                return &layouts->layouts[l];
            }
        }
    }
    return nullptr;
}

bool input_layout_has(const InputLayout* layout, InputMapControl control)
{
    switch (control)
    {
    case InputMapControl::dpad_up:
    case InputMapControl::dpad_down:
    case InputMapControl::dpad_left:
    case InputMapControl::dpad_right:
        return layout->dpad;
    case InputMapControl::left_x:
    case InputMapControl::left_y:
        return layout->sticks >= 1;
    case InputMapControl::right_x:
    case InputMapControl::right_y:
        return layout->sticks >= 2;
    default:
        return !layout->labels[static_cast<uint32_t>(control)].empty();
    }
}
