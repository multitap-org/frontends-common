// The picture on screen (video_output.h): each step goes to the Vulkan
// modules (shader_chain, picture, screen_effect) or the GL ones (gl_*), by
// the API the shell runs on.

#include "video_output.h"

#include <SDL3/SDL_log.h>

#include "app_shell.h"
#include "ui_texture.h"
#include "video_texture.h"

// ---------------------------------------------------------------------------
// Stages
// ---------------------------------------------------------------------------

bool video_output_load_stage(VideoOutput* output, const ShaderLibrary* library, AppShell* shell, uint32_t stage,
                             const char* preset_path)
{
    output->stage_values[stage].clear();   // a new preset starts at its own values
    if (shell->api == GpuApi::gl)
    {
        output->on_gl = true;
        return gl_shader_chain_load(&output->gl_chain, &shell->gl, stage, preset_path);
    }
    if (preset_path[0] == '\0')
    {
        shader_chain_clear(&output->chain, library, &shell->vulkan, stage);
        return true;
    }
    if (library == nullptr)
    {
        return false;
    }
    return shader_chain_load(&output->chain, library, &shell->vulkan, stage, preset_path);
}

const std::string& video_output_stage_preset(const VideoOutput* output, uint32_t stage)
{
    return output->on_gl ? output->gl_chain.stages[stage].preset_path : output->chain.stages[stage].preset_path;
}

const std::string& video_output_stage_failed_preset(const VideoOutput* output, uint32_t stage)
{
    return output->on_gl ? output->gl_chain.stages[stage].failed_path : output->chain.stages[stage].failed_path;
}

bool video_output_stage_loaded(const VideoOutput* output, uint32_t stage)
{
    return output->on_gl ? output->gl_chain.stages[stage].pass_count > 0 : output->chain.stages[stage].chain != nullptr;
}

const std::vector<ShaderParam>* video_output_stage_params(const VideoOutput* output, uint32_t stage)
{
    const std::vector<ShaderParam>* params = &output->chain.stages[stage].params;
    return output->on_gl || params->empty() ? nullptr : params;
}

// Kept for the chains that show the same stage: the compare chain's stage 0
// and the views' (loaded later, or reloaded, they get them all again).
static void keep_stage_value(VideoOutput* output, uint32_t stage, const char* name, float value)
{
    std::vector<std::pair<std::string, float>>* values = &output->stage_values[stage];
    for (size_t i = 0; i < values->size(); i++)
    {
        if ((*values)[i].first == name)
        {
            (*values)[i].second = value;
            return;
        }
    }
    values->push_back(std::make_pair(std::string(name), value));
}

bool video_output_set_param(VideoOutput* output, const ShaderLibrary* library, AppShell* shell, uint32_t stage,
                            const char* name, float value)
{
    keep_stage_value(output, stage, name, value);
    if (output->on_gl)
    {
        static_cast<void>(library);
        const std::string& preset = output->gl_chain.stages[stage].preset_path;
        for (uint32_t i = 0; i < VIDEO_OUTPUT_MAX_VIEWS; i++)
        {
            GlShaderChain* view_chain = &output->views[i].gl_chain;
            if (view_chain->stages[stage].pass_count > 0 && view_chain->stages[stage].preset_path == preset)
            {
                gl_shader_chain_set_param(view_chain, &shell->gl, stage, name, value);
            }
        }
        return gl_shader_chain_set_param(&output->gl_chain, &shell->gl, stage, name, value);
    }
    if (((stage == 0 && output->compare_loaded == VideoCompare::defaults) ||
         (stage == 1 && output->compare_loaded == VideoCompare::preset)) &&
        output->compare_chain.stages[stage].chain != nullptr)
    {
        shader_chain_set_param(&output->compare_chain, library, stage, name, value);
    }
    // Only views holding the same preset: another one's names may not exist
    // (librashader logs those); it's reloaded with these values at its next prepare.
    const std::string& preset = output->chain.stages[stage].preset_path;
    for (uint32_t i = 0; i < VIDEO_OUTPUT_MAX_VIEWS; i++)
    {
        ShaderChain* view_chain = &output->views[i].chain;
        if (view_chain->stages[stage].chain != nullptr && view_chain->stages[stage].preset_path == preset)
        {
            shader_chain_set_param(view_chain, library, stage, name, value);
        }
    }
    return shader_chain_set_param(&output->chain, library, stage, name, value);
}

// ---------------------------------------------------------------------------
// Compare
// ---------------------------------------------------------------------------

// The compare chain holds `mode`: defaults, the stages' presets with stage 0 at its
// values; preset, stage 1's preset at its values and no stage 0.
static bool compare_chain_current(const VideoOutput* output, VideoCompare mode)
{
    if (output->compare_loaded != mode)
    {
        return false;
    }
    for (uint32_t s = 0; s < SHADER_CHAIN_STAGES; s++)
    {
        bool dropped = mode == VideoCompare::preset && s == 0;
        if (output->compare_chain.stages[s].preset_path != (dropped ? std::string() : output->chain.stages[s].preset_path))
        {
            return false;
        }
    }
    return true;
}

