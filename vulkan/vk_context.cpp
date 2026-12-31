// The Vulkan instance, GPU choice, device and memory helpers (vk_context.h).

#include "vk_context.h"

#include <cstring>

#include <SDL3/SDL_log.h>
#include <SDL3/SDL_video.h>

#include "imgui_impl_vulkan.h"   // only for the IMGUI_IMPL_VULKAN_MINIMUM_* pool sizes

// ---------------------------------------------------------------------------
// Constants
// ---------------------------------------------------------------------------

#if defined(MULTITAP_VULKAN_VALIDATION)
static const char* const VALIDATION_LAYER_NAME = "VK_LAYER_KHRONOS_validation";
#endif

constexpr uint32_t MAX_ENABLED_INSTANCE_EXTENSIONS = 32;
constexpr uint32_t MAX_ENABLED_DEVICE_EXTENSIONS   = 8;

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

const char* vk_result_to_string(VkResult result)
{
    switch (result)
    {
        case VK_SUCCESS:                        return "VK_SUCCESS";
        case VK_NOT_READY:                      return "VK_NOT_READY";
        case VK_TIMEOUT:                        return "VK_TIMEOUT";
        case VK_INCOMPLETE:                     return "VK_INCOMPLETE";
        case VK_SUBOPTIMAL_KHR:                 return "VK_SUBOPTIMAL_KHR";
        case VK_ERROR_OUT_OF_HOST_MEMORY:       return "VK_ERROR_OUT_OF_HOST_MEMORY";
        case VK_ERROR_OUT_OF_DEVICE_MEMORY:     return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
        case VK_ERROR_INITIALIZATION_FAILED:    return "VK_ERROR_INITIALIZATION_FAILED";
        case VK_ERROR_DEVICE_LOST:              return "VK_ERROR_DEVICE_LOST";
        case VK_ERROR_LAYER_NOT_PRESENT:        return "VK_ERROR_LAYER_NOT_PRESENT";
        case VK_ERROR_EXTENSION_NOT_PRESENT:    return "VK_ERROR_EXTENSION_NOT_PRESENT";
        case VK_ERROR_FEATURE_NOT_PRESENT:      return "VK_ERROR_FEATURE_NOT_PRESENT";
        case VK_ERROR_INCOMPATIBLE_DRIVER:      return "VK_ERROR_INCOMPATIBLE_DRIVER";
        case VK_ERROR_SURFACE_LOST_KHR:         return "VK_ERROR_SURFACE_LOST_KHR";
        case VK_ERROR_OUT_OF_DATE_KHR:          return "VK_ERROR_OUT_OF_DATE_KHR";
        case VK_ERROR_NATIVE_WINDOW_IN_USE_KHR: return "VK_ERROR_NATIVE_WINDOW_IN_USE_KHR";
        default:                                return "VkResult (unknown)";
    }
}

const char* vulkan_path_to_string(VulkanPath path)
{
    switch (path)
    {
        case VulkanPath::vulkan_1_3: return "Vulkan 1.3 (dynamic rendering)";
        case VulkanPath::vulkan_1_1: return "Vulkan 1.1 (render passes)";
    }
    return "unknown";
}

bool vk_succeeded(VkResult result, const char* what)
{
    if (result == VK_SUCCESS)
    {
        return true;
    }
    SDL_LogError(SDL_LOG_CATEGORY_GPU, "%s failed: %s (%d)", what, vk_result_to_string(result), static_cast<int>(result));
    return false;
}

// Only the validation layer is looked for (Debug builds): in Release this
// would be unused, which -Werror refuses.
#if defined(MULTITAP_VULKAN_VALIDATION)
static bool instance_layer_available(const char* layer_name)
{
    uint32_t count = 0;
    vkEnumerateInstanceLayerProperties(&count, nullptr);
    if (count == 0)
    {
        return false;
    }

    VkLayerProperties* layers = new VkLayerProperties[count];
    vkEnumerateInstanceLayerProperties(&count, layers);

    bool found = false;
    for (uint32_t i = 0; i < count; i++)
    {
        if (std::strcmp(layers[i].layerName, layer_name) == 0)
        {
            found = true;
            break;
        }
    }

    delete[] layers;
    return found;
}
#endif

