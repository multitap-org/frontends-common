// Dear ImGui glue (debug_ui.h): the context, the SDL3 and OpenGL backends, the
// frame, and ui_texture.h for GL. ImGui's Vulkan backend is debug_ui_vulkan.cpp.

#include "debug_ui.h"

#include <cstdlib>
#include <cstring>

#include <SDL3/SDL.h>

#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_opengl3.h"

#include "debug_ui_vulkan.h"
#include "text_input.h"

// Which renderer backend ImGui was set up with (ImGui itself is one global
// context; this goes with it).
static DebugUiRenderer g_renderer = DebugUiRenderer::none;
static SDL_Window*     g_window = nullptr;
static float           g_zoom_width = 0.0f;    // debug_ui_set_zoom (0: off)
static float           g_zoom_height = 0.0f;

void debug_ui_set_renderer(DebugUiRenderer renderer)
{
    g_renderer = renderer;
}

void debug_ui_create_context(SDL_Window* window)
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    g_window = window;

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    // No gamepad navigation yet: SDL takes some devices for gamepads that
    // aren't (a keyboard's thumbstick receiver reads as a stick held all the
    // way up), and ImGui then scrolls the focused window to the top every
    // frame. To come back with the input work, ignoring such devices.

    // Scale for high-DPI displays (e.g. 150% on Windows, Retina on macOS).
    float display_scale = SDL_GetWindowDisplayScale(window);
    if (display_scale <= 0.0f)
    {
        display_scale = 1.0f;
    }

    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.FrameRounding = 3.0f;
    style.GrabRounding  = 3.0f;
    style.ScaleAllSizes(display_scale);
    style.FontScaleDpi = display_scale;
}

bool debug_ui_init_gl(SDL_Window* window, SDL_GLContext context, const char* glsl_version)
{
    debug_ui_create_context(window);
    if (!ImGui_ImplSDL3_InitForOpenGL(window, context))
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "ImGui_ImplSDL3_InitForOpenGL failed");
        return false;
    }
    if (!ImGui_ImplOpenGL3_Init(glsl_version))
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "ImGui_ImplOpenGL3_Init failed");
        return false;
    }
    debug_ui_set_renderer(DebugUiRenderer::gl);
    return true;
}

void debug_ui_shutdown()
{
    if (ImGui::GetCurrentContext() == nullptr)
    {
        return;
    }
    ImGuiIO& io = ImGui::GetIO();
    if (io.BackendRendererUserData != nullptr)
    {
        if (g_renderer == DebugUiRenderer::gl)
        {
            ImGui_ImplOpenGL3_Shutdown();
        }
        else
        {
            debug_ui_vulkan_shutdown();
        }
    }
    if (io.BackendPlatformUserData != nullptr)
    {
        ImGui_ImplSDL3_Shutdown();
    }
    ImGui::DestroyContext();
    g_renderer = DebugUiRenderer::none;
}

// ImGui calls this (during EndFrame) when its text input state changes: a
// field got or lost focus, or its caret moved.
static void imgui_set_ime_data(ImGuiContext*, ImGuiViewport*, ImGuiPlatformImeData* data)
{
    TextInput* input = static_cast<TextInput*>(ImGui::GetPlatformIO().Platform_ImeUserData);
    if (input == nullptr)
    {
        return;
    }
    TextInputRect area = {};
    area.x = static_cast<int32_t>(data->InputPos.x);
    area.y = static_cast<int32_t>(data->InputPos.y);
    area.w = 1;
    area.h = static_cast<int32_t>(data->InputLineHeight);
    text_input_set_ui_field(input, data->WantVisible || data->WantTextInput, &area);
}

void debug_ui_route_text_input(TextInput* input)
{
    // Replaces the SDL3 backend's handler (set by ImGui_ImplSDL3_Init); the
    // backend's per-frame IME update then has nothing to do.
    ImGuiPlatformIO& platform_io = ImGui::GetPlatformIO();
    platform_io.Platform_SetImeDataFn = imgui_set_ime_data;
    platform_io.Platform_ImeUserData = input;
}