static bool load_compare_chain(VideoOutput* output, const ShaderLibrary* library, AppShell* shell, VideoCompare mode)
{
    uint32_t kept = mode == VideoCompare::preset ? 1u : 0u;   // the stage whose values it follows
    output->compare_loaded = VideoCompare::none;
    for (uint32_t s = 0; s < SHADER_CHAIN_STAGES; s++)
    {
        const std::string& path = mode == VideoCompare::preset && s == 0 ? std::string() : output->chain.stages[s].preset_path;
        if (path.empty())
        {
            shader_chain_clear(&output->compare_chain, library, &shell->vulkan, s);
        }
        else if (!shader_chain_load(&output->compare_chain, library, &shell->vulkan, s, path.c_str()))
        {
            shader_chain_destroy(&output->compare_chain, library, &shell->vulkan);
            return false;
        }
    }
    const std::vector<std::pair<std::string, float>>* values = &output->stage_values[kept];
    for (size_t i = 0; i < values->size(); i++)
    {
        shader_chain_set_param(&output->compare_chain, library, kept, (*values)[i].first.c_str(), (*values)[i].second);
    }
    output->compare_loaded = mode;
    return true;
}

void video_output_set_compare(VideoOutput* output, const ShaderLibrary* library, AppShell* shell, VideoCompare compare,
                              bool keep)
{
    bool loaded = output->compare_chain.stages[0].chain != nullptr || output->compare_chain.stages[1].chain != nullptr;
    if (compare == VideoCompare::defaults || compare == VideoCompare::preset)
    {
        bool can = shell->api != GpuApi::gl && library != nullptr && output->chain.stages[1].chain != nullptr;
        if (can && (!loaded || !compare_chain_current(output, compare)))
        {
            SDL_Log(compare == VideoCompare::defaults ? "Compare: the preset at its own values, a second chain"
                                                      : "Compare: the preset without pass 0, a second chain");
            can = load_compare_chain(output, library, shell, compare);
        }
        // Without a preset (or on GL) the picture without settings is the plain frame.
        output->compare = can ? compare : compare == VideoCompare::preset ? VideoCompare::plain : VideoCompare::none;
        if (can || !loaded || shell->api == GpuApi::gl)
        {
            return;
        }
    }
    else
    {
        output->compare = compare;
    }
    if (loaded && (!keep || !compare_chain_current(output, output->compare_loaded)) && shell->api != GpuApi::gl)
    {
        shader_chain_destroy(&output->compare_chain, library, &shell->vulkan);
        output->compare_loaded = VideoCompare::none;
    }
}

bool video_output_compare_image(const VideoOutput* output, const VideoTexture* source, float origin_x, float origin_y,
                                ShownImage* image)
{
    if (!output->compare_ready || output->effect_on)
    {
        return false;
    }
    if (output->compare == VideoCompare::defaults || output->compare == VideoCompare::preset)
    {
        if (!shader_chain_shown_image(&output->compare_chain, origin_x, origin_y, image))
        {
            return false;
        }
    }
    else if (output->on_gl)
    {
        shown_image_part(ui_texture_from_gl(source->gl.shown), &output->compare_viewport, source->gl.capacity_width,
                         source->gl.capacity_height, origin_x, origin_y, image);
    }
    else
    {
        shown_image_part(source->ui_texture, &output->compare_viewport, source->vulkan.capacity_width,
                         source->vulkan.capacity_height, origin_x, origin_y, image);
    }
    shown_image_left_half(image);
    return true;
}

// ---------------------------------------------------------------------------
// Effect and captures
// ---------------------------------------------------------------------------

void video_output_set_effect(VideoOutput* output, const ScreenEffectParams* params)
{
    output->effect = *params;
}

void video_output_set_vhs(VideoOutput* output, const VhsParams* params)
{
    output->vhs.params = *params;
}

bool video_output_request_capture(VideoOutput* output)
{
    bool accepted = output->on_gl ? gl_screen_effect_request_capture(&output->gl_effect)
                                  : screen_effect_request_capture(&output->effect_pass);
    if (accepted)
    {
        output->capture_wanted = true;
    }
    return accepted;
}

bool video_output_capture_lost(VideoOutput* output)
{
    if (!output->capture_wanted)
    {
        return false;
    }
    // A request accepted and neither waiting, recorded nor ready any more: the
    // pass dropped it (every drop sets the state back to none).
    ScreenEffectCaptureState state = output->on_gl ? output->gl_effect.capture_state : output->effect_pass.capture_state;
    if (state != ScreenEffectCaptureState::none)
    {
        return false;
    }
    output->capture_wanted = false;
    return true;
}