static bool has_extension(const VkExtensionProperties* extensions, uint32_t count, const char* name)
{
    for (uint32_t i = 0; i < count; i++)
    {
        if (std::strcmp(extensions[i].extensionName, name) == 0)
        {
            return true;
        }
    }
    return false;
}

static bool instance_extension_available(const char* extension_name)
{
    uint32_t count = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr);
    if (count == 0)
    {
        return false;
    }

    VkExtensionProperties* extensions = new VkExtensionProperties[count];
    vkEnumerateInstanceExtensionProperties(nullptr, &count, extensions);

    bool found = has_extension(extensions, count, extension_name);
    delete[] extensions;
    return found;
}

static bool device_extension_available(VkPhysicalDevice physical_device, const char* extension_name)
{
    uint32_t count = 0;
    vkEnumerateDeviceExtensionProperties(physical_device, nullptr, &count, nullptr);
    if (count == 0)
    {
        return false;
    }

    VkExtensionProperties* extensions = new VkExtensionProperties[count];
    vkEnumerateDeviceExtensionProperties(physical_device, nullptr, &count, extensions);

    bool found = has_extension(extensions, count, extension_name);
    delete[] extensions;
    return found;
}

// ---------------------------------------------------------------------------
// Debug messenger (validation output)
// ---------------------------------------------------------------------------

static VKAPI_ATTR VkBool32 VKAPI_CALL debug_messenger_callback(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                                               VkDebugUtilsMessageTypeFlagsEXT type,
                                                               const VkDebugUtilsMessengerCallbackDataEXT* data,
                                                               void* user_data)
{
    (void)type;
    (void)user_data;

    if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
    {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "[vulkan] %s", data->pMessage);
    }
    else if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_GPU, "[vulkan] %s", data->pMessage);
    }
    else
    {
        SDL_LogInfo(SDL_LOG_CATEGORY_GPU, "[vulkan] %s", data->pMessage);
    }

    // Returning VK_FALSE means: do not abort the call that triggered the message.
    return VK_FALSE;
}

static VkDebugUtilsMessengerCreateInfoEXT debug_messenger_create_info()
{
    VkDebugUtilsMessengerCreateInfoEXT info = {
        .sType           = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT,
        .messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT
                         | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT,
        .messageType     = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT
                         | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT
                         | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT,
        .pfnUserCallback = debug_messenger_callback,
    };
    return info;
}

// ---------------------------------------------------------------------------
// Instance
// ---------------------------------------------------------------------------

bool vulkan_context_create_instance(VulkanContext* context,
                                    const char* application_name,
                                    const char* const* required_extensions,
                                    uint32_t required_extension_count)
{
    uint32_t loader_version = 0;
    if (!vk_succeeded(vkEnumerateInstanceVersion(&loader_version), "vkEnumerateInstanceVersion"))
    {
        return false;
    }
    if (loader_version < VULKAN_MINIMUM_API_VERSION)
    {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "Vulkan loader is %u.%u, we need 1.1",
                     VK_API_VERSION_MAJOR(loader_version), VK_API_VERSION_MINOR(loader_version));
        return false;
    }

    // Collect instance extensions: the window system's, plus our optional ones.
    const char* extensions[MAX_ENABLED_INSTANCE_EXTENSIONS] = {};
    uint32_t extension_count = 0;

    if (required_extension_count > MAX_ENABLED_INSTANCE_EXTENSIONS - 3)
    {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "Too many required instance extensions (%u)", required_extension_count);
        return false;
    }
    for (uint32_t i = 0; i < required_extension_count; i++)
    {
        extensions[extension_count] = required_extensions[i];
        extension_count++;
    }

    VkInstanceCreateFlags instance_flags = 0;

    // MoltenVK (macOS/iOS) only shows up when portability enumeration is enabled.
    if (instance_extension_available(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME))
    {
        extensions[extension_count] = VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME;
        extension_count++;
        instance_flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    }

    // Surface capabilities 2: to ask a surface whether present wait 2 works on it.
    context->surface_capabilities2 = false;
    if (instance_extension_available(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME))
    {
        extensions[extension_count] = VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME;
        extension_count++;
        context->surface_capabilities2 = true;
    }

    // Validation: Debug builds only, and only if the layer is installed.
    const char* layers[1] = {};
    uint32_t layer_count = 0;
    context->validation_enabled = false;

