// The main window's swapchain (vk_swapchain.h).

#include "vk_swapchain.h"

#include <SDL3/SDL_log.h>

#include "vk_context.h"

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

const char* vk_present_mode_to_string(VkPresentModeKHR mode)
{
    switch (mode)
    {
        case VK_PRESENT_MODE_IMMEDIATE_KHR:    return "IMMEDIATE";
        case VK_PRESENT_MODE_MAILBOX_KHR:      return "MAILBOX";
        case VK_PRESENT_MODE_FIFO_KHR:         return "FIFO";
        case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return "FIFO_RELAXED";
        default:                               return "OTHER";
    }
}

static uint32_t clamp_u32(uint32_t value, uint32_t min_value, uint32_t max_value)
{
    if (value < min_value)
    {
        return min_value;
    }
    if (value > max_value)
    {
        return max_value;
    }
    return value;
}

// Dear ImGui authors its colors in sRGB, so a UNORM target with the sRGB color
// space is the correct match for the debug UI.
static VkSurfaceFormatKHR choose_surface_format(VkPhysicalDevice physical_device, VkSurfaceKHR surface)
{
    uint32_t format_count = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device, surface, &format_count, nullptr);

    VkSurfaceFormatKHR chosen = {};
    if (format_count == 0)
    {
        return chosen;
    }

    VkSurfaceFormatKHR* formats = new VkSurfaceFormatKHR[format_count];
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device, surface, &format_count, formats);

    // Fallback: whatever the driver lists first.
    chosen = formats[0];

    const VkFormat preferred[] = { VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM };
    bool found = false;
    for (uint32_t p = 0; p < 2 && !found; p++)
    {
        for (uint32_t i = 0; i < format_count; i++)
        {
            if (formats[i].format == preferred[p] && formats[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
            {
                chosen = formats[i];
                found = true;
                break;
            }
        }
    }

    delete[] formats;
    return chosen;
}

// FIFO is guaranteed by the spec and is "vsync on". Without vsync we prefer
// MAILBOX (no tearing: the newest frame replaces a waiting one) over
// IMMEDIATE (may tear), and fall back to FIFO when the driver has neither
// (MoltenVK, some Android drivers).
// `quiet`: without its warnings (a create that is tried again, create_failed).
static VkPresentModeKHR choose_present_mode(VkPhysicalDevice physical_device, VkSurfaceKHR surface, bool vsync, bool quiet)
{
    if (vsync)
    {
        return VK_PRESENT_MODE_FIFO_KHR;
    }

    // Debug switch: MULTITAP_FORCE_FIFO=1 pretends the driver only has FIFO
    // (as on MoltenVK and some Android drivers), to test that fallback on
    // drivers that do have MAILBOX.
    const char* force_fifo = SDL_getenv("MULTITAP_FORCE_FIFO");
    if (force_fifo != nullptr && SDL_strcmp(force_fifo, "1") == 0)
    {
        if (!quiet)
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_GPU, "Vsync off requested, but MULTITAP_FORCE_FIFO=1: staying on FIFO (debug)");
        }
        return VK_PRESENT_MODE_FIFO_KHR;
    }

    constexpr uint32_t MAX_MODES = 16;
    VkPresentModeKHR modes[MAX_MODES] = {};
    uint32_t count = MAX_MODES;
    VkResult result = vkGetPhysicalDeviceSurfacePresentModesKHR(physical_device, surface, &count, modes);
    if (result != VK_SUCCESS && result != VK_INCOMPLETE)
    {
        return VK_PRESENT_MODE_FIFO_KHR;
    }

    bool has_mailbox = false;
    bool has_immediate = false;
    for (uint32_t i = 0; i < count; i++)
    {
        has_mailbox = has_mailbox || modes[i] == VK_PRESENT_MODE_MAILBOX_KHR;
        has_immediate = has_immediate || modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR;
    }
    if (has_mailbox)
    {
        return VK_PRESENT_MODE_MAILBOX_KHR;
    }
    if (has_immediate)
    {
        return VK_PRESENT_MODE_IMMEDIATE_KHR;
    }
    if (!quiet)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_GPU, "Vsync off requested, but the driver only offers FIFO: staying on vsync");
    }
    return VK_PRESENT_MODE_FIFO_KHR;
}

