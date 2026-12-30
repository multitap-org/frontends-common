// The input router's profiles (input.cfg's, in memory) and the controllers
// made from them (part of input_bindings.h; the rest: input_bindings.cpp).

#include "input_bindings.h"
#include "input_bindings_internal.h"

#include <cstdio>

// ---------------------------------------------------------------------------
// Profiles
// ---------------------------------------------------------------------------

// Its index in system->profiles, or -1.
static int32_t profile_index(const InputSystem* system, const char* id)
{
    for (size_t p = 0; p < system->profiles.size(); p++)
    {
        if (system->profiles[p].id == id)
        {
            return static_cast<int32_t>(p);
        }
    }
    return -1;
}

const InputProfile* input_profile(const InputSystem* system, const char* id)
{
    int32_t index = profile_index(system, id);
    return index >= 0 ? &system->profiles[static_cast<size_t>(index)] : nullptr;
}

InputProfile* input_profile_for(InputSystem* system, const char* id)
{
    int32_t index = profile_index(system, id);
    if (index >= 0)
    {
        return &system->profiles[static_cast<size_t>(index)];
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
    std::vector<std::string> names;
    for (size_t c = 0; c < system->controllers.size(); c++)
    {
        names.push_back(system->controllers[c].name);
    }
    return input_numbered_label(&names, controller);
}

// The profile id of a controller with nothing allocated (input reading calls
// it): the device's own text, a constant, or a keyboard part's written into
// `part_id`. Good while the device and `part_id` stay.
const char* input_controller_profile_id_text(const InputSystem* system, uint32_t controller, char* part_id,
                                             size_t part_id_size)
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
        return device->guid.c_str();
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
    if (part == 1)
    {
        return "keyboard";
    }
    std::snprintf(part_id, part_id_size, "keyboard.%u", static_cast<unsigned>(part));
    return part_id;
}

std::string input_controller_profile_id(const InputSystem* system, uint32_t controller)
{
    char part_id[INPUT_PART_ID_SIZE] = {};
    return input_controller_profile_id_text(system, controller, part_id, sizeof(part_id));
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
        const InputProfile* profile = input_profile(system, device->guid.c_str());
        InputDevice* writable = input_devices_find(&system->devices, device_id);
        if (profile != nullptr && writable != nullptr && profile->ignore != InputIgnore::automatic)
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
        const InputProfile* profile = input_profile(system, ("keyboard." + std::to_string(part)).c_str());
        if (profile == nullptr)
        {
            break;
        }
        add_from_profile(system, device, profile);
    }
}