#if defined(MULTITAP_VULKAN_VALIDATION)
    if (instance_layer_available(VALIDATION_LAYER_NAME) &&
        instance_extension_available(VK_EXT_DEBUG_UTILS_EXTENSION_NAME))
    {
        layers[0] = VALIDATION_LAYER_NAME;
        layer_count = 1;
        extensions[extension_count] = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
        extension_count++;
        context->validation_enabled = true;
    }
    else
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_GPU, "Validation requested but %s is not installed; continuing without it",
                    VALIDATION_LAYER_NAME);
    }
#endif

    VkApplicationInfo app_info = {
        .sType              = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName   = application_name,
        .applicationVersion = VK_MAKE_API_VERSION(0, 0, 1, 0),
        .pEngineName        = "multitap",
        .engineVersion      = VK_MAKE_API_VERSION(0, 0, 1, 0),
        // The highest version we use. Since 1.1 loaders accept any value here,
        // and each device is then used as min(its version, this).
        .apiVersion         = VULKAN_PREFERRED_API_VERSION,
    };

    // Chaining the messenger info here also reports problems inside vkCreateInstance itself.
    VkDebugUtilsMessengerCreateInfoEXT messenger_info = debug_messenger_create_info();

    VkInstanceCreateInfo create_info = {
        .sType                   = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pNext                   = context->validation_enabled ? &messenger_info : nullptr,
        .flags                   = instance_flags,
        .pApplicationInfo        = &app_info,
        .enabledLayerCount       = layer_count,
        .ppEnabledLayerNames     = layers,
        .enabledExtensionCount   = extension_count,
        .ppEnabledExtensionNames = extensions,
    };

    if (!vk_succeeded(vkCreateInstance(&create_info, nullptr, &context->instance), "vkCreateInstance"))
    {
        return false;
    }

    if (context->validation_enabled)
    {
        PFN_vkCreateDebugUtilsMessengerEXT create_messenger = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(context->instance, "vkCreateDebugUtilsMessengerEXT"));
        if (create_messenger == nullptr ||
            !vk_succeeded(create_messenger(context->instance, &messenger_info, nullptr, &context->debug_messenger),
                          "vkCreateDebugUtilsMessengerEXT"))
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_GPU, "Could not create debug messenger; validation output will be lost");
        }
    }

    SDL_LogInfo(SDL_LOG_CATEGORY_GPU, "Vulkan instance created (loader %u.%u.%u, validation %s)",
                VK_API_VERSION_MAJOR(loader_version), VK_API_VERSION_MINOR(loader_version),
                VK_API_VERSION_PATCH(loader_version), context->validation_enabled ? "on" : "off");
    return true;
}

// ---------------------------------------------------------------------------
// Physical device selection
// ---------------------------------------------------------------------------

