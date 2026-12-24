// StreamingTexture: a texture the CPU updates every frame (vk_texture.h).

#include "vk_texture.h"

#include <cstring>

#include <SDL3/SDL_log.h>

#include "vk_barrier.h"
#include "vk_context.h"

// ---------------------------------------------------------------------------
// Create / destroy
// ---------------------------------------------------------------------------

static bool allocate_memory(const VulkanContext* context, VkMemoryRequirements requirements,
                            VkMemoryPropertyFlags properties, VkDeviceMemory* memory, const char* what)
{
    uint32_t type_index = 0;
    if (!vulkan_find_memory_type(context, requirements.memoryTypeBits, properties, &type_index))
    {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "No suitable memory type for %s", what);
        return false;
    }

    VkMemoryAllocateInfo allocate_info = {
        .sType           = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize  = requirements.size,
        .memoryTypeIndex = type_index,
    };
    return vk_succeeded(vkAllocateMemory(context->device, &allocate_info, nullptr, memory), what);
}

static uint32_t format_bytes_per_pixel(VkFormat format)
{
    switch (format)
    {
        case VK_FORMAT_B8G8R8A8_UNORM:         return 4;
        case VK_FORMAT_R5G6B5_UNORM_PACK16:    return 2;
        case VK_FORMAT_A1R5G5B5_UNORM_PACK16:  return 2;
        default:                               return 0;
    }
}

bool streaming_texture_format_supported(const VulkanContext* context, VkFormat format)
{
    if (format_bytes_per_pixel(format) == 0)
    {
        return false;
    }
    VkFormatProperties properties = {};
    vkGetPhysicalDeviceFormatProperties(context->physical_device, format, &properties);
    VkFormatFeatureFlags needed = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
                                  VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    return (properties.optimalTilingFeatures & needed) == needed;
}

static bool create_staging_buffer(StreamingTexture* texture, const VulkanContext* context, uint32_t slot)
{
    VkBufferCreateInfo buffer_info = {
        .sType       = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size        = static_cast<VkDeviceSize>(texture->capacity_width) * texture->capacity_height * texture->bytes_per_pixel,
        .usage       = VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };
    if (!vk_succeeded(vkCreateBuffer(context->device, &buffer_info, nullptr, &texture->staging[slot]), "vkCreateBuffer (staging)"))
    {
        return false;
    }

    VkMemoryRequirements requirements = {};
    vkGetBufferMemoryRequirements(context->device, texture->staging[slot], &requirements);

    // Host-coherent: our memcpy is visible to the GPU without a flush.
    if (!allocate_memory(context, requirements, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                         &texture->staging_memory[slot], "vkAllocateMemory (staging)"))
    {
        return false;
    }
    if (!vk_succeeded(vkBindBufferMemory(context->device, texture->staging[slot], texture->staging_memory[slot], 0),
                      "vkBindBufferMemory (staging)"))
    {
        return false;
    }
    return vk_succeeded(vkMapMemory(context->device, texture->staging_memory[slot], 0, VK_WHOLE_SIZE, 0,
                                    &texture->staging_mapped[slot]),
                        "vkMapMemory (staging)");
}

bool streaming_texture_create_format(StreamingTexture* texture, const VulkanContext* context, uint32_t width,
                                     uint32_t height, VkFormat format, bool opaque)
{
    *texture = StreamingTexture{};
    texture->path = context->path;
    texture->barrier2 = context->cmd_pipeline_barrier2;
    texture->capacity_width = width;
    texture->capacity_height = height;
    texture->format = format;
    texture->bytes_per_pixel = format_bytes_per_pixel(format);

    if (texture->bytes_per_pixel == 0)
    {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "Streaming texture: unsupported format %d", static_cast<int>(format));
        return false;
    }

    if (width == 0 || height == 0)
    {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "Streaming texture needs a non-zero size");
        return false;
    }
    // TRANSFER_SRC: vk_picture.h blits from it for the bilinear filters.
    VkImageUsageFlags usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    if (!vk_image_create(&texture->image, context, width, height, format, usage, opaque, "Streaming texture"))
    {
        streaming_texture_destroy(texture, context);
        return false;
    }
    for (uint32_t slot = 0; slot < FRAMES_IN_FLIGHT; slot++)
    {
        if (!create_staging_buffer(texture, context, slot))
        {
            streaming_texture_destroy(texture, context);
            return false;
        }
    }
    return true;
}

void streaming_texture_destroy(StreamingTexture* texture, const VulkanContext* context)
{
    if (context->device == VK_NULL_HANDLE)
    {
        return;
    }

    for (uint32_t slot = 0; slot < FRAMES_IN_FLIGHT; slot++)
    {
        if (texture->staging_mapped[slot] != nullptr)
        {
            vkUnmapMemory(context->device, texture->staging_memory[slot]);
        }
        if (texture->staging[slot] != VK_NULL_HANDLE)
        {
            vkDestroyBuffer(context->device, texture->staging[slot], nullptr);
        }
        if (texture->staging_memory[slot] != VK_NULL_HANDLE)
        {
            vkFreeMemory(context->device, texture->staging_memory[slot], nullptr);
        }
    }
    vk_image_destroy(&texture->image, context);
    *texture = StreamingTexture{};
}

// ---------------------------------------------------------------------------
// Upload
// ---------------------------------------------------------------------------