bool video_output_take_capture(VideoOutput* output, VideoCapture* capture)
{
    bool taken = output->on_gl ? gl_screen_effect_capture_take(&output->gl_effect, capture)
                               : screen_effect_capture_take(&output->effect_pass, capture);
    if (taken)
    {
        output->capture_wanted = false;
    }
    return taken;
}

// ---------------------------------------------------------------------------
// Per frame
// ---------------------------------------------------------------------------

// The VHS pass this frame, when its knobs aren't at rest and it can run: a
// target of the shown part's own size.
static void prepare_vhs(VideoVhs* vhs, AppShell* shell, const VideoTexture* source, const ViewportResult* viewport,
                        bool wanted)
{
    vhs->on = false;
    vhs->pass.ready = false;
    vhs->gl_pass.ready = false;
    if (!wanted || vhs_params_at_rest(&vhs->params) || !source->has_content)
    {
        return;
    }
    ViewportResult target = *viewport;
    target.width = viewport->source_width;
    target.height = viewport->source_height;
    vhs->pass.shader = ScreenEffectShader::vhs;
    vhs->gl_pass.shader = ScreenEffectShader::vhs;
    vhs->on = shell->api == GpuApi::gl ? gl_screen_effect_prepare(&vhs->gl_pass, &shell->gl, &target)
                                       : screen_effect_prepare(&vhs->pass, &shell->vulkan, &target);
    if (!vhs->on)
    {
        return;
    }
    // The target as a core's texture, whole: what a picture without stages is drawn from.
    vhs->source_x = viewport->source_x;
    vhs->source_y = viewport->source_y;
    vhs->viewport = *viewport;
    vhs->viewport.source_x = 0;
    vhs->viewport.source_y = 0;
    VideoTexture* drawn = &vhs->drawn;
    drawn->capacity_width = target.width;
    drawn->capacity_height = target.height;
    drawn->content_width = target.width;
    drawn->content_height = target.height;
    drawn->has_content = true;
    drawn->vulkan.image = vhs->pass.image;
    drawn->vulkan.view = vhs->pass.view;
    drawn->vulkan.layout = vhs->pass.layout;
    drawn->vulkan.capacity_width = target.width;
    drawn->vulkan.capacity_height = target.height;
    drawn->vulkan.content_width = target.width;
    drawn->vulkan.content_height = target.height;
    drawn->vulkan.has_content = true;
    drawn->gl.shown = vhs->gl_pass.texture;
    drawn->gl.capacity_width = target.width;
    drawn->gl.capacity_height = target.height;
    drawn->ui_texture = shell->api == GpuApi::gl ? ui_texture_from_gl(vhs->gl_pass.texture) : vhs->pass.texture_id;
}

// The VHS pass of a picture without stages, from the core's texture.
static void record_plain_vhs(VideoVhs* vhs, AppShell* shell, const VideoTexture* source)
{
    ViewportResult viewport = vhs->viewport;
    viewport.source_x = vhs->source_x;
    viewport.source_y = vhs->source_y;
    if (shell->api == GpuApi::gl)
    {
        GlScreenEffectSource gl_source = {};
        gl_source.texture = source->gl.shown;
        shown_image_source_rect(&viewport, source->gl.capacity_width, source->gl.capacity_height, gl_source.rect);
        gl_screen_effect_record_vhs(&vhs->gl_pass, &shell->gl, &gl_source, &vhs->params);
        return;
    }
    ScreenEffectSource vk_source = {};
    vk_source.view = source->vulkan.view;
    shown_image_source_rect(&viewport, source->vulkan.capacity_width, source->vulkan.capacity_height, vk_source.rect);
    screen_effect_record_vhs(&vhs->pass, &shell->vulkan, renderer_command_buffer(&shell->renderer),
                             renderer_frame_index(&shell->renderer), &vk_source, &vhs->params);
    vhs->drawn.vulkan.layout = vhs->pass.layout;
}

static void destroy_vhs(VideoVhs* vhs, AppShell* shell)
{
    if (shell->api == GpuApi::gl)
    {
        gl_screen_effect_destroy(&vhs->gl_pass, &shell->gl);
    }
    else
    {
        screen_effect_destroy(&vhs->pass, &shell->vulkan);
    }
    *vhs = VideoVhs{};
}