// Returns UINT32_MAX when the device has no queue family that does both graphics and present.
static uint32_t find_graphics_present_queue_family(VkPhysicalDevice physical_device, VkSurfaceKHR surface)
{
    uint32_t family_count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(physical_device, &family_count, nullptr);
    if (family_count == 0)
    {
        return UINT32_MAX;
    }

    VkQueueFamilyProperties* families = new VkQueueFamilyProperties[family_count];
    vkGetPhysicalDeviceQueueFamilyProperties(physical_device, &family_count, families);

    uint32_t result = UINT32_MAX;
    for (uint32_t i = 0; i < family_count; i++)
    {
        VkBool32 can_present = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(physical_device, i, surface, &can_present);

        bool can_draw = (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0;
        if (can_draw && can_present == VK_TRUE)
        {
            result = i;
            break;
        }
    }

    delete[] families;
    return result;
}

// Whether the device can take the 1.3 path: version 1.3 with dynamic rendering
// and synchronization2 (both are required features in 1.3, but the check is cheap).
static bool device_supports_vulkan_1_3_path(VkPhysicalDevice physical_device)
{
    VkPhysicalDeviceProperties properties = {};
    vkGetPhysicalDeviceProperties(physical_device, &properties);
    if (properties.apiVersion < VK_API_VERSION_1_3)
    {
        return false;
    }

    VkPhysicalDeviceVulkan13Features features13 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
    };
    VkPhysicalDeviceFeatures2 features2 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
        .pNext = &features13,
    };
    vkGetPhysicalDeviceFeatures2(physical_device, &features2);

    return features13.dynamicRendering == VK_TRUE && features13.synchronization2 == VK_TRUE;
}

// Higher is better. 0 means "cannot be used".
static uint32_t score_physical_device(VkPhysicalDevice physical_device, VkSurfaceKHR surface)
{
    VkPhysicalDeviceProperties properties = {};
    vkGetPhysicalDeviceProperties(physical_device, &properties);

    if (properties.apiVersion < VULKAN_MINIMUM_API_VERSION)
    {
        return 0;
    }
    if (!device_extension_available(physical_device, VK_KHR_SWAPCHAIN_EXTENSION_NAME))
    {
        return 0;
    }
    if (find_graphics_present_queue_family(physical_device, surface) == UINT32_MAX)
    {
        return 0;
    }

    uint32_t type_score = 1;   // CPU (lavapipe) and others
    switch (properties.deviceType)
    {
        case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:   type_score = 4; break;
        case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: type_score = 3; break;
        case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:    type_score = 2; break;
        default:                                     break;
    }
    // The GPU type decides; between two of the same type, the one with the 1.3 path wins.
    return type_score * 2 + (device_supports_vulkan_1_3_path(physical_device) ? 1 : 0);
}

static bool select_physical_device(VulkanContext* context, VkSurfaceKHR surface)
{
    uint32_t device_count = 0;
    vkEnumeratePhysicalDevices(context->instance, &device_count, nullptr);
    if (device_count == 0)
    {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "No Vulkan devices found");
        return false;
    }

    VkPhysicalDevice* devices = new VkPhysicalDevice[device_count];
    vkEnumeratePhysicalDevices(context->instance, &device_count, devices);

    VkPhysicalDevice best_device = VK_NULL_HANDLE;
    uint32_t best_score = 0;

    for (uint32_t i = 0; i < device_count; i++)
    {
        VkPhysicalDeviceProperties properties = {};
        vkGetPhysicalDeviceProperties(devices[i], &properties);

        uint32_t score = score_physical_device(devices[i], surface);
        SDL_LogInfo(SDL_LOG_CATEGORY_GPU, "  GPU %u: %s (Vulkan %u.%u) score %u", i, properties.deviceName,
                    VK_API_VERSION_MAJOR(properties.apiVersion), VK_API_VERSION_MINOR(properties.apiVersion), score);

        if (score > best_score)
        {
            best_score = score;
            best_device = devices[i];
        }
    }

    delete[] devices;

    if (best_device == VK_NULL_HANDLE)
    {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "No GPU supports Vulkan 1.1 + presenting to this window");
        return false;
    }

    context->physical_device = best_device;
    vkGetPhysicalDeviceProperties(best_device, &context->physical_device_properties);
    context->queue_family = find_graphics_present_queue_family(best_device, surface);

    uint32_t device_version = context->physical_device_properties.apiVersion;
    if (device_version >= VK_API_VERSION_1_2)
    {
        VkPhysicalDeviceDriverProperties driver = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES,
        };
        VkPhysicalDeviceProperties2 properties = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,
            .pNext = &driver,
        };
        vkGetPhysicalDeviceProperties2(best_device, &properties);
        const char* video_driver = SDL_GetCurrentVideoDriver();
        context->linear_on_wayland = driver.driverID == VK_DRIVER_ID_MESA_PANVK && video_driver != nullptr &&
                                     std::strcmp(video_driver, "wayland") == 0;
    }
    context->api_version = device_version < VULKAN_PREFERRED_API_VERSION ? device_version : VULKAN_PREFERRED_API_VERSION;
    bool has_1_3_path = device_supports_vulkan_1_3_path(best_device);
    context->path = (has_1_3_path && !context->force_vulkan_1_1) ? VulkanPath::vulkan_1_3 : VulkanPath::vulkan_1_1;
    if (has_1_3_path && context->force_vulkan_1_1)
    {
        SDL_LogInfo(SDL_LOG_CATEGORY_GPU, "The GPU has Vulkan 1.3, but the 1.1 path was asked for");
    }
    return true;
}