bool streaming_texture_upload(StreamingTexture* texture, VkCommandBuffer command_buffer, uint32_t frame_index,
                              const void* pixels, uint32_t width, uint32_t height)
{
    if (width == 0 || height == 0 || width > texture->capacity_width || height > texture->capacity_height ||
        frame_index >= FRAMES_IN_FLIGHT)
    {
        return false;
    }

    // 1. CPU: into this slot's staging buffer. The renderer already waited for
    //    this slot's fence, so the GPU is done with the previous copy from it.
    std::memcpy(texture->staging_mapped[frame_index], pixels, static_cast<size_t>(width) * height * texture->bytes_per_pixel);

    // 2. GPU: make the image writable. Earlier frames may still be sampling it
    //    in their fragment shaders (the write must wait for those reads).
    bool first_use = texture->layout == VK_IMAGE_LAYOUT_UNDEFINED;
    VkImageMemoryBarrier2 to_transfer = {
        .sType         = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
        .srcStageMask  = first_use ? VK_PIPELINE_STAGE_2_NONE : VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
        .srcAccessMask = first_use ? VK_ACCESS_2_NONE : VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
        .dstStageMask  = VK_PIPELINE_STAGE_2_COPY_BIT,
        .dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
        .oldLayout     = texture->layout,
        .newLayout     = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image         = texture->image.handle,
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
    };
    vk_cmd_image_barriers(command_buffer, texture->path, texture->barrier2, &to_transfer, 1);

    // 3. GPU: copy the frame into the top-left corner of the image.
    VkBufferImageCopy region = {
        .bufferOffset      = 0,
        .bufferRowLength   = width,    // tightly packed rows
        .bufferImageHeight = height,
        .imageSubresource  = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .imageOffset       = { 0, 0, 0 },
        .imageExtent       = { width, height, 1 },
    };
    vkCmdCopyBufferToImage(command_buffer, texture->staging[frame_index], texture->image.handle,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

    // 4. GPU: make the image readable by the fragment shader that draws it.
    VkImageMemoryBarrier2 to_shader = {
        .sType         = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
        .srcStageMask  = VK_PIPELINE_STAGE_2_COPY_BIT,
        .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
        .dstStageMask  = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
        .dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
        .oldLayout     = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .newLayout     = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image         = texture->image.handle,
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
    };
    vk_cmd_image_barriers(command_buffer, texture->path, texture->barrier2, &to_shader, 1);

    texture->layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    texture->content_width = width;
    texture->content_height = height;
    texture->has_content = true;
    return true;
}

// ---------------------------------------------------------------------------
// The shown part, copied to another image
// ---------------------------------------------------------------------------

void vk_blit_shown_part(VkCommandBuffer command_buffer, VulkanPath path, PFN_vkCmdPipelineBarrier2 barrier2,
                        StreamingTexture* source, const ViewportResult* viewport, const ShownPartTarget* target,
                        const VkImageMemoryBarrier2* also_after)
{
    // Source: readable by the blit. Its last writer was this or an earlier
    // frame's upload copy; its last readers, earlier frames' fragment shaders.
    // Target: writable. Earlier frames may still be reading it, so the blit
    // waits for its readers' stages.
    VkImageMemoryBarrier2 before[2] = {
        {
            .sType         = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .srcStageMask  = VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
            .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
            .dstStageMask  = VK_PIPELINE_STAGE_2_BLIT_BIT,
            .dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT,
            .oldLayout     = source->layout,
            .newLayout     = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image         = source->image.handle,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
        },
        {
            .sType         = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .srcStageMask  = target->first_use ? VK_PIPELINE_STAGE_2_NONE : target->readers,
            .srcAccessMask = target->first_use ? VK_ACCESS_2_NONE : target->wait_access,
            .dstStageMask  = VK_PIPELINE_STAGE_2_BLIT_BIT,
            .dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
            .oldLayout     = target->old_layout,
            .newLayout     = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image         = target->image,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
        },
    };
    vk_cmd_image_barriers(command_buffer, path, barrier2, before, 2);

    // A blit, not a copy: it converts a core's native format (R5G6B5...) into
    // ours. Nearest: the target is a whole multiple of the shown part (often
    // the same size), so every source pixel becomes an exact block.
    VkImageBlit region = {
        .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .srcOffsets = {
            { static_cast<int32_t>(viewport->source_x), static_cast<int32_t>(viewport->source_y), 0 },
            { static_cast<int32_t>(viewport->source_x + viewport->source_width),
              static_cast<int32_t>(viewport->source_y + viewport->source_height), 1 },
        },
        .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
        .dstOffsets = {
            { 0, 0, 0 },
            { static_cast<int32_t>(target->width), static_cast<int32_t>(target->height), 1 },
        },
    };
    vkCmdBlitImage(command_buffer, source->image.handle, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, target->image,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region, VK_FILTER_NEAREST);

    // Source back to being sampled: the next upload waits on the fragment
    // stage, which this barrier chains after the blit. Target: its readers see
    // what the blit wrote.
    VkImageMemoryBarrier2 after[3] = {
        {
            .sType         = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .srcStageMask  = VK_PIPELINE_STAGE_2_BLIT_BIT,
            .srcAccessMask = VK_ACCESS_2_NONE,
            .dstStageMask  = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
            .dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
            .oldLayout     = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            .newLayout     = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image         = source->image.handle,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
        },
        {
            .sType         = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .srcStageMask  = VK_PIPELINE_STAGE_2_BLIT_BIT,
            .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
            .dstStageMask  = target->readers,
            .dstAccessMask = target->read_access,
            .oldLayout     = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .newLayout     = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image         = target->image,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
        },
    };
    uint32_t after_count = 2;
    if (also_after != nullptr)
    {
        after[after_count] = *also_after;
        after_count++;
    }
    vk_cmd_image_barriers(command_buffer, path, barrier2, after, after_count);
    source->layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
}
