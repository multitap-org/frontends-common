// The screen effect pass on OpenGL ES (gl_screen_effect.h).

#include "gl_screen_effect.h"

#include <cstring>

#include <SDL3/SDL_log.h>


#include "gl_texture.h"
#include "screen_effect_essl.h"
#include "ui_texture.h"

// The VHS shader's uniforms, in vhs_params_shader_values' order.
static const char* const VHS_UNIFORMS[VHS_SHADER_VECTORS] = {
    "u_grid", "u_tape", "u_beam", "u_fault", "u_tear", "u_strip_y", "u_strip_height",
};

static bool create_program(GlScreenEffect* effect, GlContext* context)
{
    GlFunctions* gl = &context->gl;
    bool vhs = effect->shader == ScreenEffectShader::vhs;
    if (!gl_compile_program(context, GL_QUAD_VERTEX_SHADER, "", vhs ? VHS_FRAG_ESSL : SCREEN_EFFECT_FRAG_ESSL,
                            vhs ? "the VHS pass" : "the screen effect", &effect->program))
    {
        return false;
    }
    effect->source = gl->GetUniformLocation(effect->program, "u_source");
    effect->source_rect = gl->GetUniformLocation(effect->program, "u_source_rect");
    effect->knobs = gl->GetUniformLocation(effect->program, "u_knobs");
    effect->flash_color = gl->GetUniformLocation(effect->program, "u_flash_color");
    for (uint32_t i = 0; vhs && i < VHS_SHADER_VECTORS; i++)
    {
        effect->vhs[i] = gl->GetUniformLocation(effect->program, VHS_UNIFORMS[i]);
    }
    return true;
}

static void delete_capture_objects(GlScreenEffect* effect, GlContext* context)
{
    GlFunctions* gl = &context->gl;
    if (effect->fence != nullptr && gl->DeleteSync != nullptr)
    {
        gl->DeleteSync(effect->fence);
    }
    if (effect->pack_buffer != 0)
    {
        gl->DeleteBuffers(1, &effect->pack_buffer);
    }
    effect->fence = nullptr;
    effect->pack_buffer = 0;
}

void gl_screen_effect_destroy(GlScreenEffect* effect, GlContext* context)
{
    if (context->context != nullptr)
    {
        gl_render_target_destroy(context, &effect->texture, &effect->framebuffer);
        delete_capture_objects(effect, context);
        if (effect->program != 0)
        {
            context->gl.DeleteProgram(effect->program);
        }
    }
    video_capture_free(&effect->captured);
    *effect = GlScreenEffect{};
}

bool gl_screen_effect_prepare(GlScreenEffect* effect, GlContext* context, const ViewportResult* viewport)
{
    effect->ready = false;
    if (effect->failed || viewport->width == 0 || viewport->height == 0)
    {
        return false;
    }
    uint64_t limit = static_cast<uint64_t>(context->max_texture_size);
    if (viewport->width > limit || viewport->height > limit)
    {
        return false;
    }
    if (effect->program == 0 && !create_program(effect, context))
    {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "GL: no screen effects");
        gl_screen_effect_destroy(effect, context);
        effect->failed = true;
        return false;
    }
    if (effect->texture == 0 || effect->width != viewport->width || effect->height != viewport->height)
    {
        gl_render_target_destroy(context, &effect->texture, &effect->framebuffer);
        effect->width = 0;
        effect->height = 0;
        if (!gl_render_target_create(context, viewport->width, viewport->height, &effect->texture, &effect->framebuffer))
        {
            return false;
        }
        effect->width = viewport->width;
        effect->height = viewport->height;
        SDL_LogInfo(SDL_LOG_CATEGORY_GPU, "Screen effect target (GL): %ux%u", effect->width, effect->height);
    }
    effect->viewport = *viewport;
    effect->ready = true;
    return true;
}