// ---------------------------------------------------------------------------
// Logical device
// ---------------------------------------------------------------------------

// Every texture ImGui draws takes one sampled-image descriptor from this
// pool (ui_texture_add_vulkan), and running out aborts
// (VK_ERROR_OUT_OF_POOL_MEMORY; ImGui's minimum, 8, did on the DVR's first
// open). In piccolo, with all of them open in one run: 48 for the views
// (VIDEO_OUTPUT_MAX_VIEWS, 16, by 3: picture, chain output, VHS), 15 for the
// DVR's thumbnails, 10 for QUICK MENU's, 9 for the linked consoles' textures,
// 5 for the CONTINUE card and about 8 for the font atlas, the game's picture
// and its effects. That's about 95: room for many more.
constexpr uint32_t IMGUI_TEXTURE_POOL_SIZE = 256;
static_assert(IMGUI_TEXTURE_POOL_SIZE >= IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE, "ImGui's minimum");

static bool create_imgui_descriptor_pool(VulkanContext* context)
{
    VkDescriptorPoolSize pool_sizes[] = {
        { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, IMGUI_TEXTURE_POOL_SIZE },
        { VK_DESCRIPTOR_TYPE_SAMPLER,       IMGUI_IMPL_VULKAN_MINIMUM_SAMPLER_POOL_SIZE },
    };
    constexpr uint32_t pool_size_count = sizeof(pool_sizes) / sizeof(pool_sizes[0]);

    uint32_t max_sets = 0;
    for (uint32_t i = 0; i < pool_size_count; i++)
    {
        max_sets += pool_sizes[i].descriptorCount;
    }

    VkDescriptorPoolCreateInfo pool_info = {
        .sType         = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .flags         = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT,
        .maxSets       = max_sets,
        .poolSizeCount = pool_size_count,
        .pPoolSizes    = pool_sizes,
    };

    return vk_succeeded(vkCreateDescriptorPool(context->device, &pool_info, nullptr, &context->imgui_descriptor_pool),
                        "vkCreateDescriptorPool (imgui)");
}