static void destroy_per_image_resources(VulkanSwapchain* swapchain, const VulkanContext* context)
{
    for (uint32_t i = 0; i < SWAPCHAIN_MAX_IMAGES; i++)
    {
        if (swapchain->image_views[i] != VK_NULL_HANDLE)
        {
            vkDestroyImageView(context->device, swapchain->image_views[i], nullptr);
            swapchain->image_views[i] = VK_NULL_HANDLE;
        }
        if (swapchain->render_finished[i] != VK_NULL_HANDLE)
        {
            vkDestroySemaphore(context->device, swapchain->render_finished[i], nullptr);
            swapchain->render_finished[i] = VK_NULL_HANDLE;
        }
        if (swapchain->framebuffers[i] != VK_NULL_HANDLE)
        {
            vkDestroyFramebuffer(context->device, swapchain->framebuffers[i], nullptr);
            swapchain->framebuffers[i] = VK_NULL_HANDLE;
        }
        swapchain->images[i] = VK_NULL_HANDLE;   // owned by the swapchain, not destroyed by us
    }
    swapchain->image_count = 0;
}

// vk_succeeded, but quiet while the last create failed too (create_failed).
static bool create_succeeded(const VulkanSwapchain* swapchain, VkResult result, const char* what)
{
    if (swapchain->create_failed)
    {
        return result == VK_SUCCESS;
    }
    return vk_succeeded(result, what);
}

// Vulkan 1.1 path: the render pass that draws one frame into a swapchain image.
// It does the work the 1.3 path does with two barriers (vk_renderer.cpp):
//   - initialLayout UNDEFINED + loadOp CLEAR: the old contents don't matter.
//   - finalLayout PRESENT_SRC: ready to present when the pass ends.
// The dependency from outside the pass waits at COLOR_ATTACHMENT_OUTPUT, the
// stage the submit waits on the image-acquired semaphore: the layout change and
// clear happen only once the image is really ours. After the pass, the
// implicit dependency is enough: presentation is ordered by the render-finished
// semaphore.
static bool create_render_pass(VulkanSwapchain* swapchain, const VulkanContext* context)
{
    VkAttachmentDescription color_attachment = {
        .format         = swapchain->surface_format.format,
        .samples        = VK_SAMPLE_COUNT_1_BIT,
        .loadOp         = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp        = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp  = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
        .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout  = VK_IMAGE_LAYOUT_UNDEFINED,
        .finalLayout    = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
    };
    VkAttachmentReference color_reference = {
        .attachment = 0,
        .layout     = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
    };
    VkSubpassDescription subpass = {
        .pipelineBindPoint    = VK_PIPELINE_BIND_POINT_GRAPHICS,
        .colorAttachmentCount = 1,
        .pColorAttachments    = &color_reference,
    };
    VkSubpassDependency from_outside = {
        .srcSubpass    = VK_SUBPASS_EXTERNAL,
        .dstSubpass    = 0,
        .srcStageMask  = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        .dstStageMask  = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        .srcAccessMask = 0,
        .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
    };
    VkRenderPassCreateInfo render_pass_info = {
        .sType           = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
        .attachmentCount = 1,
        .pAttachments    = &color_attachment,
        .subpassCount    = 1,
        .pSubpasses      = &subpass,
        .dependencyCount = 1,
        .pDependencies   = &from_outside,
    };
    VkResult result = vkCreateRenderPass(context->device, &render_pass_info, nullptr, &swapchain->render_pass);
    return create_succeeded(swapchain, result, "vkCreateRenderPass");
}

