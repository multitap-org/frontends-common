// Binding by pressing: the next control pressed on a device (InputCapture;
// part of input_bindings.h, the rest of the router: input_bindings.cpp).

#include "input_bindings.h"

void input_capture_begin(InputSystem* system, uint32_t device_id)
{
    InputCapture* capture = &system->capture;
    *capture = InputCapture{};
    const InputDevice* device = input_devices_find_const(&system->devices, device_id);
    if (device == nullptr)
    {
        return;
    }
    capture->active = true;
    capture->device_id = device_id;
    for (uint32_t code = 0; code < INPUT_KEY_COUNT; code++)
    {
        capture->held_at_start[code] = device->held[code];
    }
    for (uint32_t a = 0; a < INPUT_AXIS_COUNT; a++)
    {
        capture->plus_at_start[a] = device->axes[a] > 0.5f;
        capture->minus_at_start[a] = device->axes[a] < -0.5f;
    }
}

// Shift, Ctrl, Alt and the system key, left and right (their HID usages), and
// the AltGr some systems have as a key of its own.
static bool is_modifier(uint32_t code)
{
    constexpr uint32_t FIRST = 224, LAST = 231, ALT_GR = 257;
    return (code >= FIRST && code <= LAST) || code == ALT_GR;
}

// The first control pressed since the capture started (nothing taken yet). On
// a keyboard a modifier only when nothing else is: it is there to type the
// other key, which is then the character it types with it.
static bool capture_pressed(InputCapture* capture, const InputDevice* device, InputSource* source)
{
    bool keyboard = device->kind == InputDeviceKind::keyboard;
    uint32_t modifier = 0;
    for (uint32_t code = 0; code < INPUT_KEY_COUNT; code++)
    {
        if (device->held[code] == 0 && device->tapped[code] == 0)
        {
            capture->held_at_start[code] = 0;   // let go: a new press of it counts
            continue;
        }
        if (capture->held_at_start[code] == 0 && keyboard && is_modifier(code))
        {
            // (The last one: a system may say AltGr as Left Ctrl and Right Alt.)
            modifier = device->held[code] != 0 ? code : modifier;
            continue;
        }
        if (capture->held_at_start[code] == 0)
        {
            source->type = keyboard                                  ? InputSourceType::key
                           : device->kind == InputDeviceKind::mouse ? InputSourceType::mouse
                                                                    : InputSourceType::button;
            bool typed = keyboard && device->typed_code != 0 && device->typed_key == code;
            source->code = typed ? device->typed_code : static_cast<uint16_t>(code);
            return true;
        }
    }
    if (modifier != 0)
    {
        source->type = InputSourceType::key;
        source->code = static_cast<uint16_t>(modifier);
        return true;
    }
    for (uint32_t a = 0; a < INPUT_AXIS_COUNT; a++)
    {
        float value = device->axes[a];
        capture->plus_at_start[a] = capture->plus_at_start[a] && value > 0.5f;     // let go: counts again
        capture->minus_at_start[a] = capture->minus_at_start[a] && value < -0.5f;
        bool plus = value > 0.5f && !capture->plus_at_start[a];
        bool minus = value < -0.5f && !capture->minus_at_start[a];
        if (plus || minus)
        {
            source->type = plus ? InputSourceType::axis_plus : InputSourceType::axis_minus;
            source->code = static_cast<uint16_t>(a);
            return true;
        }
    }
    return false;
}

bool input_capture_poll(InputSystem* system, uint64_t now_ms, InputSource* source)
{
    InputCapture* capture = &system->capture;
    const InputDevice* device = input_devices_find_const(&system->devices, capture->device_id);
    if (!capture->active || device == nullptr || !device->connected)
    {
        return false;
    }
    InputSource found = {};
    if (!capture_pressed(capture, device, &found))
    {
        capture->candidate = InputSource{};   // let go before it was taken
        return false;
    }
    // A gamepad's or mouse's control once held (a click mustn't bind at
    // once: it may be for the window), a modifier too (it may be for the next
    // key); any other key, or a wheel notch, at once.
    bool wheel = found.type == InputSourceType::mouse && found.code >= static_cast<uint16_t>(InputMouseButton::wheel_up);
    bool key = device->kind == InputDeviceKind::keyboard && !is_modifier(found.code);
    if (!key && !wheel)
    {
        if (!input_source_equal(capture->candidate, found))   // (another one, or the first)
        {
            capture->candidate = found;
            capture->candidate_since_ms = now_ms;
            return false;
        }
        if (now_ms - capture->candidate_since_ms < system->settings.hold_ms)
        {
            return false;
        }
    }
    *source = found;
    capture->candidate = InputSource{};
    capture->active = false;
    return true;
}

bool input_capture_candidate(const InputSystem* system, InputSource* source)
{
    const InputCapture* capture = &system->capture;
    if (!capture->active || capture->candidate.type == InputSourceType::none)
    {
        return false;
    }
    *source = capture->candidate;
    return true;
}

float input_capture_hold_progress(const InputSystem* system, uint64_t now_ms)
{
    const InputCapture* capture = &system->capture;
    if (!capture->active || capture->candidate.type == InputSourceType::none)
    {
        return 0.0f;
    }
    uint64_t held = now_ms - capture->candidate_since_ms;
    uint64_t needed = system->settings.hold_ms > 0 ? system->settings.hold_ms : 1;
    return held >= needed ? 1.0f : static_cast<float>(held) / static_cast<float>(needed);
}

void input_capture_cancel(InputSystem* system)
{
    system->capture.active = false;
}
