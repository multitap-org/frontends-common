#pragma once

// RetroArch slang shader presets (.slangp) on the core's picture, through
// librashader (deps/librashader: its MIT C header; the library itself is
// MPL-2.0 / GPL-3.0 and is loaded at run time, never linked). Without the
// library there is no chain and the picture is drawn as before (vk_picture.h).
//
// A chain has two stages, each a librashader filter chain from its own
// preset; either may be empty. The frontend decides what they are (piccolo:
// stage 0 = its pass 0, the picture controls at the core's resolution; stage
// 1 = the chosen preset, or its own final scale). Two chains instead of one
// merged preset: a preset is used as it is, never rewritten. Per frame:
//
//   core texture (streaming, bigger than the frame)
//     -> input: a nearest blit of the shown part (crop included), exact size,
//        B8G8R8A8. librashader samples its whole input image, so it must not
//        contain anything outside the picture. Also converts R5G6B5 etc.
//     -> stage 0 -> middle: the input's size (only when both stages are used)
//     -> the VHS pass, only while it plays (ShaderChainVhs)
//     -> stage 1
//     -> output: the picture's size in window pixels, B8G8R8A8
//     -> drawn 1:1 by the GUI, like vk_picture.h (behind the UI or in a window)
//
// Stage 1's presets see stage 0's output as their Original (and its history),
// which is what they should shade: the picture with its colors corrected.
//
// Each frame, in this order (same places as vk_picture.h's):
//   shader_chain_prepare()   while building the UI (may recreate the images,
//                            which waits for the GPU; only when sizes change)
//   shader_chain_shown_image()  what the GUI draws (shown_image.h)
//   shader_chain_record()    after the texture upload, before rendering starts

#include <cstdint>
#include <string>
#include <vector>

#include <vulkan/vulkan.h>

#include "librashader.h"   // LIBRA_RUNTIME_VULKAN is set by CMake

#include "dynamic_library.h"
#include "shader_library.h"
#include "shader_param.h"
#include "shown_image.h"
#include "viewport.h"
#include "vk_context.h"
#include "vk_screen_effect.h"
#include "vk_texture.h"

struct VulkanContext;

// An image the chain owns (its input or its output).
struct ShaderChainImage
{
    VkImage        image        = VK_NULL_HANDLE;
    VkDeviceMemory image_memory = VK_NULL_HANDLE;
    VkImageView    view         = VK_NULL_HANDLE;
    VkImageLayout  layout       = VK_IMAGE_LAYOUT_UNDEFINED;
    uint32_t       width        = 0;
    uint32_t       height       = 0;
    uint64_t       texture_id   = 0;   // the UI's handle (the output only; ui_texture_add_vulkan)
};

constexpr uint32_t SHADER_CHAIN_STAGES = 2;

struct ShaderStage
{
    libra_vk_filter_chain_t chain = nullptr;
    std::string preset_path;     // the loaded preset ("" = none)
    std::vector<ShaderParam> params;   // the preset's own (librashader's list)
    std::string failed_path;     // the last preset that failed to load (not retried every frame)
    uint64_t frame_count = 0;    // frames rendered through it (shaders animate with it)
};

struct ShaderChain
{
    ShaderStage stages[SHADER_CHAIN_STAGES] = {};

    ShaderChainImage input  = {};
    ShaderChainImage middle = {};   // stage 0's result; has a UI texture handle (drawable by the frontend)
    ShaderChainImage output = {};

    // What this frame draws (set by shader_chain_prepare).
    ViewportResult viewport = {};
    bool           ready    = false;

    // From the context (shader_chain_prepare): how shader_chain_record records
    // its barriers (vk_barrier.h: synchronization2 on the 1.3 path, classic
    // barriers on the 1.1 one, where vkCmdPipelineBarrier2 doesn't exist).
    VulkanPath                path     = VulkanPath::vulkan_1_3;
    PFN_vkCmdPipelineBarrier2 barrier2 = nullptr;
};

// Loads `preset_path` (a .slangp) into stage `stage` (0 or 1), replacing what
// it had. Waits for the GPU. False (logged) if the library isn't loaded or the
// preset fails; the stage is then empty (and failed_path set).
bool shader_chain_load(ShaderChain* chain, const ShaderLibrary* library, const VulkanContext* context, uint32_t stage,
                       const char* preset_path);

// Empties one stage. Waits for the GPU when it had a chain.
void shader_chain_clear(ShaderChain* chain, const ShaderLibrary* library, const VulkanContext* context, uint32_t stage);

// Frees everything. Waits for the GPU. Safe on an empty chain.
void shader_chain_destroy(ShaderChain* chain, const ShaderLibrary* library, const VulkanContext* context);

// Sets a preset parameter (#pragma parameter) of one stage. False if the
// stage is empty or has no parameter by that name.
bool shader_chain_set_param(ShaderChain* chain, const ShaderLibrary* library, uint32_t stage, const char* name,
                            float value);

// Decides what this frame draws. False: draw with vk_picture.h instead (no
// chain, no picture yet, or the images couldn't be made).
bool shader_chain_prepare(ShaderChain* chain, const VulkanContext* context, const StreamingTexture* source,
                          const ViewportResult* viewport);

// What the GUI draws: the output, 1:1 (shown_image.h); the viewport's (0, 0)
// is at (origin_x, origin_y).
bool shader_chain_shown_image(const ShaderChain* chain, float origin_x, float origin_y, ShownImage* image);

// The VHS pass between the stages (vhs_params.h): the picture with its colors
// corrected goes through `pass` (prepared at the source's shown size) and stage 1
// shades the result. With one stage only, it goes before that one.
struct ShaderChainVhs
{
    ScreenEffect*        pass        = nullptr;
    const VulkanContext* context     = nullptr;
    const VhsParams*     params      = nullptr;
    uint32_t             frame_index = 0;   // renderer_frame_index()
};

// Records the input copy and the stages' passes into `command_buffer`
// (outside a rendering pass, after the source's upload). `vhs`: nullptr for none.
void shader_chain_record(ShaderChain* chain, const ShaderLibrary* library, VkCommandBuffer command_buffer,
                         StreamingTexture* source, const ShaderChainVhs* vhs);
