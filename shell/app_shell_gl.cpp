// The shell's OpenGL ES side (app_shell_gpu.h): the context, ImGui's GL
// backend, presenting, the GL settings. app_shell.cpp chooses the API and
// calls these; the Vulkan side is app_shell_vulkan.cpp.

#include "app_shell_gpu.h"

#include <cstdio>

#include <SDL3/SDL.h>

#include "debug_ui.h"

// A build whose ImGui GL backend is GLES 2's (the Android 5 APK, or a Linux
// build that tests like it) asks for GLES 2.0; others for 3.0.
#if defined(MULTITAP_GL_ES2)
constexpr bool GL_ES2_BUILD = true;
#else
constexpr bool GL_ES2_BUILD = false;
#endif

// ---------------------------------------------------------------------------
// Create, destroy
// ---------------------------------------------------------------------------

// OpenGL ES: window -> context -> ImGui.
bool app_shell_gl_create(AppShell* shell, const AppShellConfig* config)
{
    shell->api = GpuApi::gl;
    gl_context_set_attributes(GL_ES2_BUILD);
    if (!app_shell_create_window(shell, config, SDL_WINDOW_OPENGL))
    {
        return false;
    }
    if (!gl_context_create(&shell->gl, shell->window, GL_ES2_BUILD))
    {
        return false;
    }
    // Vsync on until the frontend says otherwise (as the Vulkan swapchain starts with FIFO).
    shell->swapchain.vsync = true;
    shell->gl.swap_interval = SDL_GL_SetSwapInterval(1) ? 1 : 0;
    if (!debug_ui_init_gl(shell->window, shell->gl.context, gl_context_imgui_glsl_version(&shell->gl)))
    {
        // The context (and a backend that did start) would stay behind, and
        // a fallback to the other API would make a second one.
        debug_ui_shutdown();
        return false;
    }
    shell->debug_ui_ready = true;
    return true;
}

void app_shell_gl_destroy(AppShell* shell)
{
    if (shell->debug_ui_ready)
    {
        debug_ui_shutdown();
        shell->debug_ui_ready = false;
    }
    gl_context_destroy(&shell->gl);
    if (shell->window != nullptr)
    {
        SDL_DestroyWindow(shell->window);
        shell->window = nullptr;
    }
}

// ---------------------------------------------------------------------------
// Per frame
// ---------------------------------------------------------------------------

void app_shell_gl_process_event(AppShell* shell, const SDL_Event* event)
{
    // SDL keeps the EGL surface in step with the window itself.
    if (event->type == SDL_EVENT_DID_ENTER_BACKGROUND)
    {
        shell->in_background = true;
    }
    else if (event->type == SDL_EVENT_DID_ENTER_FOREGROUND)
    {
        shell->in_background = false;
    }
}

// False: skip this frame (in the background, where there's nothing to draw on).
bool app_shell_gl_begin_frame(AppShell* shell)
{
    if (shell->in_background)
    {
        SDL_Delay(10);
        return false;
    }
    return true;
}

// GL: clear, ImGui, swap. Uploads and picture copies already ran (GL calls
// run as they're made, in the order made).
void app_shell_gl_present(AppShell* shell, ClearColor clear_color)
{
    GlFunctions* gl = &shell->gl.gl;
    uint32_t width = 0;
    uint32_t height = 0;
    app_shell_window_size_in_pixels(shell->window, &width, &height);
    gl->BindFramebuffer(GL_FRAMEBUFFER, 0);
    gl->Viewport(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height));
    gl->Disable(GL_SCISSOR_TEST);
    gl->ClearColor(clear_color.r, clear_color.g, clear_color.b, clear_color.a);
    gl->Clear(GL_COLOR_BUFFER_BIT);
    uint64_t started = SDL_GetTicksNS();
    debug_ui_render_gl();
    uint64_t drawn = SDL_GetTicksNS();
    if (!SDL_GL_SwapWindow(shell->window))
    {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "SDL_GL_SwapWindow failed: %s", SDL_GetError());
    }
    uint64_t swapped = SDL_GetTicksNS();
    // Low latency: wait for the GPU to finish this frame (GL can't wait for
    // the screen), so the next frame starts as late as possible.
    if (shell->renderer.wait_for_present)
    {
        gl->Finish();
    }
    uint64_t finished = SDL_GetTicksNS();
    // A present that takes a quarter of a second is a stall (a driver or a
    // surface problem): said in the log, at most once a second.
    constexpr uint64_t STALL_NS = 250000000;
    if ((swapped - drawn > STALL_NS || finished - swapped > STALL_NS || drawn - started > STALL_NS) &&
        finished - shell->gl.stall_logged_ns > 1000000000)
    {
        shell->gl.stall_logged_ns = finished;
        SDL_LogWarn(SDL_LOG_CATEGORY_GPU, "GL present stalled: ImGui %.0f ms, swap %.0f ms, finish %.0f ms",
                    static_cast<double>(drawn - started) / 1e6, static_cast<double>(swapped - drawn) / 1e6,
                    static_cast<double>(finished - swapped) / 1e6);
    }
    gl_check_errors(&shell->gl, "present");
}

// ---------------------------------------------------------------------------
// Settings and info
// ---------------------------------------------------------------------------

// `vsync`: the value just stored in swapchain.vsync.
bool app_shell_gl_set_vsync(AppShell* shell, bool vsync)
{
    // Off may be refused (some drivers, every browser): then it stays on.
    if (SDL_GL_SetSwapInterval(vsync ? 1 : 0))
    {
        shell->gl.swap_interval = vsync ? 1 : 0;
    }
    return true;
}

bool app_shell_gl_vsync_forced(const AppShell* shell)
{
    return !shell->swapchain.vsync && shell->gl.swap_interval != 0;
}

void app_shell_gl_set_frames_in_flight(AppShell* shell, uint32_t count)
{
    // The driver decides how far ahead GL runs; kept for the getter.
    shell->renderer.frames_in_flight = count < 1 ? 1 : (count > FRAMES_IN_FLIGHT ? FRAMES_IN_FLIGHT : count);
}

void app_shell_gl_gpu_info(const AppShell* shell, AppShellGpuInfo* info)
{
    uint32_t width = 0;
    uint32_t height = 0;
    app_shell_window_size_in_pixels(shell->window, &width, &height);
    std::snprintf(info->device, sizeof(info->device), "%s", shell->gl.renderer);
    std::snprintf(info->api, sizeof(info->api), "%s", shell->gl.version);
    std::snprintf(info->swapchain, sizeof(info->swapchain), "%ux%u, swap interval %d", width, height,
                  shell->gl.swap_interval);
#if defined(NDEBUG)
    std::snprintf(info->validation, sizeof(info->validation), "GL errors: not checked");
#else
    std::snprintf(info->validation, sizeof(info->validation), "GL errors: logged");
#endif
}
