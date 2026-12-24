#pragma once

// What the shader chains of both APIs share (vk_shader_chain.h,
// gl_shader_chain.h): how many stages they have, and how a preset names and
// reads its files. No Vulkan or OpenGL here.

#include <cstdint>
#include <string>

// Stage 0 is the frontend's own pass, stage 1 the chosen preset.
constexpr uint32_t SHADER_CHAIN_STAGES = 2;

// `path` as the file `preset` (or a shader it includes) means it: relative to
// that file's folder. Absolute paths ("/...", "C:\...", "C:/...") stay as they are.
void shader_path_beside(const char* preset, const char* path, std::string* out);

// A text file, whole. False (logged) when it can't be read.
bool shader_read_text(const char* path, std::string* text);
