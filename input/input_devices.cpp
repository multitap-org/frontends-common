// Devices' raw state: added, found, fed (keys, buttons, axes, a RetroPad, a
// mouse), released, the end of a frame, looks fake / ignored. See
// input_devices.h; sources (one control on a device) are in input_sources.cpp.

#include "input_devices.h"

#include <algorithm>
#include <cmath>
#include <cstring>

static void release(InputDevice* device)
{
    std::memset(device->held, 0, sizeof(device->held));
    device->typed_key = 0;
    device->typed_code = 0;
    for (uint32_t a = 0; a < INPUT_AXIS_COUNT; a++)
    {
        device->axes[a] = 0.0f;
    }
    device->retropad_buttons = 0;
    std::memset(device->retropad_analog, 0, sizeof(device->retropad_analog));
}

uint32_t input_devices_add(InputDevices* devices, InputDeviceKind kind, const char* guid, const char* name)
{
    for (size_t i = 0; i < devices->devices.size(); i++)
    {
        InputDevice* device = &devices->devices[i];
        if (!device->connected && device->kind == kind && device->guid == guid)
        {
            device->connected = true;
            device->name = name;
            release(device);
            std::memset(device->tapped, 0, sizeof(device->tapped));
            device->axes_moved = false;
            device->axes_pinned_at_start = false;
            return device->id;
        }
    }
    InputDevice device = {};
    device.id = devices->next_id++;
    device.kind = kind;
    device.guid = guid;
    device.name = name;
    device.connected = true;
    devices->devices.push_back(device);
    return device.id;
}

InputDevice* input_devices_find(InputDevices* devices, uint32_t id)
{
    for (size_t i = 0; i < devices->devices.size(); i++)
    {
        if (devices->devices[i].id == id)
        {
            return &devices->devices[i];
        }
    }
    return nullptr;
}

void input_devices_disconnect(InputDevices* devices, uint32_t id)
{
    InputDevice* device = input_devices_find(devices, id);
    if (device != nullptr)
    {
        device->connected = false;
        release(device);
    }
}

const InputDevice* input_devices_find_const(const InputDevices* devices, uint32_t id)
{
    for (size_t i = 0; i < devices->devices.size(); i++)
    {
        if (devices->devices[i].id == id)
        {
            return &devices->devices[i];
        }
    }
    return nullptr;
}

void input_devices_set_retropad(InputDevices* devices, uint32_t id, uint16_t buttons, const int16_t analog[2][2])
{
    InputDevice* device = input_devices_find(devices, id);
    if (device == nullptr)
    {
        return;
    }
    if ((buttons & ~device->retropad_buttons) != 0)
    {
        device->activity++;
    }
    device->retropad_tapped = static_cast<uint16_t>(device->retropad_tapped | (buttons & ~device->retropad_buttons));
    device->retropad_buttons = buttons;
    std::memcpy(device->retropad_analog, analog, sizeof(device->retropad_analog));
}

void input_devices_set_code(InputDevices* devices, uint32_t id, uint32_t code, bool down)
{
    InputDevice* device = input_devices_find(devices, id);
    if (device == nullptr || code >= INPUT_KEY_COUNT)
    {
        return;
    }
    if (down && device->held[code] == 0)
    {
        device->tapped[code] = 1;
        device->activity++;
    }
    device->held[code] = down ? 1 : 0;
}

void input_devices_set_axis(InputDevices* devices, uint32_t id, InputAxis axis, float value)
{
    InputDevice* device = input_devices_find(devices, id);
    uint32_t index = static_cast<uint32_t>(axis);
    if (device == nullptr || index >= INPUT_AXIS_COUNT)
    {
        return;
    }
    value = value < -1.0f ? -1.0f : (value > 1.0f ? 1.0f : value);
    bool pinned = value >= INPUT_PINNED_AXIS || value <= -INPUT_PINNED_AXIS;
    // Only the four sticks are evidence. A trigger rests at its pinned end (or
    // goes 0 to 1 in one step on a pad with digital triggers), which says
    // nothing about the pad being fake: counting it hid real pads whose first
    // event was a trigger, and a pad with no sticks stayed hidden for good.
    bool is_stick = index <= static_cast<uint32_t>(InputAxis::right_y);
    if (is_stick && !device->axes_moved)
    {
        // The first values decide whether it starts pinned; any value away
        // from the extremes afterwards means a real stick.
        if (pinned && device->axes[index] == 0.0f)
        {
            device->axes_pinned_at_start = true;
        }
        else if (!pinned && value != 0.0f)
        {
            device->axes_moved = true;
        }
    }
    // Pushed out of the rest zone, or moved while out of it: used.
    constexpr float REST = 0.3f;
    float before = device->axes[index];
    if ((std::fabs(value) > REST || std::fabs(before) > REST) && std::fabs(value - before) >= 0.05f)
    {
        device->activity++;
    }
    device->axes[index] = value;
}

void input_devices_add_motion(InputDevices* devices, uint32_t id, float dx, float dy)
{
    InputDevice* device = input_devices_find(devices, id);
    if (device != nullptr)
    {
        device->motion_x += dx;
        device->motion_y += dy;
        device->activity += dx != 0.0f || dy != 0.0f ? 1u : 0u;
    }
}

