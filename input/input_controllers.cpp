// The input router's profiles (input.cfg's, in memory) and the controllers
// made from them (part of input_bindings.h; the rest: input_bindings.cpp).

#include "input_bindings.h"

// ---------------------------------------------------------------------------
// Profiles
// ---------------------------------------------------------------------------

const InputProfile* input_profile(const InputSystem* system, const std::string& id)
{
    for (size_t p = 0; p < system->profiles.size(); p++)
    {
        if (system->profiles[p].id == id)
        {
            return &system->profiles[p];
        }
    }
    return nullptr;
}

InputProfile* input_profile_for(InputSystem* system, const std::string& id)
{
    for (size_t p = 0; p < system->profiles.size(); p++)
    {
        if (system->profiles[p].id == id)
        {
            return &system->profiles[p];
        }
    }
    InputProfile profile = {};
    profile.id = id;
    system->profiles.push_back(profile);
    return &system->profiles.back();
}

// ---------------------------------------------------------------------------
// Controllers
// ---------------------------------------------------------------------------

uint32_t input_add_controller(InputSystem* system, uint32_t device_id, const char* name, const InputBindingSet* bindings)
{
    InputController controller = {};
    controller.device_id = device_id;
    controller.name = name;
    controller.bindings = *bindings;
    system->controllers.push_back(controller);
    return static_cast<uint32_t>(system->controllers.size() - 1);
}

int32_t input_first_controller(const InputSystem* system, uint32_t device_id)
{
    for (size_t c = 0; c < system->controllers.size(); c++)
    {
        if (system->controllers[c].device_id == device_id)
        {
            return static_cast<int32_t>(c);
        }
    }
    return -1;
}

std::string input_controller_label(const InputSystem* system, uint32_t controller)
{
    if (controller >= system->controllers.size())
    {
        return "";
    }
    const std::string& name = system->controllers[controller].name;
    size_t space = name.find_last_of(' ');
    bool numbered = space != std::string::npos && space + 1 < name.size() &&
                    name.find_first_not_of("0123456789", space + 1) == std::string::npos;
    if (numbered)
    {
        return name;
    }
    // The first of a name has none; the next ones are 2, 3... (DUALSENSE,
    // DUALSENSE 2: Andrés, 2026-12-08, so two pads never look like one
    // device's MULTIPORT copies).
    uint32_t number = 1;
    for (uint32_t c = 0; c < controller; c++)
    {
        number += system->controllers[c].name == name ? 1u : 0u;
    }
    return number == 1 ? name : name + " " + std::to_string(number);
}

std::string input_controller_profile_id(const InputSystem* system, uint32_t controller)
{
    if (controller >= system->controllers.size())
    {
        return "";
    }
    uint32_t device_id = system->controllers[controller].device_id;
    const InputDevice* device = input_devices_find_const(&system->devices, device_id);
    if (device == nullptr)
    {
        return "";
    }
    if (device->kind == InputDeviceKind::gamepad)
    {
        return device->guid;
    }
    if (device->kind == InputDeviceKind::mouse)
    {
        return "mouse";
    }
    uint32_t part = 1;
    for (uint32_t c = 0; c < controller; c++)
    {
        part += system->controllers[c].device_id == device_id ? 1u : 0u;
    }
    return part == 1 ? std::string("keyboard") : "keyboard." + std::to_string(part);
}

void input_remove_controller(InputSystem* system, uint32_t controller)
{
    if (controller >= system->controllers.size())
    {
        return;
    }
    input_leave(system, controller);
    system->controllers.erase(system->controllers.begin() + static_cast<long>(controller));
    for (uint32_t p = 0; p < INPUT_PORT_COUNT; p++)
    {
        for (size_t m = 0; m < system->ports[p].size(); m++)
        {
            if (system->ports[p][m] > controller)
            {
                system->ports[p][m]--;
            }
        }
    }
}

// ---------------------------------------------------------------------------
// A device's controllers
// ---------------------------------------------------------------------------

static void add_from_profile(InputSystem* system, const InputDevice* device, const InputProfile* profile)
{
    InputBindingSet bindings = {};
    input_default_bindings_for(device, &bindings);
    std::string name = device->name;
    int32_t deadzone = -1;
    if (profile != nullptr)
    {
        for (size_t o = 0; o < profile->overrides.size(); o++)
        {
            const InputBindingOverride* change = &profile->overrides[o];
            input_unbind_all(&bindings, change->action);
            for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
            {
                input_bind(&bindings, change->action, change->sources[s]);
            }
        }
        name = profile->name.empty() ? name : profile->name;
        deadzone = profile->deadzone_percent;
    }
    uint32_t index = input_add_controller(system, device->id, name.c_str(), &bindings);
    if (profile != nullptr)
    {
        system->controllers[index].hotkey_mode = profile->hotkey_mode;
    }
    if (deadzone >= 0 && deadzone < 100)
    {
        system->controllers[index].deadzone = static_cast<float>(deadzone) / 100.0f;
    }
}

void input_add_controllers_for_device(InputSystem* system, uint32_t device_id)
{
    const InputDevice* device = input_devices_find_const(&system->devices, device_id);
    if (device == nullptr || input_first_controller(system, device_id) >= 0)
    {
        return;
    }
    if (device->kind == InputDeviceKind::gamepad)
    {
        const InputProfile* profile = input_profile(system, device->guid);
        InputDevice* writable = input_devices_find(&system->devices, device_id);
        if (profile != nullptr && writable != nullptr)
        {
            writable->ignore = profile->ignore;
        }
        add_from_profile(system, device, profile);
        return;
    }
    if (device->kind == InputDeviceKind::mouse)
    {
        add_from_profile(system, device, input_profile(system, "mouse"));   // (every mouse: one profile)
        return;
    }
    // The keyboard: "keyboard", then "keyboard.2", "keyboard.3"... while they exist.
    add_from_profile(system, device, input_profile(system, "keyboard"));
    for (uint32_t part = 2; part < 64; part++)
    {
        const InputProfile* profile = input_profile(system, "keyboard." + std::to_string(part));
        if (profile == nullptr)
        {
            break;
        }
        add_from_profile(system, device, profile);
    }
}
