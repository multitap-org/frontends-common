// The window and the API-neutral shell (app_shell.h): SDL, choosing the GPU
// API, the per-frame steps and settings. Each GPU step goes to the GL side
// (app_shell_gl.cpp) or the Vulkan side (app_shell_vulkan.cpp), by
// shell->api (app_shell_gpu.h).

#include "app_shell.h"

#include <cstring>

#include <SDL3/SDL.h>

#include "app_loop.h"
#include "app_shell_gpu.h"
#include "debug_ui.h"

// ---------------------------------------------------------------------------
// Window
// ---------------------------------------------------------------------------

bool app_shell_window_size_in_pixels(SDL_Window* window, uint32_t* width, uint32_t* height)
{
    int32_t w = 0;
    int32_t h = 0;
    if (!SDL_GetWindowSizeInPixels(window, &w, &h) || w <= 0 || h <= 0)
    {
        return false;
    }
    *width  = static_cast<uint32_t>(w);
    *height = static_cast<uint32_t>(h);
    return true;
}

// Sets the window icon from the config's PNGs. A failure only costs the icon.
static void set_window_icon(SDL_Window* window, const AppShellConfig* config)
{
    if (config->icons == nullptr || config->icon_count <= 0)
    {
        return;
    }

    SDL_Surface* icon = nullptr;
    for (int32_t i = 0; i < config->icon_count; i++)
    {
        SDL_IOStream* io = SDL_IOFromConstMem(config->icons[i].png, config->icons[i].size);
        SDL_Surface* image = nullptr;
        if (io != nullptr)
        {
            image = SDL_LoadPNG_IO(io, true);
        }
        if (image == nullptr)
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Window icon %d: %s", i, SDL_GetError());
            continue;
        }
        if (icon == nullptr)
        {
            icon = image;
        }
        else
        {
            SDL_AddSurfaceAlternateImage(icon, image);
            SDL_DestroySurface(image);   // the base surface keeps its own reference
        }
    }

    if (icon != nullptr)
    {
        if (!SDL_SetWindowIcon(window, icon))
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "SDL_SetWindowIcon failed: %s", SDL_GetError());
        }
        SDL_DestroySurface(icon);
    }
}

bool app_shell_create_window(AppShell* shell, const AppShellConfig* config, SDL_WindowFlags api_flag)
{
    int32_t width  = config->window_width;
    int32_t height = config->window_height;

    // Don't open a window bigger than the screen (laptops, small panels, macOS points).
    SDL_Rect usable = {};
    if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable))
    {
        if (width > usable.w)
        {
            width = usable.w;
        }
        if (height > usable.h)
        {
            height = usable.h;
        }
    }

    SDL_WindowFlags flags = api_flag | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN;

    // KMS/DRM (SDL's kmsdrm driver, no X11 or Wayland): SDL sets the display
    // to the mode closest to the new window's size, and going full screen
    // later doesn't set it back (SDL still takes the display for being in
    // its own mode). So the window starts full screen at the display's
    // current mode: its native resolution, not the 1920x1080 default.
    const char* driver = SDL_GetCurrentVideoDriver();
    if (driver != nullptr && std::strcmp(driver, "kmsdrm") == 0)
    {
        const SDL_DisplayMode* desktop = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
        if (desktop != nullptr)
        {
            width = desktop->w;
            height = desktop->h;
        }
        flags |= SDL_WINDOW_FULLSCREEN;
    }

    shell->window = SDL_CreateWindow(config->name, width, height, flags);
    if (shell->window == nullptr)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_CreateWindow failed: %s", SDL_GetError());
        return false;
    }
    set_window_icon(shell->window, config);
    return true;
}

// ---------------------------------------------------------------------------
// Create, destroy
// ---------------------------------------------------------------------------