bool gl_screen_effect_shown_image(const GlScreenEffect* effect, float origin_x, float origin_y, ShownImage* image)
{
    if (!effect->ready)
    {
        return false;
    }
    // 1:1, nearest.
    shown_image_whole(ui_texture_from_gl(effect->texture), &effect->viewport, origin_x, origin_y, image);
    return true;
}

bool gl_screen_effect_request_capture(GlScreenEffect* effect)
{
    return video_capture_request(&effect->capture_state);
}

static void start_capture(GlScreenEffect* effect, uint32_t width, uint32_t height)
{
    video_capture_free(&effect->captured);
    effect->captured.width = width;
    effect->captured.height = height;
    effect->captured.pitch = width * 4;
    effect->captured.format = VideoCaptureFormat::rgba8;
    effect->captured.pixels = new uint8_t[static_cast<size_t>(width) * height * 4];
}

void gl_screen_effect_collect(GlScreenEffect* effect, GlContext* context)
{
    if (effect->capture_state != ScreenEffectCaptureState::recorded || effect->fence == nullptr)
    {
        return;
    }
    GlFunctions* gl = &context->gl;
    // A zero timeout only asks: never waits here.
    GLenum status = gl->ClientWaitSync(effect->fence, 0, 0);
    if (status != GLES3_ALREADY_SIGNALED && status != GLES3_CONDITION_SATISFIED)
    {
        if (status == GLES3_WAIT_FAILED)
        {
            SDL_LogWarn(SDL_LOG_CATEGORY_GPU, "GL: a screen capture's fence failed; capture dropped");
            delete_capture_objects(effect, context);
            effect->capture_state = ScreenEffectCaptureState::none;
        }
        return;
    }
    gl->DeleteSync(effect->fence);
    effect->fence = nullptr;
    size_t size = static_cast<size_t>(effect->capture_width) * effect->capture_height * 4;
    gl->BindBuffer(GLES3_PIXEL_PACK_BUFFER, effect->pack_buffer);
    void* mapped = gl->MapBufferRange(GLES3_PIXEL_PACK_BUFFER, 0, static_cast<GLsizeiptr>(size), GLES3_MAP_READ_BIT);
    bool ok = mapped != nullptr;
    if (ok)
    {
        start_capture(effect, effect->capture_width, effect->capture_height);
        std::memcpy(effect->captured.pixels, mapped, size);
        gl->UnmapBuffer(GLES3_PIXEL_PACK_BUFFER);
    }
    gl->BindBuffer(GLES3_PIXEL_PACK_BUFFER, 0);
    if (!ok)
    {
        SDL_LogWarn(SDL_LOG_CATEGORY_GPU, "GL: a screen capture couldn't be mapped; capture dropped");
        effect->capture_state = ScreenEffectCaptureState::none;
        return;
    }
    effect->capture_state = ScreenEffectCaptureState::ready;
}

// Reads the target back (bound as the framebuffer).
static void record_capture(GlScreenEffect* effect, GlContext* context)
{
    GlFunctions* gl = &context->gl;
    GLsizei width = static_cast<GLsizei>(effect->width);
    GLsizei height = static_cast<GLsizei>(effect->height);
    gl->PixelStorei(GL_PACK_ALIGNMENT, 4);   // rows of 4-byte pixels: always packed
    if (gl_context_has_async_read(context))
    {
        size_t size = static_cast<size_t>(effect->width) * effect->height * 4;
        if (effect->pack_buffer == 0)
        {
            gl->GenBuffers(1, &effect->pack_buffer);
        }
        gl->BindBuffer(GLES3_PIXEL_PACK_BUFFER, effect->pack_buffer);
        gl->BufferData(GLES3_PIXEL_PACK_BUFFER, static_cast<GLsizeiptr>(size), nullptr, GLES3_STREAM_READ);
        // With a pack buffer bound the "pointer" is an offset into it, and
        // the call returns at once.
        gl->ReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        gl->BindBuffer(GLES3_PIXEL_PACK_BUFFER, 0);
        effect->fence = gl->FenceSync(GLES3_SYNC_GPU_COMMANDS_COMPLETE, 0);
        effect->capture_width = effect->width;
        effect->capture_height = effect->height;
        effect->capture_state = effect->fence != nullptr ? ScreenEffectCaptureState::recorded
                                                         : ScreenEffectCaptureState::none;
        return;
    }
    // GLES 2 / the browser: waits for the GPU (see the top of the header).
    start_capture(effect, effect->width, effect->height);
    gl->ReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, effect->captured.pixels);
    effect->capture_state = ScreenEffectCaptureState::ready;
}