// Creates a new VkSwapchainKHR (reusing `old_swapchain` if given) plus its
// views and per-image semaphores (and, on the 1.1 path, the render pass the
// first time and a framebuffer per image). Does not destroy `old_swapchain`.
static bool create_swapchain_resources(VulkanSwapchain* swapchain, const VulkanContext* context, VkSurfaceKHR surface,
                                       uint32_t width, uint32_t height, VkSwapchainKHR old_swapchain)
{
    swapchain->last_create_result = VK_SUCCESS;
    VkSurfaceCapabilitiesKHR capabilities = {};
    VkResult capabilities_result =
        vkGetPhysicalDeviceSurfaceCapabilitiesKHR(context->physical_device, surface, &capabilities);
    if (!create_succeeded(swapchain, capabilities_result, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR"))
    {
        swapchain->last_create_result = capabilities_result;
        return false;
    }

    VkFormat previous_format = swapchain->surface_format.format;
    swapchain->surface_format = choose_surface_format(context->physical_device, surface);
    if (swapchain->surface_format.format == VK_FORMAT_UNDEFINED)
    {
        if (!swapchain->create_failed)
        {
            SDL_LogError(SDL_LOG_CATEGORY_GPU, "Surface reports no formats");
        }
        return false;
    }
    if (swapchain->render_pass != VK_NULL_HANDLE && swapchain->surface_format.format != previous_format)
    {
        // The render pass (and the pipelines built for it) would no longer match.
        // Same surface, same choice: not expected to happen.
        if (!swapchain->create_failed)
        {
            SDL_LogError(SDL_LOG_CATEGORY_GPU, "The swapchain format changed (%d -> %d) on the Vulkan 1.1 path",
                         static_cast<int>(previous_format), static_cast<int>(swapchain->surface_format.format));
        }
        return false;
    }
    if (context->path == VulkanPath::vulkan_1_1 && swapchain->render_pass == VK_NULL_HANDLE)
    {
        if (!create_render_pass(swapchain, context))
        {
            return false;
        }
    }
    swapchain->present_mode =
        choose_present_mode(context->physical_device, surface, swapchain->vsync, swapchain->create_failed);

    // currentExtent == 0xFFFFFFFF means "the surface size follows the swapchain", so we pick.
    if (capabilities.currentExtent.width != UINT32_MAX)
    {
        swapchain->extent = capabilities.currentExtent;
    }
    else
    {
        swapchain->extent.width  = clamp_u32(width,  capabilities.minImageExtent.width,  capabilities.maxImageExtent.width);
        swapchain->extent.height = clamp_u32(height, capabilities.minImageExtent.height, capabilities.maxImageExtent.height);
    }

    // A turned display (Android: a phone on its side reports ROTATE_90 /
    // ROTATE_270, upside down ROTATE_180). Taking currentTransform as
    // preTransform promises that we draw the picture already turned, which we
    // don't (ImGui, the picture and the shaders all draw upright), and the surface's extent may be in the
    // display's natural orientation (1080 x 2340 on an S22 on its side) while
    // SDL and ImGui lay out for the window (2340 x 1080): the UI came out
    // squashed into the wrong shape, and app_shell saw a size mismatch and
    // recreated the swapchain every frame. So: IDENTITY, images the shape of
    // the window, and the compositor turns them (on phones its display
    // hardware usually does that for free). Android accepts an imageExtent
    // other than currentExtent here (it sizes its buffers from imageExtent),
    // and then reports VK_SUBOPTIMAL_KHR on every present, which the renderer
    // ignores while compositor_rotates is set. Pre-rotating ourselves would
    // save the compositor's turn but touches every draw; not worth it now.
    VkSurfaceTransformFlagBitsKHR pre_transform = capabilities.currentTransform;
    swapchain->compositor_rotates = false;
    if (capabilities.currentTransform != VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR &&
        (capabilities.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) != 0)
    {
        pre_transform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
        swapchain->compositor_rotates = true;
        // On its side, the window and the extent have opposite shapes.
        bool window_wide = width > height;
        bool extent_wide = swapchain->extent.width > swapchain->extent.height;
        if (window_wide != extent_wide)
        {
            uint32_t turned_width = swapchain->extent.height;
            swapchain->extent.height = swapchain->extent.width;
            swapchain->extent.width = turned_width;
        }
    }

    // One more than the minimum so we are not blocked waiting on the driver.
    // maxImageCount == 0 means "no limit".
    uint32_t max_images = SWAPCHAIN_MAX_IMAGES;
    if (capabilities.maxImageCount != 0 && capabilities.maxImageCount < max_images)
    {
        max_images = capabilities.maxImageCount;
    }
    swapchain->min_image_count = clamp_u32(capabilities.minImageCount + 1, capabilities.minImageCount, max_images);

    VkSwapchainCreateInfoKHR create_info = {
        .sType            = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface          = surface,
        .minImageCount    = swapchain->min_image_count,
        .imageFormat      = swapchain->surface_format.format,
        .imageColorSpace  = swapchain->surface_format.colorSpace,
        .imageExtent      = swapchain->extent,
        .imageArrayLayers = 1,
        .imageUsage       = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .preTransform     = pre_transform,
        .compositeAlpha   = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        .presentMode      = swapchain->present_mode,
        .clipped          = VK_TRUE,
        .oldSwapchain     = old_swapchain,
    };
#if defined(VK_KHR_present_wait2)
    // Present wait 2 is opted into per swapchain.
    if (context->present_wait_version == 2)
    {
        create_info.flags |= VK_SWAPCHAIN_CREATE_PRESENT_ID_2_BIT_KHR | VK_SWAPCHAIN_CREATE_PRESENT_WAIT_2_BIT_KHR;
    }
#endif

    VkResult create_result = vkCreateSwapchainKHR(context->device, &create_info, nullptr, &swapchain->swapchain);
    if (!create_succeeded(swapchain, create_result, "vkCreateSwapchainKHR"))
    {
        swapchain->swapchain = VK_NULL_HANDLE;
        swapchain->last_create_result = create_result;
        return false;
    }

    uint32_t image_count = 0;
    vkGetSwapchainImagesKHR(context->device, swapchain->swapchain, &image_count, nullptr);
    if (image_count == 0 || image_count > SWAPCHAIN_MAX_IMAGES)
    {
        if (!swapchain->create_failed)
        {
            SDL_LogError(SDL_LOG_CATEGORY_GPU, "Driver gave %u swapchain images, we support 1..%u",
                         image_count, SWAPCHAIN_MAX_IMAGES);
        }
        return false;
    }
    vkGetSwapchainImagesKHR(context->device, swapchain->swapchain, &image_count, swapchain->images);
    swapchain->image_count = image_count;

    for (uint32_t i = 0; i < image_count; i++)
    {
        VkImageViewCreateInfo view_info = {
            .sType    = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image    = swapchain->images[i],
            .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format   = swapchain->surface_format.format,
            .subresourceRange = {
                .aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT,
                .baseMipLevel   = 0,
                .levelCount     = 1,
                .baseArrayLayer = 0,
                .layerCount     = 1,
            },
        };
        VkResult view_result = vkCreateImageView(context->device, &view_info, nullptr, &swapchain->image_views[i]);
        if (!create_succeeded(swapchain, view_result, "vkCreateImageView (swapchain)"))
        {
            return false;
        }

        VkSemaphoreCreateInfo semaphore_info = {
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
        };
        VkResult semaphore_result =
            vkCreateSemaphore(context->device, &semaphore_info, nullptr, &swapchain->render_finished[i]);
        if (!create_succeeded(swapchain, semaphore_result, "vkCreateSemaphore (render finished)"))
        {
            return false;
        }

        if (swapchain->render_pass != VK_NULL_HANDLE)
        {
            VkFramebufferCreateInfo framebuffer_info = {
                .sType           = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
                .renderPass      = swapchain->render_pass,
                .attachmentCount = 1,
                .pAttachments    = &swapchain->image_views[i],
                .width           = swapchain->extent.width,
                .height          = swapchain->extent.height,
                .layers          = 1,
            };
            VkResult framebuffer_result =
                vkCreateFramebuffer(context->device, &framebuffer_info, nullptr, &swapchain->framebuffers[i]);
            if (!create_succeeded(swapchain, framebuffer_result, "vkCreateFramebuffer"))
            {
                return false;
            }
        }
    }

    SDL_LogInfo(SDL_LOG_CATEGORY_GPU, "Swapchain %ux%u, %u images, format %d, present mode %s",
                swapchain->extent.width, swapchain->extent.height, swapchain->image_count,
                static_cast<int>(swapchain->surface_format.format), vk_present_mode_to_string(swapchain->present_mode));
    return true;
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

bool vulkan_swapchain_create(VulkanSwapchain* swapchain, const VulkanContext* context, VkSurfaceKHR surface,
                             uint32_t width, uint32_t height)
{
    bool ok = create_swapchain_resources(swapchain, context, surface, width, height, VK_NULL_HANDLE);
    swapchain->create_failed = !ok;
    return ok;
}

bool vulkan_swapchain_recreate(VulkanSwapchain* swapchain, const VulkanContext* context, VkSurfaceKHR surface,
                               uint32_t width, uint32_t height)
{
    // Simple and safe: nothing may still use the old images or semaphores.
    vkDeviceWaitIdle(context->device);

    VkSwapchainKHR old_swapchain = swapchain->swapchain;
    destroy_per_image_resources(swapchain, context);

    bool ok = create_swapchain_resources(swapchain, context, surface, width, height, old_swapchain);
    swapchain->create_failed = !ok;

    if (old_swapchain != VK_NULL_HANDLE)
    {
        vkDestroySwapchainKHR(context->device, old_swapchain, nullptr);
        // A creation that gave up before vkCreateSwapchainKHR (the surface
        // lost: Android, back from the background on its other side) leaves
        // the old handle here; release would destroy it a second time.
        if (swapchain->swapchain == old_swapchain)
        {
            swapchain->swapchain = VK_NULL_HANDLE;
        }
    }
    return ok;
}

void vulkan_swapchain_release(VulkanSwapchain* swapchain, const VulkanContext* context)
{
    if (context->device == VK_NULL_HANDLE)
    {
        return;
    }
    vkDeviceWaitIdle(context->device);
    destroy_per_image_resources(swapchain, context);
    if (swapchain->swapchain != VK_NULL_HANDLE)
    {
        vkDestroySwapchainKHR(context->device, swapchain->swapchain, nullptr);
        swapchain->swapchain = VK_NULL_HANDLE;
    }
}

void vulkan_swapchain_destroy(VulkanSwapchain* swapchain, const VulkanContext* context)
{
    if (context->device == VK_NULL_HANDLE)
    {
        return;
    }

    destroy_per_image_resources(swapchain, context);

    if (swapchain->render_pass != VK_NULL_HANDLE)
    {
        vkDestroyRenderPass(context->device, swapchain->render_pass, nullptr);
        swapchain->render_pass = VK_NULL_HANDLE;
    }
    if (swapchain->swapchain != VK_NULL_HANDLE)
    {
        vkDestroySwapchainKHR(context->device, swapchain->swapchain, nullptr);
        swapchain->swapchain = VK_NULL_HANDLE;
    }
}
