// OpenGL ES: the GL functions, the copy program and the context (gl_context.h).

#include "gl_context.h"

#include <cstdio>
#include <cstring>

#include <SDL3/SDL_log.h>

// ---------------------------------------------------------------------------
// Functions
// ---------------------------------------------------------------------------

static SDL_FunctionPointer load(const char* name, bool* ok)
{
    SDL_FunctionPointer function = SDL_GL_GetProcAddress(name);
    if (function == nullptr)
    {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "GL: %s is missing", name);
        *ok = false;
    }
    return function;
}

// Function pointers from SDL's loader: the only reinterpret_casts here
// (STYLE.md: function pointers from loaders).
static bool load_functions(GlFunctions* f)
{
    bool ok = true;
    f->GetString = reinterpret_cast<PFNGLGETSTRINGPROC>(load("glGetString", &ok));
    f->GetIntegerv = reinterpret_cast<PFNGLGETINTEGERVPROC>(load("glGetIntegerv", &ok));
    f->GetError = reinterpret_cast<PFNGLGETERRORPROC>(load("glGetError", &ok));
    f->Viewport = reinterpret_cast<PFNGLVIEWPORTPROC>(load("glViewport", &ok));
    f->ClearColor = reinterpret_cast<PFNGLCLEARCOLORPROC>(load("glClearColor", &ok));
    f->Clear = reinterpret_cast<PFNGLCLEARPROC>(load("glClear", &ok));
    f->Enable = reinterpret_cast<PFNGLENABLEPROC>(load("glEnable", &ok));
    f->Disable = reinterpret_cast<PFNGLDISABLEPROC>(load("glDisable", &ok));
    f->Finish = reinterpret_cast<PFNGLFINISHPROC>(load("glFinish", &ok));
    f->GenTextures = reinterpret_cast<PFNGLGENTEXTURESPROC>(load("glGenTextures", &ok));
    f->DeleteTextures = reinterpret_cast<PFNGLDELETETEXTURESPROC>(load("glDeleteTextures", &ok));
    f->BindTexture = reinterpret_cast<PFNGLBINDTEXTUREPROC>(load("glBindTexture", &ok));
    f->ActiveTexture = reinterpret_cast<PFNGLACTIVETEXTUREPROC>(load("glActiveTexture", &ok));
    f->TexImage2D = reinterpret_cast<PFNGLTEXIMAGE2DPROC>(load("glTexImage2D", &ok));
    f->TexSubImage2D = reinterpret_cast<PFNGLTEXSUBIMAGE2DPROC>(load("glTexSubImage2D", &ok));
    f->TexParameteri = reinterpret_cast<PFNGLTEXPARAMETERIPROC>(load("glTexParameteri", &ok));
    f->PixelStorei = reinterpret_cast<PFNGLPIXELSTOREIPROC>(load("glPixelStorei", &ok));
    f->GenFramebuffers = reinterpret_cast<PFNGLGENFRAMEBUFFERSPROC>(load("glGenFramebuffers", &ok));
    f->DeleteFramebuffers = reinterpret_cast<PFNGLDELETEFRAMEBUFFERSPROC>(load("glDeleteFramebuffers", &ok));
    f->BindFramebuffer = reinterpret_cast<PFNGLBINDFRAMEBUFFERPROC>(load("glBindFramebuffer", &ok));
    f->FramebufferTexture2D = reinterpret_cast<PFNGLFRAMEBUFFERTEXTURE2DPROC>(load("glFramebufferTexture2D", &ok));
    f->CheckFramebufferStatus =
        reinterpret_cast<PFNGLCHECKFRAMEBUFFERSTATUSPROC>(load("glCheckFramebufferStatus", &ok));
    f->CreateShader = reinterpret_cast<PFNGLCREATESHADERPROC>(load("glCreateShader", &ok));
    f->ShaderSource = reinterpret_cast<PFNGLSHADERSOURCEPROC>(load("glShaderSource", &ok));
    f->CompileShader = reinterpret_cast<PFNGLCOMPILESHADERPROC>(load("glCompileShader", &ok));
    f->GetShaderiv = reinterpret_cast<PFNGLGETSHADERIVPROC>(load("glGetShaderiv", &ok));
    f->GetShaderInfoLog = reinterpret_cast<PFNGLGETSHADERINFOLOGPROC>(load("glGetShaderInfoLog", &ok));
    f->DeleteShader = reinterpret_cast<PFNGLDELETESHADERPROC>(load("glDeleteShader", &ok));
    f->CreateProgram = reinterpret_cast<PFNGLCREATEPROGRAMPROC>(load("glCreateProgram", &ok));
    f->AttachShader = reinterpret_cast<PFNGLATTACHSHADERPROC>(load("glAttachShader", &ok));
    f->BindAttribLocation = reinterpret_cast<PFNGLBINDATTRIBLOCATIONPROC>(load("glBindAttribLocation", &ok));
    f->LinkProgram = reinterpret_cast<PFNGLLINKPROGRAMPROC>(load("glLinkProgram", &ok));
    f->GetProgramiv = reinterpret_cast<PFNGLGETPROGRAMIVPROC>(load("glGetProgramiv", &ok));
    f->GetProgramInfoLog = reinterpret_cast<PFNGLGETPROGRAMINFOLOGPROC>(load("glGetProgramInfoLog", &ok));
    f->DeleteProgram = reinterpret_cast<PFNGLDELETEPROGRAMPROC>(load("glDeleteProgram", &ok));
    f->UseProgram = reinterpret_cast<PFNGLUSEPROGRAMPROC>(load("glUseProgram", &ok));
    f->GetUniformLocation = reinterpret_cast<PFNGLGETUNIFORMLOCATIONPROC>(load("glGetUniformLocation", &ok));
    f->Uniform1i = reinterpret_cast<PFNGLUNIFORM1IPROC>(load("glUniform1i", &ok));
    f->Uniform1f = reinterpret_cast<PFNGLUNIFORM1FPROC>(load("glUniform1f", &ok));
    f->Uniform4f = reinterpret_cast<PFNGLUNIFORM4FPROC>(load("glUniform4f", &ok));
    f->GenBuffers = reinterpret_cast<PFNGLGENBUFFERSPROC>(load("glGenBuffers", &ok));
    f->DeleteBuffers = reinterpret_cast<PFNGLDELETEBUFFERSPROC>(load("glDeleteBuffers", &ok));
    f->BindBuffer = reinterpret_cast<PFNGLBINDBUFFERPROC>(load("glBindBuffer", &ok));
    f->BufferData = reinterpret_cast<PFNGLBUFFERDATAPROC>(load("glBufferData", &ok));
    f->VertexAttribPointer = reinterpret_cast<PFNGLVERTEXATTRIBPOINTERPROC>(load("glVertexAttribPointer", &ok));
    f->EnableVertexAttribArray =
        reinterpret_cast<PFNGLENABLEVERTEXATTRIBARRAYPROC>(load("glEnableVertexAttribArray", &ok));
    f->DrawArrays = reinterpret_cast<PFNGLDRAWARRAYSPROC>(load("glDrawArrays", &ok));
    f->ReadPixels = reinterpret_cast<PFNGLREADPIXELSPROC>(load("glReadPixels", &ok));
    return ok;
}

