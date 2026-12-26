// The input router's per core / game remaps: core profiles, combos, macros,
// and the bindings a controller plays with (part of input_bindings.h; the
// rest: input_bindings.cpp).

#include "input_bindings.h"
#include "input_bindings_internal.h"

#include <cstdlib>

// ---------------------------------------------------------------------------
// Core profiles
// ---------------------------------------------------------------------------

// Its index in system->core_profiles, or -1.
static int32_t core_profile_index(const InputSystem* system, const char* core, const char* game, uint32_t device,
                                  const char* profile_id)
{
    for (size_t p = 0; p < system->core_profiles.size(); p++)
    {
        const InputCoreProfile* profile = &system->core_profiles[p];
        if (profile->device == device && profile->core == core && profile->game == game && profile->profile_id == profile_id)
        {
            return static_cast<int32_t>(p);
        }
    }
    return -1;
}

const InputCoreProfile* input_core_profile(const InputSystem* system, const char* core, const char* game, uint32_t device,
                                           const char* profile_id)
{
    int32_t index = core_profile_index(system, core, game, device, profile_id);
    return index >= 0 ? &system->core_profiles[static_cast<size_t>(index)] : nullptr;
}

InputCoreProfile* input_core_profile_for(InputSystem* system, const char* core, const char* game, uint32_t device,
                                         const char* profile_id)
{
    int32_t index = core_profile_index(system, core, game, device, profile_id);
    if (index >= 0)
    {
        return &system->core_profiles[static_cast<size_t>(index)];
    }
    InputCoreProfile profile = {};
    profile.core = core;
    profile.game = game;
    profile.device = device;
    profile.profile_id = profile_id;
    system->core_profiles.push_back(profile);
    return &system->core_profiles.back();
}

const InputCoreProfile* input_active_core_profile(const InputSystem* system, uint32_t controller, uint32_t port)
{
    if (system->core_name.empty() || port >= INPUT_PORT_COUNT || controller >= system->controllers.size())
    {
        return nullptr;
    }
    char part_id[INPUT_PART_ID_SIZE] = {};
    const char* id = input_controller_profile_id_text(system, controller, part_id, sizeof(part_id));
    const InputCoreProfile* profile = nullptr;
    if (!system->game_name.empty())
    {
        profile = input_core_profile(system, system->core_name.c_str(), system->game_name.c_str(), system->port_devices[port], id);
    }
    if (profile == nullptr)
    {
        profile = input_core_profile(system, system->core_name.c_str(), "", system->port_devices[port], id);
    }
    return profile;
}

void input_core_profile_remove(InputSystem* system, const InputCoreProfile* profile)
{
    for (size_t p = 0; p < system->core_profiles.size(); p++)
    {
        if (&system->core_profiles[p] == profile)
        {
            system->core_profiles.erase(system->core_profiles.begin() + static_cast<long>(p));
            return;
        }
    }
}

void input_core_profiles_move(InputSystem* system, const char* core, uint32_t from, uint32_t to)
{
    for (size_t p = 0; p < system->core_profiles.size(); p++)
    {
        InputCoreProfile* profile = &system->core_profiles[p];
        if (profile->core == core && profile->device == from &&
            core_profile_index(system, core, profile->game.c_str(), to, profile->profile_id.c_str()) < 0)
        {
            profile->device = to;
        }
    }
}

// ---------------------------------------------------------------------------
// Combos
// ---------------------------------------------------------------------------

const InputCombo* input_combo(const InputSystem* system, const char* core, const char* id)
{
    for (size_t c = 0; c < system->combos.size(); c++)
    {
        if (system->combos[c].core == core && system->combos[c].id == id)
        {
            return &system->combos[c];
        }
    }
    return nullptr;
}