static bool prepare_picture(VideoOutput* output, AppShell* shell, const VideoTexture* source,
                            const ViewportResult* viewport)
{
    // A capture shows the picture itself.
    ScreenEffectCaptureState capture_state =
        shell->api == GpuApi::gl ? output->gl_effect.capture_state : output->effect_pass.capture_state;
    prepare_vhs(&output->vhs, shell, source, viewport, capture_state != ScreenEffectCaptureState::requested);
    if (shell->api == GpuApi::gl)
    {
        output->on_gl = true;
        output->shaded = gl_shader_chain_prepare(&output->gl_chain, &shell->gl, &source->gl, source->has_content,
                                                 viewport);
        if (output->shaded)
        {
            output->gl_picture.ready = false;   // the chain draws it
            return true;
        }
        if (output->vhs.on)
        {
            return gl_picture_prepare(&output->gl_picture, &shell->gl, &output->vhs.drawn.gl, true, &output->vhs.viewport);
        }
        return gl_picture_prepare(&output->gl_picture, &shell->gl, &source->gl, source->has_content, viewport);
    }
    output->shaded = shader_chain_prepare(&output->chain, &shell->vulkan, &source->vulkan, viewport);
    if (output->shaded)
    {
        output->picture.ready = false;   // the chain draws it; the picture records nothing
        return true;
    }
    if (output->vhs.on)
    {
        return picture_prepare(&output->picture, &shell->vulkan, &output->vhs.drawn.vulkan, &output->vhs.viewport);
    }
    return picture_prepare(&output->picture, &shell->vulkan, &source->vulkan, viewport);
}

// After the picture's own decision: the screen effect pass this frame when
// there's an effect or a capture to take (and the pass can run).
static void prepare_effect(VideoOutput* output, AppShell* shell, const ViewportResult* viewport)
{
    output->effect_on = false;
    ScreenEffectCaptureState capture_state =
        output->on_gl ? output->gl_effect.capture_state : output->effect_pass.capture_state;
    bool capture = capture_state == ScreenEffectCaptureState::requested;
    if (screen_effect_params_at_rest(&output->effect) && !capture)
    {
        output->effect_pass.ready = false;
        output->gl_effect.ready = false;
        return;
    }
    if (output->on_gl)
    {
        output->effect_on = gl_screen_effect_prepare(&output->gl_effect, &shell->gl, viewport);
    }
    else
    {
        output->effect_on = screen_effect_prepare(&output->effect_pass, &shell->vulkan, viewport);
    }
    if (!output->effect_on && capture)
    {
        // The pass can't run (no pipeline, picture bigger than the GPU's images...): the request would wait
        // for ever, and the caller with it. Drop it; video_output_capture_lost tells the caller.
        SDL_LogWarn(SDL_LOG_CATEGORY_GPU, "Screenshot: the screen effect pass can't run; the GPU capture is dropped");
        output->gl_effect.capture_state = ScreenEffectCaptureState::none;
        output->effect_pass.capture_state = ScreenEffectCaptureState::none;
    }
}

bool video_output_prepare(VideoOutput* output, AppShell* shell, const VideoTexture* source,
                          const ViewportResult* viewport)
{
    if (!prepare_picture(output, shell, source, viewport))
    {
        output->effect_on = false;
        output->effect_pass.ready = false;
        output->gl_effect.ready = false;
        return false;
    }
    prepare_effect(output, shell, output->vhs.on && !output->shaded ? &output->vhs.viewport : viewport);
    output->compare_viewport = *viewport;
    output->compare_ready = output->compare == VideoCompare::plain;
    if ((output->compare == VideoCompare::defaults || output->compare == VideoCompare::preset) && !output->on_gl)
    {
        output->compare_ready = shader_chain_prepare(&output->compare_chain, &shell->vulkan, &source->vulkan, viewport);
    }
    else
    {
        output->compare_chain.ready = false;   // records nothing
    }
    return true;
}

void video_output_skip(VideoOutput* output)
{
    output->shaded = false;
    output->effect_on = false;
    output->effect_pass.ready = false;
    output->gl_effect.ready = false;
    output->chain.ready = false;
    output->picture.ready = false;
    output->gl_picture.ready = false;
    output->gl_chain.ready = false;
    output->vhs.on = false;
    output->compare_chain.ready = false;
    output->compare_ready = false;
    for (uint32_t i = 0; i < VIDEO_OUTPUT_MAX_VIEWS; i++)
    {
        VideoOutputView* view = &output->views[i];
        view->ready = false;
        view->plain = false;
        view->chain.ready = false;
        view->gl_chain.ready = false;
        view->picture.ready = false;
        view->gl_picture.ready = false;
        view->vhs.on = false;
        view->source = nullptr;
    }
}

bool video_output_shown_image(const VideoOutput* output, const VideoTexture* source, float origin_x, float origin_y,
                              ShownImage* image)
{
    source = output->vhs.on ? &output->vhs.drawn : source;   // (a chain draws its own output)
    if (output->on_gl)
    {
        if (output->effect_on)
        {
            return gl_screen_effect_shown_image(&output->gl_effect, origin_x, origin_y, image);
        }
        if (output->shaded)
        {
            return gl_shader_chain_shown_image(&output->gl_chain, origin_x, origin_y, image);
        }
        return gl_picture_shown_image(&output->gl_picture, &source->gl, origin_x, origin_y, image);
    }
    if (output->effect_on)
    {
        return screen_effect_shown_image(&output->effect_pass, origin_x, origin_y, image);
    }
    if (output->shaded)
    {
        return shader_chain_shown_image(&output->chain, origin_x, origin_y, image);
    }
    return picture_shown_image(&output->picture, &source->vulkan, source->ui_texture, origin_x, origin_y, image);
}

