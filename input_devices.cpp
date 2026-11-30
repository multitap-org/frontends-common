// Devices' raw state: added, found, fed (keys, buttons, axes, a RetroPad, a
// mouse), released, the end of a frame, looks fake / ignored. See
// input_devices.h; sources (one control on a device) are in input_sources.cpp.

#include "input_devices.h"

#include <cstring>

static void release(InputDevice* device)
{
    std::memset(device->held, 0, sizeof(device->held));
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
    device->axes[index] = value;
}

void input_devices_add_motion(InputDevices* devices, uint32_t id, float dx, float dy)
{
    InputDevice* device = input_devices_find(devices, id);
    if (device != nullptr)
    {
        device->motion_x += dx;
        device->motion_y += dy;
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
