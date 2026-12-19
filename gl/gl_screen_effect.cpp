// The screen effect pass on OpenGL ES (gl_screen_effect.h).

#include "gl_screen_effect.h"

#include <cstring>

#include <SDL3/SDL_log.h>


#include "gl_texture.h"
#include "ui_texture.h"

// GLSL ES 1.00, the same quad as the copy program (gl_context.cpp): row 0 of
// the source (the picture's top) lands at the target's y = 0, so the target
// keeps the uploaded orientation and the GUI draws it the right way up.
static const char* EFFECT_VERTEX_SHADER =
    "attribute vec2 a_position;\n"
    "varying vec2 v_coord;\n"
    "void main()\n"
    "{\n"
    "    v_coord = a_position;\n"
    "    gl_Position = vec4(a_position * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";

// shaders/screen_effect.frag, in GLSL ES 1.00 (keep both in step). highp
// where there is some, for the same reason as the copy program's.
static const char* EFFECT_FRAGMENT_SHADER =
    "#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
    "precision highp float;\n"
    "#else\n"
    "precision mediump float;\n"
    "#endif\n"
    "uniform sampler2D u_source;\n"
    "uniform vec4 u_source_rect;\n"
    "uniform vec4 u_knobs;\n"
    "uniform vec4 u_flash_color;\n"
    "varying vec2 v_coord;\n"
    "void main()\n"
    "{\n"
    "    vec2 coord = (v_coord - 0.5) / u_knobs.x + 0.5;\n"
    "    coord = clamp(coord, 0.0, 1.0);\n"
    "    vec3 color = texture2D(u_source, u_source_rect.xy + coord * u_source_rect.zw).rgb;\n"
    "    float luma = dot(color, vec3(0.299, 0.587, 0.114));\n"
    "    color = mix(color, vec3(luma), u_knobs.y);\n"
    "    color = mix(color, u_flash_color.rgb, u_knobs.z);\n"
    "    float edge = min(v_coord.y, 1.0 - v_coord.y);\n"
    "    if (edge < u_knobs.w)\n"
    "    {\n"
    "        color = vec3(0.0);\n"
    "    }\n"
    "    gl_FragColor = vec4(color, 1.0);\n"
    "}\n";