// Which present wait the device and surface can do (see VulkanContext).
// Version 2 needs the device features AND the surface's yes (a driver may
// have the extension but not support it on every window system).
static uint32_t find_present_wait(const VulkanContext* context, VkSurfaceKHR surface)
{
    // Only present wait 2 asks the surface; headers without it never use it.
    (void)surface;
    VkPhysicalDevice physical_device = context->physical_device;
#if defined(VK_KHR_present_wait2)
    if (context->surface_capabilities2 &&
        device_extension_available(physical_device, VK_KHR_PRESENT_ID_2_EXTENSION_NAME) &&
        device_extension_available(physical_device, VK_KHR_PRESENT_WAIT_2_EXTENSION_NAME))
    {
        VkPhysicalDevicePresentWait2FeaturesKHR wait2 = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_2_FEATURES_KHR,
        };
        VkPhysicalDevicePresentId2FeaturesKHR id2 = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_2_FEATURES_KHR,
            .pNext = &wait2,
        };
        VkPhysicalDeviceFeatures2 features = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
            .pNext = &id2,
        };
        vkGetPhysicalDeviceFeatures2(physical_device, &features);

        VkSurfaceCapabilitiesPresentWait2KHR surface_wait2 = {
            .sType = VK_STRUCTURE_TYPE_SURFACE_CAPABILITIES_PRESENT_WAIT_2_KHR,
        };
        VkSurfaceCapabilitiesPresentId2KHR surface_id2 = {
            .sType = VK_STRUCTURE_TYPE_SURFACE_CAPABILITIES_PRESENT_ID_2_KHR,
            .pNext = &surface_wait2,
        };
        VkSurfaceCapabilities2KHR capabilities = {
            .sType = VK_STRUCTURE_TYPE_SURFACE_CAPABILITIES_2_KHR,
            .pNext = &surface_id2,
        };
        VkPhysicalDeviceSurfaceInfo2KHR surface_info = {
            .sType   = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SURFACE_INFO_2_KHR,
            .surface = surface,
        };
        PFN_vkGetPhysicalDeviceSurfaceCapabilities2KHR get_capabilities2 =
            reinterpret_cast<PFN_vkGetPhysicalDeviceSurfaceCapabilities2KHR>(
                vkGetInstanceProcAddr(context->instance, "vkGetPhysicalDeviceSurfaceCapabilities2KHR"));
        bool queried = get_capabilities2 != nullptr &&
                       get_capabilities2(physical_device, &surface_info, &capabilities) == VK_SUCCESS;
        if (wait2.presentWait2 && id2.presentId2 && queried && surface_wait2.presentWait2Supported &&
            surface_id2.presentId2Supported)
        {
            return 2;
        }
        SDL_LogInfo(SDL_LOG_CATEGORY_GPU, "Present wait 2: device %s, this surface %s",
                    wait2.presentWait2 && id2.presentId2 ? "yes" : "no",
                    queried && surface_wait2.presentWait2Supported && surface_id2.presentId2Supported ? "yes" : "no");
    }
#endif
    if (device_extension_available(physical_device, VK_KHR_PRESENT_ID_EXTENSION_NAME) &&
        device_extension_available(physical_device, VK_KHR_PRESENT_WAIT_EXTENSION_NAME))
    {
        VkPhysicalDevicePresentWaitFeaturesKHR wait = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR,
        };
        VkPhysicalDevicePresentIdFeaturesKHR id = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR,
            .pNext = &wait,
        };
        VkPhysicalDeviceFeatures2 features = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
            .pNext = &id,
        };
        vkGetPhysicalDeviceFeatures2(physical_device, &features);
        if (wait.presentWait && id.presentId)
        {
            return 1;
        }
    }
    return 0;
}