// What a plain view is drawn from: the core's texture, or its VHS pass's target.
static const VideoTexture* view_drawn(const VideoOutputView* view)
{
    return view->vhs.on ? &view->vhs.drawn : view->source;
}

// A view's effect, after its chain or picture: from what that drew, sampled
// the same way (as the picture's own effect below).
static void record_gl_view_effect(VideoOutputView* view, AppShell* shell)
{
    gl_screen_effect_collect(&view->gl_effect, &shell->gl);
    if (!view->ready || !view->effect_on || view->source == nullptr)
    {
        return;
    }
    GlScreenEffectSource gl_source = {};
    if (!view->plain)
    {
        gl_source.texture = gl_shader_chain_output_texture(&view->gl_chain);
    }
    else if (view->gl_picture.use_copy && view->gl_picture.texture != 0)
    {
        gl_source.texture = view->gl_picture.texture;
        gl_source.linear = true;
    }
    else
    {
        const ViewportResult* viewport = &view->gl_effect.viewport;
        const VideoTexture* drawn = view_drawn(view);
        gl_source.texture = drawn->gl.shown;
        gl_source.linear = viewport->filter != ViewportFilter::nearest;
        shown_image_source_rect(viewport, drawn->gl.capacity_width, drawn->gl.capacity_height,
                                gl_source.rect);
    }
    gl_screen_effect_record(&view->gl_effect, &shell->gl, &gl_source, &view->effect_shown);
}

static void record_view_effect(VideoOutputView* view, AppShell* shell, VkCommandBuffer command_buffer)
{
    screen_effect_collect(&view->effect_pass, &shell->vulkan);
    if (!view->ready || !view->effect_on || view->source == nullptr)
    {
        return;
    }
    ScreenEffectSource effect_source = {};
    if (!view->plain && view->chain.output.view != VK_NULL_HANDLE)
    {
        effect_source.view = view->chain.output.view;
    }
    else if (view->plain && view->picture.use_copy && view->picture.view != VK_NULL_HANDLE)
    {
        effect_source.view = view->picture.view;
        effect_source.linear = true;
    }
    else
    {
        const ViewportResult* viewport = &view->effect_pass.viewport;
        const VideoTexture* drawn = view_drawn(view);
        effect_source.view = drawn->vulkan.view;
        effect_source.linear = viewport->filter != ViewportFilter::nearest;
        shown_image_source_rect(viewport, drawn->vulkan.capacity_width, drawn->vulkan.capacity_height,
                                effect_source.rect);
    }
    screen_effect_record(&view->effect_pass, &shell->vulkan, command_buffer, renderer_frame_index(&shell->renderer),
                         &effect_source, &view->effect_shown);
}

static void record_view_plain_vhs(VideoOutputView* view, AppShell* shell)
{
    if (view->vhs.on)
    {
        record_plain_vhs(&view->vhs, shell, view->source);
    }
}