// shaders/vhs.frag, the same way.
static const char* VHS_FRAGMENT_SHADER =
    "#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
    "precision highp float;\n"
    "#else\n"
    "precision mediump float;\n"
    "#endif\n"
    "uniform sampler2D u_source;\n"
    "uniform vec4 u_source_rect;\n"
    "uniform vec4 u_grid;\n"
    "uniform vec4 u_tape;\n"
    "uniform vec4 u_beam;\n"
    "uniform vec4 u_fault;\n"
    "uniform vec4 u_tear;\n"
    "uniform vec4 u_strip_y;\n"
    "uniform vec4 u_strip_height;\n"
    "varying vec2 v_coord;\n"
    "float hash(vec2 cell, float seed)\n"
    "{\n"
    "    vec3 p = fract(vec3(cell, seed) * 0.1031);\n"
    "    p += dot(p, p.zyx + 31.32);\n"
    "    return fract((p.x + p.y) * p.z);\n"
    "}\n"
    "vec3 picture(vec2 coord, float dots)\n"
    "{\n"
    "    vec2 place = vec2(clamp(coord.x - dots / u_grid.x, 0.0, 1.0), coord.y);\n"
    "    vec3 color = texture2D(u_source, u_source_rect.xy + place * u_source_rect.zw).rgb;\n"
    "    float luma = dot(color, vec3(0.299, 0.587, 0.114));\n"
    "    return vec3(luma, color.b - luma, color.r - luma);\n"
    "}\n"
    "vec3 bars(vec3 color, float y, float top, float height, float strip)\n"
    "{\n"
    "    if (y < top || y >= top + height)\n"
    "    {\n"
    "        return color;\n"
    "    }\n"
    "    float x = v_coord.x;\n"
    "    if (height < 1.0)\n"
    "    {\n"
    "        x = fract(x + hash(vec2(strip, 1.0), u_strip_y.w) + (hash(vec2(strip, 2.0), u_grid.z) - 0.5) * 0.016);\n"
    "    }\n"
    "    float bar = min(floor(x * 7.0), 6.0);\n"
    "    vec3 shown = vec3(mod(floor(bar * 0.5), 2.0) < 0.5 ? 0.75 : 0.0, bar < 3.5 ? 0.75 : 0.0, mod(bar, 2.0) < 0.5 ? 0.75 : 0.0);\n"
    "    return mix(color, shown, u_beam.w);\n"
    "}\n"
    "void main()\n"
    "{\n"
    "    vec2 cell = floor(v_coord * u_grid.xy);\n"
    "    float y = (cell.y + 0.5) / u_grid.y;\n"
    "    float seed = u_grid.z;\n"
    "    float near = u_fault.y > 0.0 ? clamp(1.0 - abs(y - u_fault.x) / u_fault.y, 0.0, 1.0) : 0.0;\n"
    "    float foot = max(0.0, y - 0.953) * 192.0;\n"
    "    float move = u_tape.z * ((hash(vec2(cell.y, 3.0), seed) - 0.5) * 0.006 + foot * (0.0086 + 0.0059 * hash(vec2(cell.y, 5.0), seed))) +\n"
    "                 near * near * u_fault.z;\n"
    "    vec2 coord = vec2(v_coord.x - move, v_coord.y);\n"
    "    vec3 here = picture(coord, 0.0);\n"
    "    float soft = here.x * 0.62 + picture(coord, 1.0).x * 0.24 + picture(coord, 2.0).x * 0.14;\n"
    "    float luma = mix(soft, here.x, 0.35);\n"
    "    vec2 tint = here.yz;\n"
    "    float weight = 1.0;\n"
    "    float total = 1.0;\n"
    "    for (int i = 1; i < 8; i++)\n"
    "    {\n"
    "        weight *= 0.7;\n"
    "        tint += picture(coord, float(i) * 3.0 * u_tape.y).yz * weight;\n"
    "        total += weight;\n"
    "    }\n"
    "    tint *= (1.0 + 0.25 * u_tape.y) / total;\n"
    "    if (near > 0.3 && u_fault.w > 0.5)\n"
    "    {\n"
    "        tint = vec2(-tint.y, tint.x);\n"
    "    }\n"
    "    vec3 color = vec3(luma + tint.y, luma - 0.194 * tint.x - 0.509 * tint.y, luma + tint.x);\n"
    "    vec3 plain = vec3(here.x + here.z, here.x - 0.194 * here.y - 0.509 * here.z, here.x + here.y);\n"
    "    color = clamp(mix(plain, color, u_grid.w), 0.0, 1.0);\n"
    "    if (u_beam.w > 0.0)\n"
    "    {\n"
    "        color = bars(color, y, u_strip_y.x, u_strip_height.x, 0.0);\n"
    "        color = bars(color, y, u_strip_y.y, u_strip_height.y, 1.0);\n"
    "        color = bars(color, y, u_strip_y.z, u_strip_height.z, 2.0);\n"
    "    }\n"
    "    float noise = u_tape.x;\n"
    "    if (min(abs(y - u_tear.x), abs(y - u_tear.y)) < u_tear.w)\n"
    "    {\n"
    "        noise = max(noise, u_tear.z);\n"
    "    }\n"
    "    color = mix(color, vec3(hash(cell, seed)), noise);\n"
    "    float behind = (u_beam.x - y) * 192.0;\n"
    "    if (behind > 12.0 && behind < 90.0)\n"
    "    {\n"
    "        color *= 1.0 - u_beam.z * (90.0 - behind) / 78.0;\n"
    "    }\n"
    "    if (behind > 0.0 && behind < 16.0)\n"
    "    {\n"
    "        color = mix(color, vec3(1.0), u_beam.y * min(1.0, min(behind / 3.0, (16.0 - behind) / 5.0)));\n"
    "    }\n"
    "    if (hash(vec2(cell.y, 7.0), seed) < u_tape.w * (near > 0.0 ? 0.09 : 0.008))\n"
    "    {\n"
    "        float start = hash(vec2(cell.y, 11.0), seed);\n"
    "        float along = (v_coord.x - start) / (0.02 + 0.16 * hash(vec2(cell.y, 13.0), seed));\n"
    "        if (along >= 0.0 && along < 1.0)\n"
    "        {\n"
    "            color = mix(color, vec3(1.0), (1.0 - along) * 0.85 * u_grid.w);\n"
    "        }\n"
    "    }\n"
    "    gl_FragColor = vec4(color, 1.0);\n"
    "}\n";