void input_devices_set_position(InputDevices* devices, uint32_t id, float x, float y)
{
    InputDevice* device = input_devices_find(devices, id);
    if (device != nullptr)
    {
        device->has_position = true;
        device->position_x = x;
        device->position_y = y;
    }
}

void input_devices_wheel(InputDevices* devices, uint32_t id, bool up)
{
    InputDevice* device = input_devices_find(devices, id);
    if (device != nullptr)
    {
        device->tapped[static_cast<uint32_t>(up ? InputMouseButton::wheel_up : InputMouseButton::wheel_down)] = 1;
        device->activity++;
    }
}

void input_devices_set_typed(InputDevices* devices, uint32_t id, uint32_t key, uint32_t typed, bool down)
{
    input_devices_set_code(devices, id, typed, down);
    InputDevice* device = input_devices_find(devices, id);
    if (device == nullptr || key >= INPUT_KEY_COUNT || typed >= INPUT_KEY_COUNT)
    {
        return;
    }
    if (down || device->typed_key == key)
    {
        device->typed_key = down ? static_cast<uint16_t>(key) : static_cast<uint16_t>(0);
        device->typed_code = down ? static_cast<uint16_t>(typed) : static_cast<uint16_t>(0);
    }
}

void input_devices_release_all(InputDevices* devices, uint32_t id)
{
    InputDevice* device = input_devices_find(devices, id);
    if (device != nullptr)
    {
        release(device);
    }
}

void input_devices_end_frame(InputDevices* devices)
{
    for (size_t i = 0; i < devices->devices.size(); i++)
    {
        std::memset(devices->devices[i].tapped, 0, sizeof(devices->devices[i].tapped));
        devices->devices[i].retropad_tapped = 0;
        devices->devices[i].motion_x = 0.0f;
        devices->devices[i].motion_y = 0.0f;
    }
}

bool input_devices_active(const InputDevice* device, uint64_t now_ms)
{
    return device->active_ms != 0 && now_ms >= device->active_ms && now_ms - device->active_ms < INPUT_ACTIVE_MS;
}

void input_devices_note_activity(InputDevices* devices, uint64_t now_ms)
{
    for (size_t i = 0; i < devices->devices.size(); i++)
    {
        InputDevice* device = &devices->devices[i];
        bool held = device->retropad_buttons != 0;
        for (uint32_t code = 0; code < INPUT_KEY_COUNT && !held && device->connected; code++)
        {
            held = device->held[code] != 0;
        }
        if (device->activity != device->activity_seen || held)
        {
            device->activity_seen = device->activity;
            device->active_ms = now_ms != 0 ? now_ms : 1;   // (0 means never)
        }
    }
}

// "NAME 12": true, `base` = the length of "NAME".
static bool ends_in_number(const std::string* name, size_t* base)
{
    size_t space = name->find_last_of(' ');
    if (space == std::string::npos || space + 1 >= name->size() ||
        name->find_first_not_of("0123456789", space + 1) != std::string::npos)
    {
        return false;
    }
    *base = space;
    return true;
}

std::string input_numbered_label(const std::vector<std::string>* names, size_t index)
{
    if (index >= names->size())
    {
        return "";
    }
    const std::string* name = &(*names)[index];
    size_t base = 0;
    if (ends_in_number(name, &base))
    {
        return *name;
    }
    uint32_t alike = 0;
    uint32_t place = 0;   // which one of this very name it is, from 1
    for (size_t i = 0; i < names->size(); i++)
    {
        const std::string* other = &(*names)[i];
        size_t other_base = 0;
        bool same = *other == *name;
        bool numbered_alike = !same && ends_in_number(other, &other_base) && other_base == name->size() &&
                              other->compare(0, other_base, *name) == 0;
        alike += same || numbered_alike ? 1u : 0u;
        place += same && i <= index ? 1u : 0u;
    }
    if (alike < 2)
    {
        return *name;
    }
    // Its number: the place-th one that no name has already.
    std::string label;
    uint32_t number = 0;
    while (place > 0)
    {
        number++;
        label = *name + " " + std::to_string(number);
        place -= std::find(names->begin(), names->end(), label) == names->end() ? 1u : 0u;
    }
    return label;
}

std::string input_devices_label(const InputDevices* devices, uint32_t id)
{
    std::vector<std::string> names;
    size_t index = devices->devices.size();
    for (size_t i = 0; i < devices->devices.size(); i++)
    {
        names.push_back(devices->devices[i].name);
        index = devices->devices[i].id == id ? i : index;
    }
    return input_numbered_label(&names, index);
}

bool input_devices_looks_fake(const InputDevice* device)
{
    if (device->kind != InputDeviceKind::gamepad)
    {
        return false;
    }
    return !device->has_face_buttons || (device->axes_pinned_at_start && !device->axes_moved);
}

bool input_devices_ignored(const InputDevice* device)
{
    if (device->ignore != InputIgnore::automatic)
    {
        return device->ignore == InputIgnore::yes;
    }
    return input_devices_looks_fake(device);
}
