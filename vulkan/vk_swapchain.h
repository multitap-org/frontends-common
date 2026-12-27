#pragma once

// Swapchain for the main window.
//
// Synchronization rule (the reason we don't use ImGui_ImplVulkanH_Window):
//   - "image acquired" semaphores belong to the frame in flight (see vk_renderer.h).
//   - "render finished" semaphores belong to the SWAPCHAIN IMAGE, stored here.
// A render-finished semaphore is waited on by vkQueuePresentKHR, and we only
// know that wait is over when the same image is acquired again. Indexing it
// by swapchain image is what guarantees it is never re-signaled too early.
//
// On the Vulkan 1.1 path (VulkanPath in vk_context.h) the swapchain also owns
// the render pass that draws into its images and one framebuffer per image.
// The render pass lives as long as the swapchain object: pipelines (ImGui's)
// are built for it, so recreating the swapchain keeps it (the image format
// must stay the same).

#include <cstdint>
#include <vulkan/vulkan.h>

struct VulkanContext;

constexpr uint32_t SWAPCHAIN_MAX_IMAGES = 8;

struct VulkanSwapchain
{
    VkSwapchainKHR     swapchain      = VK_NULL_HANDLE;
    VkSurfaceFormatKHR surface_format = {};
    VkPresentModeKHR   present_mode   = VK_PRESENT_MODE_FIFO_KHR;   // what we got

    // What the frontend wants. true = FIFO (vsync on). false = MAILBOX, else
    // IMMEDIATE (vsync off), else FIFO if the driver has neither. Read on every
    // (re)create, so change it and recreate to switch.
    bool               vsync          = true;
    // FIFO whatever `vsync` says: switching would recreate it, and in full
    // screen that can fail (VulkanContext::linear_on_wayland).
    bool               fifo_only      = false;
    VkExtent2D         extent         = {};

    // The display is turned (Android, a phone on its side) and the swapchain
    // was made upright (IDENTITY) for the compositor to turn: Android then
    // reports VK_SUBOPTIMAL_KHR on every present, which isn't a reason to
    // recreate (vk_renderer.cpp). See create_swapchain_resources.
    bool               compositor_rotates = false;

    uint32_t    min_image_count = 0;   // what we asked for
    uint32_t    image_count     = 0;   // what the driver gave us
    VkImage     images[SWAPCHAIN_MAX_IMAGES]           = {};
    VkImageView image_views[SWAPCHAIN_MAX_IMAGES]      = {};
    VkSemaphore render_finished[SWAPCHAIN_MAX_IMAGES]  = {};

    // Why the last create/recreate failed, from the surface queries and
    // vkCreateSwapchainKHR (VK_SUCCESS otherwise). VK_ERROR_SURFACE_LOST_KHR
    // and VK_ERROR_NATIVE_WINDOW_IN_USE_KHR mean the window's surface is going
    // away (Android, background), which the caller treats as not fatal.
    VkResult last_create_result = VK_SUCCESS;

    // Vulkan 1.1 path only (VK_NULL_HANDLE on the 1.3 path).
    VkRenderPass  render_pass = VK_NULL_HANDLE;
    VkFramebuffer framebuffers[SWAPCHAIN_MAX_IMAGES] = {};
};

// width/height: window size in PIXELS (SDL_GetWindowSizeInPixels).
bool vulkan_swapchain_create(VulkanSwapchain* swapchain, const VulkanContext* context, VkSurfaceKHR surface,
                             uint32_t width, uint32_t height);

// Waits for the device to go idle, then replaces the swapchain (passing the old
// one as oldSwapchain). Call after resize, VK_ERROR_OUT_OF_DATE_KHR or VK_SUBOPTIMAL_KHR.
bool vulkan_swapchain_recreate(VulkanSwapchain* swapchain, const VulkanContext* context, VkSurfaceKHR surface,
                               uint32_t width, uint32_t height);

void vulkan_swapchain_destroy(VulkanSwapchain* swapchain, const VulkanContext* context);

// For a surface that is going away (Android/iOS: the app goes to the
// background): waits for the device to go idle, then destroys the
// VkSwapchainKHR and its per-image resources, but keeps the render pass (1.1
// path) and the format, so vulkan_swapchain_create() on the new surface
// gives pipelines built for the old one a compatible target.
void vulkan_swapchain_release(VulkanSwapchain* swapchain, const VulkanContext* context);

const char* vk_present_mode_to_string(VkPresentModeKHR mode);