// Its uniforms, in vhs_params_shader_values' order.
static const char* const VHS_UNIFORMS[VHS_SHADER_VECTORS] = {
    "u_grid", "u_tape", "u_beam", "u_fault", "u_tear", "u_strip_y", "u_strip_height",
};

static GLuint compile(GlContext* context, GLenum type, const char* source)
{
    GlFunctions* gl = &context->gl;
    GLuint shader = gl->CreateShader(type);
    gl->ShaderSource(shader, 1, &source, nullptr);
    gl->CompileShader(shader);
    GLint compiled = GL_FALSE;
    gl->GetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled != GL_TRUE)
    {
        char log[1024] = {};
        gl->GetShaderInfoLog(shader, sizeof(log), nullptr, log);
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "GL: the screen effect's %s shader didn't compile: %s",
                     type == GL_VERTEX_SHADER ? "vertex" : "fragment", log);
        gl->DeleteShader(shader);
        return 0;
    }
    return shader;
}

static bool create_program(GlScreenEffect* effect, GlContext* context)
{
    GlFunctions* gl = &context->gl;
    GLuint vertex = compile(context, GL_VERTEX_SHADER, EFFECT_VERTEX_SHADER);
    bool vhs = effect->shader == ScreenEffectShader::vhs;
    GLuint fragment = compile(context, GL_FRAGMENT_SHADER, vhs ? VHS_FRAGMENT_SHADER : EFFECT_FRAGMENT_SHADER);
    bool ok = vertex != 0 && fragment != 0;
    if (ok)
    {
        effect->program = gl->CreateProgram();
        gl->AttachShader(effect->program, vertex);
        gl->AttachShader(effect->program, fragment);
        gl->BindAttribLocation(effect->program, 0, "a_position");
        gl->LinkProgram(effect->program);
        GLint linked = GL_FALSE;
        gl->GetProgramiv(effect->program, GL_LINK_STATUS, &linked);
        if (linked != GL_TRUE)
        {
            char log[1024] = {};
            gl->GetProgramInfoLog(effect->program, sizeof(log), nullptr, log);
            SDL_LogError(SDL_LOG_CATEGORY_GPU, "GL: the screen effect program didn't link: %s", log);
            ok = false;
        }
    }
    if (vertex != 0)
    {
        gl->DeleteShader(vertex);
    }
    if (fragment != 0)
    {
        gl->DeleteShader(fragment);
    }
    if (!ok)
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
    // The GUI's GL backend (ImGui's) sets and restores its own state around
    // its draws; ours runs between them with these off.
    gl->Disable(GL_BLEND);
    gl->Disable(GL_SCISSOR_TEST);
    gl->Disable(GL_DEPTH_TEST);
    gl->Disable(GL_CULL_FACE);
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
    GlFunctions* gl = &context->gl;
    gl->BindBuffer(GL_ARRAY_BUFFER, context->copy.quad);
    gl->VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    gl->EnableVertexAttribArray(0);
    gl->DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    gl->BindBuffer(GL_ARRAY_BUFFER, 0);
    gl->UseProgram(0);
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
