#pragma once

// A 2D color image in the GPU's own memory with a view of all of it: what the
// streaming texture, the picture's copy, the shader chain's images and the
// screen effect's target are made of. Its layout, its size and the UI's
// handle stay with whoever owns it.

#include <cstdint>

#include <vulkan/vulkan.h>

struct VulkanContext;

struct VulkanImage
{
    VkImage        handle = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView    view   = VK_NULL_HANDLE;
};

// Makes the image (UNDEFINED layout), its memory and its view. `opaque_view`:
// the view reads alpha as 1, for pictures whose alpha bits mean nothing (the
// GUI draws with blending on). `name` is for the log. False (logged) on
// failure: what was made stays in `image` for vk_image_destroy().
bool vk_image_create(VulkanImage* image, const VulkanContext* context, uint32_t width, uint32_t height, VkFormat format,
                     VkImageUsageFlags usage, bool opaque_view, const char* name);

// The GPU must be done with it. Safe on an empty or partially created image.
void vk_image_destroy(VulkanImage* image, const VulkanContext* context);
