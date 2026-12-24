// A 2D color image, its memory and its view (vk_image.h).

#include "vk_image.h"

#include <SDL3/SDL_log.h>

#include "vk_context.h"

bool vk_image_create(VulkanImage* image, const VulkanContext* context, uint32_t width, uint32_t height, VkFormat format,
                     VkImageUsageFlags usage, bool opaque_view, const char* name)
{
    VkImageCreateInfo image_info = {
        .sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType     = VK_IMAGE_TYPE_2D,
        .format        = format,
        .extent        = { width, height, 1 },
        .mipLevels     = 1,
        .arrayLayers   = 1,
        .samples       = VK_SAMPLE_COUNT_1_BIT,
        .tiling        = VK_IMAGE_TILING_OPTIMAL,
        .usage         = usage,
        .sharingMode   = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    if (!vk_succeeded(vkCreateImage(context->device, &image_info, nullptr, &image->handle), name))
    {
        return false;
    }

    VkMemoryRequirements requirements = {};
    vkGetImageMemoryRequirements(context->device, image->handle, &requirements);
    uint32_t type_index = 0;
    if (!vulkan_find_memory_type(context, requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &type_index))
    {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "%s: no device-local memory for the image", name);
        return false;
    }
    VkMemoryAllocateInfo allocate_info = {
        .sType           = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize  = requirements.size,
        .memoryTypeIndex = type_index,
    };
    if (!vk_succeeded(vkAllocateMemory(context->device, &allocate_info, nullptr, &image->memory), name) ||
        !vk_succeeded(vkBindImageMemory(context->device, image->handle, image->memory, 0), name))
    {
        return false;
    }

    VkImageViewCreateInfo view_info = {
        .sType    = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image    = image->handle,
        .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format   = format,
        .components = { VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY,
                        opaque_view ? VK_COMPONENT_SWIZZLE_ONE : VK_COMPONENT_SWIZZLE_IDENTITY },
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 },
    };
    return vk_succeeded(vkCreateImageView(context->device, &view_info, nullptr, &image->view), name);
}

void vk_image_destroy(VulkanImage* image, const VulkanContext* context)
{
    if (image->view != VK_NULL_HANDLE)
    {
        vkDestroyImageView(context->device, image->view, nullptr);
    }
    if (image->handle != VK_NULL_HANDLE)
    {
        vkDestroyImage(context->device, image->handle, nullptr);
    }
    if (image->memory != VK_NULL_HANDLE)
    {
        vkFreeMemory(context->device, image->memory, nullptr);
    }
    *image = VulkanImage{};
}