// The GLES 3 read back functions: optional (none of them fails the context).
// Not in the browser: WebGL 2 has no glMapBufferRange (Emscripten would
// emulate it with a copy that waits anyway).
static void load_async_read(GlFunctions* f)
{
#if !defined(__EMSCRIPTEN__)
    f->MapBufferRange = reinterpret_cast<GlMapBufferRangeProc>(SDL_GL_GetProcAddress("glMapBufferRange"));
    f->UnmapBuffer = reinterpret_cast<GlUnmapBufferProc>(SDL_GL_GetProcAddress("glUnmapBuffer"));
    f->FenceSync = reinterpret_cast<GlFenceSyncProc>(SDL_GL_GetProcAddress("glFenceSync"));
    f->ClientWaitSync = reinterpret_cast<GlClientWaitSyncProc>(SDL_GL_GetProcAddress("glClientWaitSync"));
    f->DeleteSync = reinterpret_cast<GlDeleteSyncProc>(SDL_GL_GetProcAddress("glDeleteSync"));
#else
    static_cast<void>(f);
#endif
}

bool gl_context_has_async_read(const GlContext* context)
{
    const GlFunctions* gl = &context->gl;
    return context->major >= 3 && gl->MapBufferRange != nullptr && gl->UnmapBuffer != nullptr &&
           gl->FenceSync != nullptr && gl->ClientWaitSync != nullptr && gl->DeleteSync != nullptr;
}

// ---------------------------------------------------------------------------
// The copy program
// ---------------------------------------------------------------------------

// GLSL ES 1.00 (also valid in GLES 3 and WebGL 2). The quad is 0..1 in both
// axes; texture row 0 (the frame's top row, as uploaded) is at t = 0, and it
// lands at the framebuffer's y = 0, so a copy keeps the uploaded orientation
// (ImGui then draws t = 0 at the top).
static const char* COPY_VERTEX_SHADER =
    "attribute vec2 a_position;\n"
    "uniform vec4 u_source_rect;\n"
    "varying vec2 v_coord;\n"
    "void main()\n"
    "{\n"
    "    v_coord = u_source_rect.xy + a_position * u_source_rect.zw;\n"
    "    gl_Position = vec4(a_position * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";