bool vulkan_context_create_device(VulkanContext* context, VkSurfaceKHR surface)
{
    if (!select_physical_device(context, surface))
    {
        return false;
    }

    const char* extensions[MAX_ENABLED_DEVICE_EXTENSIONS] = {};
    uint32_t extension_count = 0;

    extensions[extension_count] = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    extension_count++;

    // Required by the spec on MoltenVK and other non-conformant implementations.
    if (device_extension_available(context->physical_device, "VK_KHR_portability_subset"))
    {
        extensions[extension_count] = "VK_KHR_portability_subset";
        extension_count++;
    }

    float queue_priority = 1.0f;
    VkDeviceQueueCreateInfo queue_info = {
        .sType            = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = context->queue_family,
        .queueCount       = 1,
        .pQueuePriorities = &queue_priority,
    };

    // Feature structs go in one pNext chain. present_wait_features is where the
    // (optional) present wait features start; the 1.3 features go in front of
    // them on the 1.3 path.
    void* present_wait_features = nullptr;

    // Present wait (optional): its extensions and features go in the chain.
    context->present_wait_version = find_present_wait(context, surface);
    VkPhysicalDevicePresentWaitFeaturesKHR present_wait = {
        .sType       = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR,
        .presentWait = VK_TRUE,
    };
    VkPhysicalDevicePresentIdFeaturesKHR present_id = {
        .sType     = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR,
        .pNext     = &present_wait,
        .presentId = VK_TRUE,
    };
    if (context->present_wait_version == 1)
    {
        extensions[extension_count] = VK_KHR_PRESENT_ID_EXTENSION_NAME;
        extension_count++;
        extensions[extension_count] = VK_KHR_PRESENT_WAIT_EXTENSION_NAME;
        extension_count++;
        present_wait_features = &present_id;
    }
#if defined(VK_KHR_present_wait2)
    VkPhysicalDevicePresentWait2FeaturesKHR present_wait2 = {
        .sType        = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_2_FEATURES_KHR,
        .presentWait2 = VK_TRUE,
    };
    VkPhysicalDevicePresentId2FeaturesKHR present_id2 = {
        .sType      = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_2_FEATURES_KHR,
        .pNext      = &present_wait2,
        .presentId2 = VK_TRUE,
    };
    if (context->present_wait_version == 2)
    {
        extensions[extension_count] = VK_KHR_PRESENT_ID_2_EXTENSION_NAME;
        extension_count++;
        extensions[extension_count] = VK_KHR_PRESENT_WAIT_2_EXTENSION_NAME;
        extension_count++;
        present_wait_features = &present_id2;
    }
#endif

    VkPhysicalDeviceVulkan13Features features13 = {
        .sType            = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
        .pNext            = present_wait_features,
        .synchronization2 = VK_TRUE,
        .dynamicRendering = VK_TRUE,
    };
    void* features_chain = present_wait_features;
    if (context->path == VulkanPath::vulkan_1_3)
    {
        features_chain = &features13;
    }

    VkDeviceCreateInfo device_info = {
        .sType                   = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext                   = features_chain,
        .queueCreateInfoCount    = 1,
        .pQueueCreateInfos       = &queue_info,
        .enabledExtensionCount   = extension_count,
        .ppEnabledExtensionNames = extensions,
    };

    if (!vk_succeeded(vkCreateDevice(context->physical_device, &device_info, nullptr, &context->device), "vkCreateDevice"))
    {
        return false;
    }

    vkGetDeviceQueue(context->device, context->queue_family, 0, &context->queue);

    if (context->path == VulkanPath::vulkan_1_3)
    {
        context->cmd_pipeline_barrier2 = reinterpret_cast<PFN_vkCmdPipelineBarrier2>(
            vkGetDeviceProcAddr(context->device, "vkCmdPipelineBarrier2"));
        context->queue_submit2 = reinterpret_cast<PFN_vkQueueSubmit2>(
            vkGetDeviceProcAddr(context->device, "vkQueueSubmit2"));
        context->cmd_begin_rendering = reinterpret_cast<PFN_vkCmdBeginRendering>(
            vkGetDeviceProcAddr(context->device, "vkCmdBeginRendering"));
        context->cmd_end_rendering = reinterpret_cast<PFN_vkCmdEndRendering>(
            vkGetDeviceProcAddr(context->device, "vkCmdEndRendering"));
        if (context->cmd_pipeline_barrier2 == nullptr || context->queue_submit2 == nullptr ||
            context->cmd_begin_rendering == nullptr || context->cmd_end_rendering == nullptr)
        {
            SDL_LogError(SDL_LOG_CATEGORY_GPU, "The device says Vulkan 1.3 but doesn't return its functions");
            return false;
        }
    }

    // Extension functions come from the device (the loader doesn't export them).
    if (context->present_wait_version == 1)
    {
        context->wait_for_present =
            reinterpret_cast<PFN_vkWaitForPresentKHR>(vkGetDeviceProcAddr(context->device, "vkWaitForPresentKHR"));
    }
#if defined(VK_KHR_present_wait2)
    if (context->present_wait_version == 2)
    {
        context->wait_for_present2 =
            reinterpret_cast<PFN_vkWaitForPresent2KHR>(vkGetDeviceProcAddr(context->device, "vkWaitForPresent2KHR"));
    }
#endif
    SDL_LogInfo(SDL_LOG_CATEGORY_GPU, "Present wait: %s",
                context->present_wait_version == 2   ? "VK_KHR_present_wait2"
                : context->present_wait_version == 1 ? "VK_KHR_present_wait"
                                                     : "not available (waiting for the GPU instead)");

    if (!create_imgui_descriptor_pool(context))
    {
        return false;
    }

    SDL_LogInfo(SDL_LOG_CATEGORY_GPU, "Using GPU: %s (queue family %u), %s",
                context->physical_device_properties.deviceName, context->queue_family,
                vulkan_path_to_string(context->path));
    return true;
}