InputCombo* input_combo_add(InputSystem* system, const char* core, const char* name, uint16_t buttons)
{
    // The next free "c<n>" of the core.
    unsigned long next = 1;
    for (size_t c = 0; c < system->combos.size(); c++)
    {
        const InputCombo* combo = &system->combos[c];
        if (combo->core == core && combo->id.size() > 1 && combo->id[0] == 'c')
        {
            unsigned long number = std::strtoul(combo->id.c_str() + 1, nullptr, 10);
            next = number >= next ? number + 1 : next;
        }
    }
    InputCombo combo = {};
    combo.core = core;
    combo.id = "c" + std::to_string(next);
    combo.name = name;
    combo.buttons = buttons;
    system->combos.push_back(combo);
    return &system->combos.back();
}

// A combo's or macro's bindings out of every remap of its core.
static void unbind_everywhere(InputSystem* system, const char* core, const char* id)
{
    for (size_t p = 0; p < system->core_profiles.size(); p++)
    {
        InputCoreProfile* profile = &system->core_profiles[p];
        if (profile->core != core)
        {
            continue;
        }
        for (size_t b = profile->combos.size(); b > 0; b--)
        {
            if (profile->combos[b - 1].combo == id)
            {
                profile->combos.erase(profile->combos.begin() + static_cast<long>(b - 1));
            }
        }
    }
}

void input_combo_remove(InputSystem* system, const char* core, const char* id)
{
    for (size_t c = 0; c < system->combos.size(); c++)
    {
        if (system->combos[c].core == core && system->combos[c].id == id)
        {
            system->combos.erase(system->combos.begin() + static_cast<long>(c));
            break;
        }
    }
    unbind_everywhere(system, core, id);
}

// ---------------------------------------------------------------------------
// Macros
// ---------------------------------------------------------------------------

const InputMacro* input_macro(const InputSystem* system, const char* core, const char* id)
{
    for (size_t m = 0; m < system->macros.size(); m++)
    {
        if (system->macros[m].core == core && system->macros[m].id == id)
        {
            return &system->macros[m];
        }
    }
    return nullptr;
}

InputMacro* input_macro_add(InputSystem* system, const char* core, const char* name)
{
    // The next free "m<n>" of the core.
    unsigned long next = 1;
    for (size_t m = 0; m < system->macros.size(); m++)
    {
        const InputMacro* macro = &system->macros[m];
        if (macro->core == core && macro->id.size() > 1 && macro->id[0] == 'm')
        {
            unsigned long number = std::strtoul(macro->id.c_str() + 1, nullptr, 10);
            next = number >= next ? number + 1 : next;
        }
    }
    InputMacro macro = {};
    macro.core = core;
    macro.id = "m" + std::to_string(next);
    macro.name = name;
    system->macros.push_back(macro);
    return &system->macros.back();
}

void input_macro_remove(InputSystem* system, const char* core, const char* id)
{
    for (size_t m = 0; m < system->macros.size(); m++)
    {
        if (system->macros[m].core == core && system->macros[m].id == id)
        {
            system->macros.erase(system->macros.begin() + static_cast<long>(m));
            break;
        }
    }
    unbind_everywhere(system, core, id);
}

uint32_t input_macro_frames(const InputMacro* macro)
{
    uint32_t total = 0;
    for (size_t s = 0; s < macro->steps.size(); s++)
    {
        total += macro->steps[s].frames;
    }
    return total;
}

// ---------------------------------------------------------------------------
// Effective bindings
// ---------------------------------------------------------------------------

void input_effective_bindings(const InputSystem* system, uint32_t controller, uint32_t port, InputBindingSet* out)
{
    if (controller >= system->controllers.size())
    {
        *out = InputBindingSet{};
        return;
    }
    *out = system->controllers[controller].bindings;
    const InputCoreProfile* profile = input_active_core_profile(system, controller, port);
    if (profile == nullptr || !profile->custom)
    {
        return;
    }
    for (size_t o = 0; o < profile->overrides.size(); o++)
    {
        const InputBindingOverride* change = &profile->overrides[o];
        if (!input_action_is_pad(change->action))
        {
            continue;
        }
        input_unbind_all(out, change->action);
        for (uint32_t s = 0; s < INPUT_SOURCES_PER_ACTION; s++)
        {
            input_bind(out, change->action, change->sources[s]);
        }
    }
}