// highp where the GPU has it in fragment shaders: mediump is really 16-bit
// on some GPUs (Mali with panfrost), only about 1/2048 apart near 1.0, half a
// texel of a 1024-wide texture, too close for nearest sampling. The Tegra 4
// has no highp there (fp20 for both, enough for its textures), so mediump.
static const char* COPY_FRAGMENT_SHADER =
    "#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
    "precision highp float;\n"
    "#else\n"
    "precision mediump float;\n"
    "#endif\n"
    "uniform sampler2D u_texture;\n"
    "uniform float u_swap_red_blue;\n"
    "varying vec2 v_coord;\n"
    "void main()\n"
    "{\n"
    "    vec4 color = texture2D(u_texture, v_coord);\n"
    "    gl_FragColor = vec4(mix(color.rgb, color.bgr, u_swap_red_blue), 1.0);\n"
    "}\n";

const char* const GL_QUAD_VERTEX_SHADER =
    "attribute vec2 a_position;\n"
    "varying vec2 v_coord;\n"
    "void main()\n"
    "{\n"
    "    v_coord = a_position;\n"
    "    gl_Position = vec4(a_position * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";

static GLuint compile_shader(GlContext* context, GLenum type, const char* header, const char* text, const char* what)
{
    GlFunctions* gl = &context->gl;
    GLuint shader = gl->CreateShader(type);
    const char* sources[2] = { header, text };
    gl->ShaderSource(shader, 2, sources, nullptr);
    gl->CompileShader(shader);
    GLint compiled = GL_FALSE;
    gl->GetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled != GL_TRUE)
    {
        char log[2048] = {};
        gl->GetShaderInfoLog(shader, sizeof(log), nullptr, log);
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "GL: %s: the %s shader didn't compile:\n%s", what,
                     type == GL_VERTEX_SHADER ? "vertex" : "fragment", log);
        gl->DeleteShader(shader);
        return 0;
    }
    return shader;
}

bool gl_compile_program(GlContext* context, const char* vertex, const char* fragment_header, const char* fragment,
                        const char* what, GLuint* program)
{
    GlFunctions* gl = &context->gl;
    *program = 0;
    GLuint vertex_shader = compile_shader(context, GL_VERTEX_SHADER, "", vertex, what);
    GLuint fragment_shader = compile_shader(context, GL_FRAGMENT_SHADER, fragment_header, fragment, what);
    if (vertex_shader == 0 || fragment_shader == 0)
    {
        if (vertex_shader != 0)
        {
            gl->DeleteShader(vertex_shader);
        }
        if (fragment_shader != 0)
        {
            gl->DeleteShader(fragment_shader);
        }
        return false;
    }
    GLuint linking = gl->CreateProgram();
    gl->AttachShader(linking, vertex_shader);
    gl->AttachShader(linking, fragment_shader);
    gl->BindAttribLocation(linking, 0, "a_position");
    gl->LinkProgram(linking);
    gl->DeleteShader(vertex_shader);   // the program keeps them while it lives
    gl->DeleteShader(fragment_shader);
    GLint linked = GL_FALSE;
    gl->GetProgramiv(linking, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE)
    {
        char log[2048] = {};
        gl->GetProgramInfoLog(linking, sizeof(log), nullptr, log);
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "GL: %s: the program didn't link:\n%s", what, log);
        gl->DeleteProgram(linking);
        return false;
    }
    *program = linking;
    return true;
}

static bool create_copy_program(GlContext* context)
{
    GlFunctions* gl = &context->gl;
    GlCopyProgram* copy = &context->copy;
    if (!gl_compile_program(context, COPY_VERTEX_SHADER, "", COPY_FRAGMENT_SHADER, "the copy program", &copy->program))
    {
        return false;
    }
    copy->source_rect = gl->GetUniformLocation(copy->program, "u_source_rect");
    copy->swap_red_blue = gl->GetUniformLocation(copy->program, "u_swap_red_blue");
    copy->texture = gl->GetUniformLocation(copy->program, "u_texture");

    static const GLfloat QUAD[8] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f };
    gl->GenBuffers(1, &copy->quad);
    gl->BindBuffer(GL_ARRAY_BUFFER, copy->quad);
    gl->BufferData(GL_ARRAY_BUFFER, sizeof(QUAD), QUAD, GL_STATIC_DRAW);
    gl->BindBuffer(GL_ARRAY_BUFFER, 0);
    return true;
}