bool app_shell_create(AppShell* shell, const AppShellConfig* config)
{
    SDL_SetAppMetadata(config->name, config->version, config->identifier);

    // SDL hides everything below ERROR for most categories by default, which
    // would also hide Vulkan validation warnings (logged as SDL_LOG_CATEGORY_GPU).
    SDL_SetLogPriorities(SDL_LOG_PRIORITY_INFO);

    // Devices SDL would take for gamepads that aren't, left out before SDL
    // opens anything: Android TV's "virtual-search" (the remote's search
    // key; Google 18d1:0100), on the SHIELD. (Other fakes are caught later:
    // input_devices_looks_fake.)
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES, "0x18D1/0x0100");

    // Android: the back button reaches the app as SDL_SCANCODE_AC_BACK
    // instead of leaving it (SDLActivity reads this when it's pressed), so
    // every app can go back one screen. Elsewhere SDL ignores the hint.
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD))
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_Init failed: %s", SDL_GetError());
        return false;
    }
    shell->sdl_ready = true;

    // The highest API that works, unless MULTITAP_GPU names one.
    const char* forced = SDL_getenv("MULTITAP_GPU");
    bool force_gl = forced != nullptr && std::strcmp(forced, "gl") == 0;
    bool force_vulkan = forced != nullptr && std::strcmp(forced, "vulkan") == 0;
    bool ready = false;
    if (!force_gl)
    {
        shell->api = GpuApi::vulkan;
        ready = app_shell_vulkan_create(shell, config);
        if (!ready && !force_vulkan)
        {
            SDL_LogInfo(SDL_LOG_CATEGORY_GPU, "No usable Vulkan: trying OpenGL ES");
            app_shell_vulkan_destroy(shell);
        }
    }
    if (!ready && !force_vulkan)
    {
        ready = app_shell_gl_create(shell, config);
    }
    if (!ready)
    {
        return false;
    }

    // Both APIs: ImGui's text fields tell the text input (the OSK) where they are.
    debug_ui_route_text_input(&shell->text_input);

    SDL_SetWindowPosition(shell->window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    if (!config->start_hidden)
    {
        app_shell_show(shell);
    }
    return true;
}

void app_shell_show(AppShell* shell)
{
    if (shell->shown)
    {
        return;
    }
    shell->shown = true;
    SDL_ShowWindow(shell->window);

    uint32_t width = 0;
    uint32_t height = 0;
    app_shell_window_size_in_pixels(shell->window, &width, &height);
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, "Window %ux%u pixels, display scale %.2f, %s",
                width, height, static_cast<double>(SDL_GetWindowDisplayScale(shell->window)),
                shell->api == GpuApi::gl ? "OpenGL ES" : "Vulkan");
}

void app_shell_destroy(AppShell* shell)
{
    if (shell->api == GpuApi::gl)
    {
        app_shell_gl_destroy(shell);
    }
    else
    {
        app_shell_vulkan_destroy(shell);
    }

    if (shell->sdl_ready)
    {
        SDL_Quit();
        shell->sdl_ready = false;
    }
}

// ---------------------------------------------------------------------------
// Per frame
// ---------------------------------------------------------------------------

bool app_shell_process_event(AppShell* shell, const SDL_Event* event)
{
    // A tap outside the focused text field may close the on-screen keyboard (both APIs).
    if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN)
    {
        text_input_pointer_down(&shell->text_input, shell->window, event->button.y);
    }
    else if (event->type == SDL_EVENT_FINGER_DOWN)
    {
        int32_t height = 0;
        SDL_GetWindowSize(shell->window, nullptr, &height);   // finger positions are 0..1
        text_input_pointer_down(&shell->text_input, shell->window, event->tfinger.y * static_cast<float>(height));
    }

    if (shell->api == GpuApi::gl)
    {
        app_shell_gl_process_event(shell, event);
    }
    else
    {
        app_shell_vulkan_process_event(shell, event);
    }
    return debug_ui_process_event(event);
}