void video_output_record(VideoOutput* output, const ShaderLibrary* library, AppShell* shell, VideoTexture* source)
{
    VideoTexture* core = source;   // (`source`: what a picture without stages is drawn from)
    if (output->vhs.on && !output->shaded)
    {
        record_plain_vhs(&output->vhs, shell, core);
        source = &output->vhs.drawn;
    }
    if (shell->api == GpuApi::gl)
    {
        // Each does nothing unless its prepare said this frame is its.
        GlShaderChainVhs gl_vhs = {&output->vhs.gl_pass, &output->vhs.params};
        gl_shader_chain_record(&output->gl_chain, &shell->gl, &core->gl, output->vhs.on ? &gl_vhs : nullptr);
        gl_picture_record(&output->gl_picture, &shell->gl, &source->gl);
        for (uint32_t i = 0; i < VIDEO_OUTPUT_MAX_VIEWS; i++)
        {
            VideoOutputView* view = &output->views[i];
            if (view->ready && view->source != nullptr && view->plain)
            {
                record_view_plain_vhs(view, shell);
                gl_picture_record(&view->gl_picture, &shell->gl, &view_drawn(view)->gl);
            }
            else if (view->ready && view->source != nullptr)
            {
                GlShaderChainVhs view_vhs = {&view->vhs.gl_pass, &view->vhs.params};
                gl_shader_chain_record(&view->gl_chain, &shell->gl, &view->source->gl, view->vhs.on ? &view_vhs : nullptr);
            }
            record_gl_view_effect(view, shell);
        }
        gl_screen_effect_collect(&output->gl_effect, &shell->gl);
        if (!output->effect_on)
        {
            return;
        }
        // What the picture would have drawn, sampled the same way.
        GlScreenEffectSource gl_source = {};
        if (output->shaded)
        {
            gl_source.texture = gl_shader_chain_output_texture(&output->gl_chain);   // the picture's size
        }
        else if (output->gl_picture.use_copy && output->gl_picture.texture != 0)
        {
            gl_source.texture = output->gl_picture.texture;
            gl_source.linear = true;
        }
        else
        {
            const ViewportResult* viewport = &output->gl_effect.viewport;
            gl_source.texture = source->gl.shown;
            gl_source.linear = viewport->filter != ViewportFilter::nearest;
            shown_image_source_rect(viewport, source->gl.capacity_width, source->gl.capacity_height, gl_source.rect);
        }
        gl_screen_effect_record(&output->gl_effect, &shell->gl, &gl_source, &output->effect);
        return;
    }
    // Each records nothing unless its prepare said this frame is its.
    VkCommandBuffer command_buffer = renderer_command_buffer(&shell->renderer);
    picture_record(&output->picture, command_buffer, &source->vulkan);
    ShaderChainVhs vhs = {&output->vhs.pass, &shell->vulkan, &output->vhs.params, renderer_frame_index(&shell->renderer)};
    shader_chain_record(&output->chain, library, command_buffer, &core->vulkan, output->vhs.on ? &vhs : nullptr);
    shader_chain_record(&output->compare_chain, library, command_buffer, &core->vulkan, nullptr);   // (when compared)
    // The views', one after another. Two views of one texture (a DS's
    // screens) each blit their part: each chain's (and each picture's)
    // barriers take the texture from sampled to transfer source and back, so
    // they chain in order.
    for (uint32_t i = 0; i < VIDEO_OUTPUT_MAX_VIEWS; i++)
    {
        VideoOutputView* view = &output->views[i];
        if (view->ready && view->source != nullptr && view->plain)
        {
            record_view_plain_vhs(view, shell);
            picture_record(&view->picture, command_buffer, view->vhs.on ? &view->vhs.drawn.vulkan : &view->source->vulkan);
        }
        else if (view->ready && view->source != nullptr)
        {
            ShaderChainVhs view_vhs = {&view->vhs.pass, &shell->vulkan, &view->vhs.params,
                                       renderer_frame_index(&shell->renderer)};
            shader_chain_record(&view->chain, library, command_buffer, &view->source->vulkan,
                                view->vhs.on ? &view_vhs : nullptr);
        }
        record_view_effect(view, shell, command_buffer);
    }
    screen_effect_collect(&output->effect_pass, &shell->vulkan);
    if (!output->effect_on)
    {
        return;
    }
    // What the picture would have drawn, sampled the same way. Each one's
    // last barrier left it readable by fragment shaders.
    ScreenEffectSource effect_source = {};
    if (output->shaded && output->chain.output.view != VK_NULL_HANDLE)
    {
        effect_source.view = output->chain.output.view;   // already the picture's size
    }
    else if (!output->shaded && output->picture.use_copy && output->picture.view != VK_NULL_HANDLE)
    {
        effect_source.view = output->picture.view;
        effect_source.linear = true;
    }
    else
    {
        // The shown part of the core's (bigger) texture.
        const ViewportResult* viewport = &output->effect_pass.viewport;
        effect_source.view = source->vulkan.view;
        effect_source.linear = viewport->filter != ViewportFilter::nearest;
        shown_image_source_rect(viewport, source->vulkan.capacity_width, source->vulkan.capacity_height,
                                effect_source.rect);
    }
    screen_effect_record(&output->effect_pass, &shell->vulkan, command_buffer, renderer_frame_index(&shell->renderer),
                         &effect_source, &output->effect);
}