void gl_draw_state_off(GlContext* context)
{
    GlFunctions* gl = &context->gl;
    gl->Disable(GL_BLEND);
    gl->Disable(GL_SCISSOR_TEST);
    gl->Disable(GL_DEPTH_TEST);
    gl->Disable(GL_CULL_FACE);
}

void gl_draw_quad(GlContext* context)
{
    GlFunctions* gl = &context->gl;
    gl->BindBuffer(GL_ARRAY_BUFFER, context->copy.quad);
    gl->VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    gl->EnableVertexAttribArray(0);
    gl->DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    gl->BindBuffer(GL_ARRAY_BUFFER, 0);
}

void gl_copy_draw(GlContext* context, GLuint texture, const float source_rect[4], bool swap_red_blue, bool linear)
{
    GlFunctions* gl = &context->gl;
    GlCopyProgram* copy = &context->copy;
    gl_draw_state_off(context);
    gl->UseProgram(copy->program);
    gl->ActiveTexture(GL_TEXTURE0);
    gl->BindTexture(GL_TEXTURE_2D, texture);
    GLint filter = linear ? GL_LINEAR : GL_NEAREST;
    gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    gl->Uniform1i(copy->texture, 0);
    gl->Uniform4f(copy->source_rect, source_rect[0], source_rect[1], source_rect[2], source_rect[3]);
    gl->Uniform1f(copy->swap_red_blue, swap_red_blue ? 1.0f : 0.0f);

    gl_draw_quad(context);
    gl->UseProgram(0);
}

// ---------------------------------------------------------------------------
// Context
// ---------------------------------------------------------------------------

static void set_version_attributes(int32_t major)
{
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, major);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
}

void gl_context_set_attributes(bool gles2)
{
    SDL_GL_ResetAttributes();
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
    set_version_attributes(gles2 ? 2 : 3);
}

static void copy_string(char* destination, size_t size, const GLubyte* source)
{
    std::snprintf(destination, size, "%s", source != nullptr ? static_cast<const char*>(static_cast<const void*>(source)) : "?");
}

bool gl_context_create(GlContext* context, SDL_Window* window, bool gles2)
{
    *context = GlContext{};
    context->context = SDL_GL_CreateContext(window);
    if (context->context == nullptr)
    {
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "SDL_GL_CreateContext (GLES %d.0) failed: %s", gles2 ? 2 : 3,
                     SDL_GetError());
        return false;
    }
    if (!load_functions(&context->gl))
    {
        return false;
    }
    SDL_GL_GetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, &context->major);
    SDL_GL_GetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, &context->minor);
    if (context->major >= 3)
    {
        load_async_read(&context->gl);
    }
    GlFunctions* gl = &context->gl;
    copy_string(context->renderer, sizeof(context->renderer), gl->GetString(GL_RENDERER));
    copy_string(context->version, sizeof(context->version), gl->GetString(GL_VERSION));
    gl->GetIntegerv(GL_MAX_TEXTURE_SIZE, &context->max_texture_size);
    SDL_LogInfo(SDL_LOG_CATEGORY_GPU, "OpenGL ES context %d.%d: %s, %s, max texture %d", context->major,
                context->minor, context->renderer, context->version, context->max_texture_size);

    if (!create_copy_program(context))
    {
        return false;
    }
    gl_check_errors(context, "GL context setup");
    return true;
}

void gl_context_destroy(GlContext* context)
{
    if (context->context == nullptr)
    {
        return;
    }
    GlFunctions* gl = &context->gl;
    if (gl->DeleteProgram != nullptr && context->copy.program != 0)
    {
        gl->DeleteProgram(context->copy.program);
    }
    if (gl->DeleteBuffers != nullptr && context->copy.quad != 0)
    {
        gl->DeleteBuffers(1, &context->copy.quad);
    }
    SDL_GL_DestroyContext(context->context);
    *context = GlContext{};
}

const char* gl_context_imgui_glsl_version(const GlContext* context)
{
    return context->major >= 3 ? "#version 300 es" : "#version 100";
}

void gl_check_errors(GlContext* context, const char* where)
{
#if defined(NDEBUG)
    // Release builds don't ask: glGetError can stall the pipeline on some drivers.
    static_cast<void>(context);
    static_cast<void>(where);
#else
    // A few at most: GL keeps one flag per error kind.
    for (uint32_t i = 0; i < 8; i++)
    {
        GLenum error = context->gl.GetError();
        if (error == GL_NO_ERROR)
        {
            return;
        }
        SDL_LogError(SDL_LOG_CATEGORY_GPU, "GL error 0x%04X after %s", static_cast<uint32_t>(error), where);
    }
#endif
}