// The pass up to its own uniforms: bound, the source set.
static void begin_pass(GlScreenEffect* effect, GlContext* context, const GlScreenEffectSource* source)
{
    GlFunctions* gl = &context->gl;
    gl->BindFramebuffer(GL_FRAMEBUFFER, effect->framebuffer);
    gl->Viewport(0, 0, static_cast<GLsizei>(effect->width), static_cast<GLsizei>(effect->height));
    gl_draw_state_off(context);
    gl->UseProgram(effect->program);
    gl->ActiveTexture(GL_TEXTURE0);
    gl->BindTexture(GL_TEXTURE_2D, source->texture);
    GLint filter = source->linear ? GL_LINEAR : GL_NEAREST;   // the GUI changes it too: set on every use
    gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    gl->Uniform1i(effect->source, 0);
    gl->Uniform4f(effect->source_rect, source->rect[0], source->rect[1], source->rect[2], source->rect[3]);
}

static void draw_pass(GlContext* context)
{
    gl_draw_quad(context);
    context->gl.UseProgram(0);
}

void gl_screen_effect_record(GlScreenEffect* effect, GlContext* context, const GlScreenEffectSource* source,
                             const ScreenEffectParams* params)
{
    if (!effect->ready || effect->framebuffer == 0 || source->texture == 0 || effect->shader != ScreenEffectShader::effects)
    {
        return;
    }
    GlFunctions* gl = &context->gl;
    bool capture = effect->capture_state == ScreenEffectCaptureState::requested;
    ScreenEffectShaderValues values = {};
    screen_effect_params_shader_values(params, capture, &values);   // a capture shows the picture itself
    const float* knobs = values.knobs;
    const float* flash_color = values.flash_color;
    begin_pass(effect, context, source);
    gl->Uniform4f(effect->knobs, knobs[0], knobs[1], knobs[2], knobs[3]);
    gl->Uniform4f(effect->flash_color, flash_color[0], flash_color[1], flash_color[2], flash_color[3]);
    draw_pass(context);
    if (capture)
    {
        record_capture(effect, context);
    }
    gl->BindFramebuffer(GL_FRAMEBUFFER, 0);
    gl_check_errors(context, "screen effect");
}

void gl_screen_effect_record_vhs(GlScreenEffect* effect, GlContext* context, const GlScreenEffectSource* source,
                                 const VhsParams* params)
{
    if (!effect->ready || effect->framebuffer == 0 || source->texture == 0 || effect->shader != ScreenEffectShader::vhs)
    {
        return;
    }
    GlFunctions* gl = &context->gl;
    VhsShaderValues values = {};
    vhs_params_shader_values(params, effect->width, effect->height, &values);
    begin_pass(effect, context, source);
    for (uint32_t i = 0; i < VHS_SHADER_VECTORS; i++)
    {
        const float* vector = values.vectors[i];
        gl->Uniform4f(effect->vhs[i], vector[0], vector[1], vector[2], vector[3]);
    }
    draw_pass(context);
    gl->BindFramebuffer(GL_FRAMEBUFFER, 0);
    gl_check_errors(context, "VHS pass");
}

bool gl_screen_effect_capture_take(GlScreenEffect* effect, VideoCapture* capture)
{
    return video_capture_take(&effect->capture_state, &effect->captured, capture);
}