bool video_output_stage0_result(const VideoOutput* output, uint64_t* ui_texture, uint32_t* width, uint32_t* height)
{
    if (output->on_gl)
    {
        return gl_shader_chain_stage0_result(&output->gl_chain, ui_texture, width, height);
    }
    // Only once the chain has written it: a new image is still UNDEFINED
    // while the UI is built.
    const ShaderChain* chain = &output->chain;
    if (!chain->ready || chain->stages[0].chain == nullptr || chain->middle.texture_id == 0 ||
        chain->middle.layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
    {
        return false;
    }
    *ui_texture = chain->middle.texture_id;
    *width = chain->middle.width;
    *height = chain->middle.height;
    return true;
}

// ---------------------------------------------------------------------------
// Views
// ---------------------------------------------------------------------------

// A view's chain gets what the stages hold: the same presets (loaded when
// they differ), then the parameters set since. False when a stage can't be
// matched (its preset failed here: not retried every frame).
static bool view_stages_current(VideoOutput* output, const ShaderLibrary* library, AppShell* shell,
                                VideoOutputView* view)
{
    for (uint32_t s = 0; s < SHADER_CHAIN_STAGES; s++)
    {
        const std::vector<std::pair<std::string, float>>* values = &output->stage_values[s];
        if (shell->api == GpuApi::gl)
        {
            const std::string& wanted = output->gl_chain.stages[s].preset_path;
            GlShaderStage* stage = &view->gl_chain.stages[s];
            if (stage->preset_path == wanted)
            {
                continue;
            }
            if (!wanted.empty() && stage->failed_path == wanted)
            {
                return false;
            }
            if (!gl_shader_chain_load(&view->gl_chain, &shell->gl, s, wanted.c_str()))
            {
                return false;
            }
            for (size_t i = 0; i < values->size(); i++)
            {
                gl_shader_chain_set_param(&view->gl_chain, &shell->gl, s, (*values)[i].first.c_str(), (*values)[i].second);
            }
            continue;
        }
        const std::string& wanted = output->chain.stages[s].preset_path;
        ShaderStage* stage = &view->chain.stages[s];
        if (stage->preset_path == wanted)
        {
            continue;
        }
        if (wanted.empty())
        {
            shader_chain_clear(&view->chain, library, &shell->vulkan, s);
            continue;
        }
        if (library == nullptr || stage->failed_path == wanted)
        {
            return false;
        }
        if (!shader_chain_load(&view->chain, library, &shell->vulkan, s, wanted.c_str()))
        {
            return false;
        }
        for (size_t i = 0; i < values->size(); i++)
        {
            shader_chain_set_param(&view->chain, library, s, (*values)[i].first.c_str(), (*values)[i].second);
        }
    }
    return true;
}

void video_output_set_view_effect(VideoOutput* output, uint32_t index, const ScreenEffectParams* params)
{
    if (index < VIDEO_OUTPUT_MAX_VIEWS)
    {
        output->views[index].effect = *params;
    }
}

void video_output_set_view_vhs(VideoOutput* output, uint32_t index, const VhsParams* params)
{
    if (index < VIDEO_OUTPUT_MAX_VIEWS)
    {
        output->views[index].vhs_next = *params;
    }
}

// The view's VHS pass this frame, from the knobs set since its last prepare.
static void prepare_view_vhs(VideoOutputView* view, AppShell* shell, const VideoTexture* source,
                             const ViewportResult* viewport)
{
    view->vhs.params = view->vhs_next;
    view->vhs_next = VhsParams{};
    prepare_vhs(&view->vhs, shell, source, viewport, true);
}

// After the view's own prepare: its effect pass this frame when its knobs
// (set since the last prepare) aren't at rest and the pass can run.
static void prepare_view_effect(VideoOutputView* view, AppShell* shell, const ViewportResult* viewport)
{
    view->effect_shown = view->effect;
    view->effect = ScreenEffectParams{};
    view->effect_on = false;
    view->effect_pass.ready = false;
    view->gl_effect.ready = false;
    if (!view->ready || screen_effect_params_at_rest(&view->effect_shown))
    {
        return;
    }
    if (shell->api == GpuApi::gl)
    {
        view->effect_on = gl_screen_effect_prepare(&view->gl_effect, &shell->gl, viewport);
    }
    else
    {
        view->effect_on = screen_effect_prepare(&view->effect_pass, &shell->vulkan, viewport);
    }
}

bool video_output_prepare_view(VideoOutput* output, const ShaderLibrary* library, AppShell* shell, uint32_t index,
                               VideoTexture* source, const ViewportResult* viewport)
{
    if (index >= VIDEO_OUTPUT_MAX_VIEWS || source == nullptr)
    {
        return false;
    }
    VideoOutputView* view = &output->views[index];
    view->ready = false;
    view->plain = false;
    view->source = source;
    view->used = true;
    view->picture.ready = false;
    view->gl_picture.ready = false;
    view->effect_on = false;
    view->vhs.on = false;
    if (!view_stages_current(output, library, shell, view))
    {
        return false;   // (its knobs wait for the plain picture's prepare)
    }
    if (shell->api == GpuApi::gl)
    {
        output->on_gl = true;
        view->ready = gl_shader_chain_prepare(&view->gl_chain, &shell->gl, &source->gl, source->has_content, viewport);
    }
    else
    {
        view->ready = shader_chain_prepare(&view->chain, &shell->vulkan, &source->vulkan, viewport);
    }
    if (view->ready)
    {
        prepare_view_vhs(view, shell, source, viewport);
    }
    prepare_view_effect(view, shell, viewport);
    return view->ready;
}

bool video_output_prepare_view_plain(VideoOutput* output, AppShell* shell, uint32_t index, VideoTexture* source,
                                     const ViewportResult* viewport)
{
    if (index >= VIDEO_OUTPUT_MAX_VIEWS || source == nullptr)
    {
        return false;
    }
    VideoOutputView* view = &output->views[index];
    view->ready = false;
    view->plain = true;
    view->source = source;
    view->used = true;
    view->chain.ready = false;   // records nothing this frame
    view->gl_chain.ready = false;
    prepare_view_vhs(view, shell, source, viewport);
    const VideoTexture* drawn = source;
    if (view->vhs.on)
    {
        drawn = &view->vhs.drawn;
        viewport = &view->vhs.viewport;
    }
    if (shell->api == GpuApi::gl)
    {
        output->on_gl = true;
        view->ready = gl_picture_prepare(&view->gl_picture, &shell->gl, &drawn->gl, drawn->has_content, viewport);
    }
    else
    {
        view->ready = picture_prepare(&view->picture, &shell->vulkan, &drawn->vulkan, viewport);
    }
    prepare_view_effect(view, shell, viewport);
    return view->ready;
}

void video_output_free_view_chain(VideoOutput* output, const ShaderLibrary* library, AppShell* shell, uint32_t index)
{
    if (index >= VIDEO_OUTPUT_MAX_VIEWS)
    {
        return;
    }
    VideoOutputView* view = &output->views[index];
    if (shell->api == GpuApi::gl)
    {
        gl_shader_chain_destroy(&view->gl_chain, &shell->gl);
    }
    else
    {
        shader_chain_destroy(&view->chain, library, &shell->vulkan);
    }
}

bool video_output_view_image(const VideoOutput* output, uint32_t index, ShownImage* image)
{
    if (index >= VIDEO_OUTPUT_MAX_VIEWS || !output->views[index].ready)
    {
        return false;
    }
    const VideoOutputView* view = &output->views[index];
    if (view->effect_on)
    {
        if (output->on_gl)
        {
            return gl_screen_effect_shown_image(&view->gl_effect, 0.0f, 0.0f, image);
        }
        return screen_effect_shown_image(&view->effect_pass, 0.0f, 0.0f, image);
    }
    if (view->plain && view->source != nullptr)
    {
        if (output->on_gl)
        {
            return gl_picture_shown_image(&view->gl_picture, &view_drawn(view)->gl, 0.0f, 0.0f, image);
        }
        return picture_shown_image(&view->picture, &view_drawn(view)->vulkan, view_drawn(view)->ui_texture, 0.0f, 0.0f, image);
    }
    if (output->on_gl)
    {
        return gl_shader_chain_shown_image(&view->gl_chain, 0.0f, 0.0f, image);
    }
    return shader_chain_shown_image(&view->chain, 0.0f, 0.0f, image);
}

void video_output_free_views(VideoOutput* output, const ShaderLibrary* library, AppShell* shell, uint32_t from)
{
    for (uint32_t i = from; i < VIDEO_OUTPUT_MAX_VIEWS; i++)
    {
        VideoOutputView* view = &output->views[i];
        if (!view->used)
        {
            continue;
        }
        if (shell->api == GpuApi::gl)
        {
            gl_shader_chain_destroy(&view->gl_chain, &shell->gl);
            gl_picture_destroy(&view->gl_picture, &shell->gl);
            gl_screen_effect_destroy(&view->gl_effect, &shell->gl);
        }
        else
        {
            shader_chain_destroy(&view->chain, library, &shell->vulkan);
            picture_destroy(&view->picture, &shell->vulkan);
            screen_effect_destroy(&view->effect_pass, &shell->vulkan);
        }
        destroy_vhs(&view->vhs, shell);
        *view = VideoOutputView{};
    }
}

// ---------------------------------------------------------------------------
// Destroy
// ---------------------------------------------------------------------------

void video_output_destroy(VideoOutput* output, const ShaderLibrary* library, AppShell* shell)
{
    video_output_free_views(output, library, shell, 0);
    destroy_vhs(&output->vhs, shell);
    if (shell->api == GpuApi::gl)
    {
        gl_screen_effect_destroy(&output->gl_effect, &shell->gl);
        gl_picture_destroy(&output->gl_picture, &shell->gl);
        gl_shader_chain_destroy(&output->gl_chain, &shell->gl);
        output->chain = ShaderChain{};   // never had a chain or images on GL
        output->effect_pass = ScreenEffect{};
        output->shaded = false;
        return;
    }
    screen_effect_destroy(&output->effect_pass, &shell->vulkan);
    picture_destroy(&output->picture, &shell->vulkan);
    shader_chain_destroy(&output->compare_chain, library, &shell->vulkan);
    output->compare_loaded = VideoCompare::none;
    shader_chain_destroy(&output->chain, library, &shell->vulkan);
    output->shaded = false;
}