// ---------------------------------------------------------------------------
// Destruction
// ---------------------------------------------------------------------------

void vulkan_context_wait_idle(const VulkanContext* context)
{
    if (context->device != VK_NULL_HANDLE)
    {
        vkDeviceWaitIdle(context->device);
    }
}

void vulkan_context_destroy(VulkanContext* context)
{
    if (context->device != VK_NULL_HANDLE)
    {
        vkDeviceWaitIdle(context->device);

        if (context->imgui_descriptor_pool != VK_NULL_HANDLE)
        {
            vkDestroyDescriptorPool(context->device, context->imgui_descriptor_pool, nullptr);
            context->imgui_descriptor_pool = VK_NULL_HANDLE;
        }

        vkDestroyDevice(context->device, nullptr);
        context->device = VK_NULL_HANDLE;
        context->queue = VK_NULL_HANDLE;
        context->cmd_pipeline_barrier2 = nullptr;
        context->queue_submit2 = nullptr;
        context->cmd_begin_rendering = nullptr;
        context->cmd_end_rendering = nullptr;
    }

    if (context->debug_messenger != VK_NULL_HANDLE)
    {
        PFN_vkDestroyDebugUtilsMessengerEXT destroy_messenger = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(context->instance, "vkDestroyDebugUtilsMessengerEXT"));
        if (destroy_messenger != nullptr)
        {
            destroy_messenger(context->instance, context->debug_messenger, nullptr);
        }
        context->debug_messenger = VK_NULL_HANDLE;
    }

    if (context->instance != VK_NULL_HANDLE)
    {
        vkDestroyInstance(context->instance, nullptr);
        context->instance = VK_NULL_HANDLE;
    }

    context->physical_device = VK_NULL_HANDLE;
}

// ---------------------------------------------------------------------------
// Memory
// ---------------------------------------------------------------------------

bool vulkan_find_memory_type(const VulkanContext* context, uint32_t type_bits, VkMemoryPropertyFlags properties,
                             uint32_t* memory_type_index)
{
    VkPhysicalDeviceMemoryProperties memory = {};
    vkGetPhysicalDeviceMemoryProperties(context->physical_device, &memory);

    for (uint32_t i = 0; i < memory.memoryTypeCount; i++)
    {
        bool allowed = (type_bits & (1u << i)) != 0;
        bool has_properties = (memory.memoryTypes[i].propertyFlags & properties) == properties;
        if (allowed && has_properties)
        {
            *memory_type_index = i;
            return true;
        }
    }
    return false;
}