bool debug_ui_process_event(const SDL_Event* event)
{
    return ImGui_ImplSDL3_ProcessEvent(event);
}

void debug_ui_begin_frame()
{
    if (g_renderer == DebugUiRenderer::gl)
    {
        ImGui_ImplOpenGL3_NewFrame();
    }
    else
    {
        debug_ui_vulkan_new_frame();
    }
    ImGui_ImplSDL3_NewFrame();
    if (g_zoom_width > 0.0f && g_zoom_height > 0.0f)
    {
        // The same framebuffer, named in the zoomed screen's pixels.
        ImGuiIO& io = ImGui::GetIO();
        float pixels_x = io.DisplaySize.x * io.DisplayFramebufferScale.x;
        float pixels_y = io.DisplaySize.y * io.DisplayFramebufferScale.y;
        io.DisplaySize = ImVec2(g_zoom_width, g_zoom_height);
        io.DisplayFramebufferScale = ImVec2(pixels_x / g_zoom_width, pixels_y / g_zoom_height);
    }
    ImGui::NewFrame();
}

void debug_ui_set_zoom(float width, float height)
{
    g_zoom_width = width > 0.0f && height > 0.0f ? width : 0.0f;
    g_zoom_height = width > 0.0f && height > 0.0f ? height : 0.0f;
}

void debug_ui_zoom_event(SDL_Event* event)
{
    int32_t width = 0;
    int32_t height = 0;
    if (g_zoom_width <= 0.0f || g_window == nullptr || !SDL_GetWindowSize(g_window, &width, &height) || width <= 0 ||
        height <= 0)
    {
        return;
    }
    // From the window's points (where SDL puts the pointer) to the zoomed screen's.
    float x = g_zoom_width / static_cast<float>(width);
    float y = g_zoom_height / static_cast<float>(height);
    switch (event->type)
    {
        case SDL_EVENT_MOUSE_MOTION:
            event->motion.x *= x;
            event->motion.y *= y;
            event->motion.xrel *= x;
            event->motion.yrel *= y;
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            event->button.x *= x;
            event->button.y *= y;
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            event->wheel.mouse_x *= x;
            event->wheel.mouse_y *= y;
            break;
        default:
            break;   // (fingers are 0..1 of the window: the same on both)
    }
}

// With the ImGui context, which is global too.
static DebugUiDrawDataHook g_draw_data_hook = nullptr;
static void*               g_draw_data_hook_user = nullptr;

void debug_ui_set_draw_data_hook(DebugUiDrawDataHook hook, void* user)
{
    g_draw_data_hook = hook;
    g_draw_data_hook_user = user;
}

ImDrawData* debug_ui_finish_frame()
{
    ImGui::Render();
    if (g_draw_data_hook != nullptr)
    {
        g_draw_data_hook(ImGui::GetDrawData(), g_draw_data_hook_user);
    }
    return ImGui::GetDrawData();
}

void debug_ui_render_gl()
{
    ImGui_ImplOpenGL3_RenderDrawData(debug_ui_finish_frame());
}

void debug_ui_end_frame_without_render()
{
    ImGui::EndFrame();
}

// ---------------------------------------------------------------------------
// Textures
// ---------------------------------------------------------------------------

// ui_texture.h for ImGui (ui_texture_add_vulkan is in debug_ui_vulkan.cpp).

uint64_t ui_texture_from_gl(uint32_t texture)
{
    // ImGui's GL backend draws a texture by its own name.
    return texture;
}

void ui_texture_remove(uint64_t texture)
{
    // On GL the handle is the texture's own name: nothing was registered.
    if (g_renderer == DebugUiRenderer::vulkan)
    {
        debug_ui_vulkan_remove_texture(texture);
    }
}
