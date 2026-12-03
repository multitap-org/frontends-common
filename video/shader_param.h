#pragma once

// A shader preset's own parameters (#pragma parameter), as a frontend shows
// them. Vulkan's presets: librashader's list. OpenGL ES's own presets
// (.glpreset) declare none.

#include <string>
#include <vector>

struct ShaderParam
{
    std::string name;          // what set_param takes
    std::string description;   // its label
    float initial = 0.0f;      // the preset's value
    float minimum = 0.0f;
    float maximum = 0.0f;
    float step = 0.0f;
};

// In the order the preset's passes declare them, followed through #reference
// and #include: the library's list comes in no order. The ones not found go
// last, by name.
void shader_params_sort(std::vector<ShaderParam>* params, const char* preset_path);
