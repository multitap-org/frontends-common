// The host's side of net_settings.h: what a client may see and change of the
// host's settings (describe, values, apply), over Settings and Localization.
// The messages' codec is net_settings.cpp.

#include "net_settings.h"

#include <cstdio>

static std::string real_text(double value)
{
    char text[32];
    std::snprintf(text, sizeof(text), "%g", value);
    return text;
}

static std::string label_text(const Localization* strings, uint32_t id)
{
    return id == SETTING_NO_TEXT ? std::string() : std::string(localization_get(strings, id));
}

bool net_settings_describe(const Settings* settings, const Localization* strings, const char* key, NetSetting* setting)
{
    const SettingDescriptor* descriptor = settings_find(settings, key);
    if (descriptor == nullptr)
    {
        return false;
    }
    setting->type = descriptor->type;
    setting->flags = descriptor->overridable ? NET_SETTING_OVERRIDABLE : 0;
    setting->label = label_text(strings, descriptor->label);
    setting->help = label_text(strings, descriptor->help);
    setting->min = descriptor->min;
    setting->max = descriptor->max;
    setting->step = descriptor->step;
    if (descriptor->type == SettingType::real)
    {
        setting->min_real = real_text(descriptor->min_real);
        setting->max_real = real_text(descriptor->max_real);
        setting->step_real = real_text(descriptor->step_real);
    }
    setting->choices.clear();
    for (uint32_t i = 0; i < descriptor->value_count; i++)
    {
        NetSettingChoice choice;
        choice.key = descriptor->values[i].key;
        choice.label = label_text(strings, descriptor->values[i].label);
        setting->choices.push_back(choice);
    }
    net_settings_values(settings, key, &setting->values);
    return true;
}

static void layer_value(const Settings* settings, SettingLayer layer, const char* key, uint8_t bit, uint8_t* set,
                        std::string* out)
{
    const char* value = settings_get_layer(settings, layer, key);
    if (value != nullptr)
    {
        *set = static_cast<uint8_t>(*set | bit);
        *out = value;
    }
    else
    {
        out->clear();
    }
}

void net_settings_values(const Settings* settings, const char* key, NetSettingValues* values)
{
    values->key = key;
    values->set = 0;
    layer_value(settings, SettingLayer::global, key, 1, &values->set, &values->global);
    // A layer that doesn't exist now (no core / game running) has nothing.
    if (!settings->core_section.empty())
    {
        layer_value(settings, SettingLayer::core, key, 2, &values->set, &values->core);
    }
    else
    {
        values->core.clear();
    }
    if (!settings->game_section.empty())
    {
        layer_value(settings, SettingLayer::game, key, 4, &values->set, &values->game);
    }
    else
    {
        values->game.clear();
    }
    SettingLayer source = SettingLayer::defaults;
    const char* effective = settings_get(settings, key, &source);
    values->effective = effective != nullptr ? effective : "";
    // The folder's layer isn't in the protocol (a device that doesn't know it would
    // refuse the whole message): shown as the core's, with the value in use.
    source = source == SettingLayer::folder ? SettingLayer::core : source;
    values->source = static_cast<uint8_t>(source);
}

NetContentStatus net_settings_apply(Settings* settings, SettingLayer layer, bool reset, const char* key,
                                    const char* value)
{
    if (settings_find(settings, key) == nullptr)
    {
        return NetContentStatus::not_found;
    }
    if (reset)
    {
        if (layer == SettingLayer::defaults ||
            (layer == SettingLayer::core && settings->core_section.empty()) ||
            (layer == SettingLayer::folder && settings->folder_section.empty()) ||
            (layer == SettingLayer::game && settings->game_section.empty()))
        {
            return NetContentStatus::refused;
        }
        settings_reset(settings, layer, key);
        return NetContentStatus::ok;
    }
    // settings_set refuses (and logs) invalid values, global-only settings
    // outside the global layer and layers that don't exist now.
    return settings_set(settings, layer, key, value) ? NetContentStatus::ok : NetContentStatus::refused;
}