bool app_shell_begin_frame(AppShell* shell)
{
    shell->frame_started = false;
    shell->acquire_tried = false;
    shell->acquire_wait_ns = 0;

    // What last frame's UI and the core session asked for.
    text_input_apply(&shell->text_input, shell->window);

    if (SDL_GetWindowFlags(shell->window) & SDL_WINDOW_MINIMIZED)
    {
        SDL_Delay(10);
        return false;
    }

    bool ready = shell->api == GpuApi::gl ? app_shell_gl_begin_frame(shell) : app_shell_vulkan_begin_frame(shell);
    if (!ready)
    {
        return false;
    }

    debug_ui_begin_frame();
    shell->frame_started = true;
    return true;
}

bool app_shell_acquire(AppShell* shell)
{
    if (!shell->frame_started)
    {
        return false;
    }
    if (!shell->acquire_tried)
    {
        shell->acquire_tried = true;
        uint64_t from_ns = SDL_GetTicksNS();
        // GL: nothing to acquire; the window's framebuffer is always there.
        shell->acquire_result = shell->api == GpuApi::gl
                                    ? RenderFrameResult::ok
                                    : app_shell_vulkan_acquire(shell);
        shell->acquire_wait_ns = SDL_GetTicksNS() - from_ns;
    }
    return shell->acquire_result == RenderFrameResult::ok;
}

ClearColor clear_color_rgb(uint32_t rgb)
{
    ClearColor color = {static_cast<float>((rgb >> 16) & 0xFFu) / 255.0f, static_cast<float>((rgb >> 8) & 0xFFu) / 255.0f,
                        static_cast<float>(rgb & 0xFFu) / 255.0f, 1.0f};
    return color;
}

bool app_shell_present(AppShell* shell, ClearColor clear_color)
{
    if (!shell->frame_started)
    {
        return true;
    }

    // Acquire BEFORE marking the frame finished: app_shell_acquire() refuses to
    // run outside a frame. (Getting this order wrong leaves an acquired frame
    // whose fence was reset but never submitted: the next frame waits forever.)
    bool acquired = app_shell_acquire(shell);
    shell->frame_started = false;

    if (shell->api == GpuApi::gl)
    {
        app_shell_gl_present(shell, clear_color);
        return true;
    }

    return app_shell_vulkan_present(shell, clear_color, acquired);
}

// ---------------------------------------------------------------------------
// Settings
// ---------------------------------------------------------------------------

bool app_shell_set_vsync(AppShell* shell, bool vsync)
{
    if (shell->swapchain.vsync == vsync)
    {
        return true;
    }
    shell->swapchain.vsync = vsync;
    if (shell->api == GpuApi::gl)
    {
        return app_shell_gl_set_vsync(shell, vsync);
    }
    return app_shell_vulkan_set_vsync(shell);
}

bool app_shell_vsync_forced(const AppShell* shell)
{
    if (shell->api == GpuApi::gl)
    {
        return app_shell_gl_vsync_forced(shell);
    }
    return app_shell_vulkan_vsync_forced(shell);
}

double app_shell_display_refresh_hz(const AppShell* shell)
{
    return app_loop_display_hz(shell->window);
}

void app_shell_set_frames_in_flight(AppShell* shell, uint32_t count)
{
    if (shell->api == GpuApi::gl)
    {
        app_shell_gl_set_frames_in_flight(shell, count);
        return;
    }
    app_shell_vulkan_set_frames_in_flight(shell, count);
}

uint32_t app_shell_frames_in_flight(const AppShell* shell)
{
    return shell->renderer.frames_in_flight;
}

void app_shell_set_wait_for_present(AppShell* shell, bool wait)
{
    shell->renderer.wait_for_present = wait;
}

bool app_shell_wait_for_present(const AppShell* shell)
{
    return shell->renderer.wait_for_present;
}

bool app_shell_waits_for_screen(const AppShell* shell)
{
    return shell->api == GpuApi::vulkan && app_shell_vulkan_waits_for_screen(shell);
}

// ---------------------------------------------------------------------------
// GPU info
// ---------------------------------------------------------------------------

void app_shell_gpu_info(const AppShell* shell, AppShellGpuInfo* info)
{
    if (shell->api == GpuApi::gl)
    {
        app_shell_gl_gpu_info(shell, info);
        return;
    }
    app_shell_vulkan_gpu_info(shell, info);
}
