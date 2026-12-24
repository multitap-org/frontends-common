#pragma once

// A VideoTexture on screen: where viewport.h says, through two shader stages
// when there are any (stage 0 = the frontend's pass 0 at the picture's own
// resolution, stage 1 = the chosen preset), else plain with the viewport's
// filter. Handed to the GUI as a ShownImage (shown_image.h), so it can sit
// behind the UI or inside a window; nothing here knows the GUI.
// Frontends use this instead of the API's own modules, so they don't depend on
// which API the shell runs on. Vulkan: vk_shader_chain.h (librashader, .slangp)
// and, without a chain, vk_picture.h underneath. OpenGL ES: gl_shader_chain.h
// (our own .glpreset) and gl_picture.h. Which presets a stage takes depends
// on the API: the frontend picks the files.
//
// Each frame, in this order:
//   video_output_prepare()   while building the UI (may recreate images,
//                            which waits for the GPU; only when sizes change).
//                            Frames that show nothing call video_output_skip().
//   video_output_shown_image()  what the GUI draws (a texture over a rectangle)
//   video_output_record()    after app_shell_acquire() and the texture's
//                            upload, before app_shell_present()
//
// Stages are loaded and changed between frames.
//
// Screen effects (screen_effect_params.h): the frontend sets this frame's
// knobs with video_output_set_effect() before video_output_prepare(); when
// they aren't at rest the picture goes through the screen effect pass
// (vk_screen_effect.h / gl_screen_effect.h) after the stages, before the UI.
// The same pass makes GPU screenshots: video_output_request_capture(), then
// video_output_take_capture() a few frames later.
//
// The VHS look (vhs_params.h: a lost signal, a rewinding tape) is another
// pass, between the stages: at the game's own resolution, so it costs little
// and the shader preset draws it as a TV would (Andrés, 2026-12-18).
// video_output_set_vhs(), as the effect's knobs.
//
// Views (several pictures on screen: a DS's screens, the link cable's
// consoles): instead of video_output_prepare(), each view shown this frame
// gets video_output_prepare_view() and video_output_view_image(); its own
// chain holds the stages' presets and parameters, with its own images and
// frame history, at that view's size. video_output_free_views() frees the
// views' chains that went. No compare on views. A view
// drawn without the stages (one smaller than the main one, or where its chain
// can't run) gets video_output_prepare_view_plain(): the plain picture with
// the viewport's filter (vk_picture.h / gl_picture.h, sharp bilinear
// included), its own copy; video_output_free_view_chain() frees the chain of
// a view that stops needing it.

#include <cstdint>
#include <string>
#include <vector>

#include "gl_picture.h"
#include "gl_screen_effect.h"
#include "gl_shader_chain.h"
#include "vk_picture.h"
#include "vk_screen_effect.h"
#include "screen_effect_params.h"
#include "vk_shader_chain.h"
#include "shown_image.h"
#include "vhs_params.h"
#include "video_texture.h"
#include "viewport.h"

struct AppShell;

constexpr uint32_t VIDEO_OUTPUT_MAX_VIEWS = 16;

// The VHS look on one picture (vhs_params.h): its pass at the game's own
// resolution, between the stages; without stages the picture is drawn from
// its target instead of the core's texture.
struct VideoVhs
{
    VhsParams      params   = {};      // this frame's knobs
    bool           on       = false;   // this frame goes through the pass (set by the prepare)
    ScreenEffect   pass     = {};
    GlScreenEffect gl_pass  = {};
    VideoTexture   drawn    = {};      // the pass's target, as a core's texture (owns nothing)
    ViewportResult viewport = {};      // the picture's, all of `drawn`
    uint32_t       source_x = 0;       // the shown part's corner in the core's texture
    uint32_t       source_y = 0;
};

// One view's chain (video_output_prepare_view): the same presets and
// parameters as the stages, its own images and history. Or, drawn plain
// (video_output_prepare_view_plain), its own picture with the filter's copy.
struct VideoOutputView
{
    ShaderChain   chain      = {};
    GlShaderChain gl_chain   = {};
    Picture       picture    = {};
    GlPicture     gl_picture = {};
    VideoTexture* source     = nullptr;   // this frame's picture (set by the prepare)
    bool          ready      = false;     // records this frame
    bool          plain      = false;     // this frame through `picture`, not the chain
    bool          used       = false;     // has had a chain or a picture since it was last freed
    // Its screen effect (video_output_set_view_effect): `effect` waits for the
    // next prepare, which moves it to `effect_shown` and puts it back at rest.
    ScreenEffectParams effect       = {};
    ScreenEffectParams effect_shown = {};
    bool               effect_on    = false;   // this frame goes through the view's effect pass
    ScreenEffect       effect_pass  = {};
    GlScreenEffect     gl_effect    = {};
    VhsParams          vhs_next     = {};      // as `effect`: waits for the next prepare
    VideoVhs           vhs          = {};
};

// The picture before the changes, for its left half (piccolo: ALTERNATE held in
// IMAGE SETTINGS or PARAMETERS; Andrés, 2026-12-04).
enum class VideoCompare
{
    none,
    plain,      // the core's frame as it is: no stages (IMAGE SETTINGS)
    defaults,   // the same stages, the preset (stage 1) at its own parameter values (PARAMETERS)
    preset,     // the preset (stage 1) as it is, without pass 0 (IMAGE SETTINGS: the picture without
                // its settings, the shader still on); `plain` when there's no preset or on GL
};

// A stage's parameter as it was set (video_output_set_param).
struct StageValue
{
    std::string name;
    float       value = 0.0f;
};

struct VideoOutput
{
    bool shaded = false;   // this frame goes through the stages (set by video_output_prepare)
    bool effect_on = false;   // this frame goes through the screen effect pass (set by video_output_prepare)
    ScreenEffectParams effect = {};   // this frame's knobs (video_output_set_effect)

    // Vulkan, underneath (only video_output.cpp, and its tests, look inside).
    ShaderChain chain   = {};
    Picture     picture = {};
    ScreenEffect effect_pass = {};
    // OpenGL ES: our own presets (gl_shader_chain.h), else the picture.
    bool          on_gl      = false;   // set by load_stage / prepare from the shell
    GlShaderChain gl_chain   = {};
    GlPicture     gl_picture = {};
    GlScreenEffect gl_effect = {};
    VideoVhs       vhs       = {};   // (video_output_set_vhs)

    // A capture was requested and not yet taken (see video_output_capture_lost).
    bool capture_wanted = false;

    // The compare (video_output_set_compare): this frame's, and for `defaults`
    // a second Vulkan chain with the same presets, stage 0 at the first's values.
    VideoCompare compare = VideoCompare::none;
    bool         compare_ready = false;   // set by video_output_prepare
    ViewportResult compare_viewport = {};
    ShaderChain  compare_chain = {};
    VideoCompare compare_loaded = VideoCompare::none;   // what compare_chain holds: defaults or preset
    // Each stage's parameters as set since its preset was loaded (mirrored to
    // compare_chain's stage 0 and to the views' chains).
    std::vector<StageValue> stage_values[SHADER_CHAIN_STAGES];

    VideoOutputView views[VIDEO_OUTPUT_MAX_VIEWS] = {};
};

// Loads `preset_path` into stage `stage` (0 or 1), replacing what it had;
// "" empties the stage. Waits for the GPU. False (logged) if the preset
// fails; the stage is then empty (and its failed preset set). `library` =
// the shader library, loaded or not, or nullptr (without one, presets fail
// and the picture is drawn plain).
bool video_output_load_stage(VideoOutput* output, const ShaderLibrary* library, AppShell* shell, uint32_t stage,
                             const char* preset_path);

// The preset in stage `stage` ("" = none; never nullptr).
const std::string* video_output_stage_preset(const VideoOutput* output, uint32_t stage);

// The last preset that failed to load into stage `stage` ("" = none; emptied
// with the stage), so a frontend doesn't retry it every frame.
const std::string* video_output_stage_failed_preset(const VideoOutput* output, uint32_t stage);

// True when stage `stage` has a preset loaded.
bool video_output_stage_loaded(const VideoOutput* output, uint32_t stage);

// The stage's preset's own parameters, nullptr: none (OpenGL ES's presets declare none).
const std::vector<ShaderParam>* video_output_stage_params(const VideoOutput* output, uint32_t stage);

// Sets a preset parameter (#pragma parameter) of one stage. False if the
// stage is empty or has no parameter by that name.
bool video_output_set_param(VideoOutput* output, const ShaderLibrary* library, AppShell* shell, uint32_t stage,
                            const char* name, float value);

// This frame's screen effect knobs (all at rest: none). Before video_output_prepare().
void video_output_set_effect(VideoOutput* output, const ScreenEffectParams* params);

// This frame's VHS knobs (level 0: none), under the shader preset. Before
// video_output_prepare(). A frame that takes a capture goes without it.
void video_output_set_vhs(VideoOutput* output, const VhsParams* params);

// Asks for a GPU screenshot: the picture as shown (stages, crop, scale; no
// UI, no effect), read back without stalling the GPU. False if one is
// already on its way or this API can't. Taken from the next frame drawn.
bool video_output_request_capture(VideoOutput* output);

// True once, after a request that was accepted but will never produce a
// capture (the pass could not run: no pipeline, a picture larger than the
// GPU's images, no capture buffer). The caller must then drop whatever it
// keeps for "a screenshot is on its way", or it answers "busy" for ever.
bool video_output_capture_lost(VideoOutput* output);

// The screenshot asked for, once it has been read back (the caller frees it
// with video_capture_free). False while it isn't ready.
bool video_output_take_capture(VideoOutput* output, VideoCapture* capture);

// Decides what this frame draws: through the stages when there are any and
// they can run, else plain. False: nothing to draw (no picture yet).
bool video_output_prepare(VideoOutput* output, AppShell* shell, const VideoTexture* source,
                          const ViewportResult* viewport);

// Nothing is shown this frame (records nothing).
void video_output_skip(VideoOutput* output);

// What the GUI draws this frame; the viewport's (0, 0) is at (origin_x,
// origin_y). False when there's nothing to draw.
bool video_output_shown_image(const VideoOutput* output, const VideoTexture* source, float origin_x, float origin_y,
                              ShownImage* image);

// Records this frame's GPU work (copies, shader passes). Only after
// app_shell_acquire() returned true. Does nothing when nothing was prepared.
void video_output_record(VideoOutput* output, const ShaderLibrary* library, AppShell* shell, VideoTexture* source);

// Stage 0's result this frame (the shown part, after the crop, before stage
// 1), once it has been written: for previews of the picture controls. False
// when there is none.
bool video_output_stage0_result(const VideoOutput* output, uint64_t* ui_texture, uint32_t* width, uint32_t* height);

// This frame's compare (before video_output_prepare). `defaults` loads the
// second chain when its presets differ from the stages' (waits for the GPU);
// `keep`: it stays loaded while not compared (PARAMETERS still open), else it
// goes. `defaults` falls back to none where it can't run (OpenGL ES's presets
// have no parameters; no preset in stage 1).
void video_output_set_compare(VideoOutput* output, const ShaderLibrary* library, AppShell* shell, VideoCompare compare,
                              bool keep);

// The compared picture, cut to the left half of the shown one's rectangle.
// False: no compare this frame (or the screen effect pass is drawing).
bool video_output_compare_image(const VideoOutput* output, const VideoTexture* source, float origin_x, float origin_y,
                                ShownImage* image);

// View `index` (below VIDEO_OUTPUT_MAX_VIEWS) of `source` this frame, through
// its own chain: loaded with the stages' presets and parameters when they
// differ (waits for the GPU), images made at the viewport's size when that
// changes. False: draw that view plain (no stages, no picture, or its chain
// can't run). After video_output_skip(), while building the UI; `source`
// must live until video_output_record().
bool video_output_prepare_view(VideoOutput* output, const ShaderLibrary* library, AppShell* shell, uint32_t index,
                               VideoTexture* source, const ViewportResult* viewport);

// View `index` of `source` this frame without the stages: the plain picture
// with the viewport's filter (its prescale for sharp bilinear), from its own
// copy (made when its size changes, which waits for the GPU). The view's
// chain is left as it is. False: nothing to draw. After video_output_skip().
bool video_output_prepare_view_plain(VideoOutput* output, AppShell* shell, uint32_t index, VideoTexture* source,
                                     const ViewportResult* viewport);

// Frees view `index`'s chain (it's drawn plain now). Waits for the GPU only
// when it had one.
void video_output_free_view_chain(VideoOutput* output, const ShaderLibrary* library, AppShell* shell, uint32_t index);

// The screen effect knobs of view `index` for its next prepare (one frame:
// each frame that wants the effect sets it again). No captures on views.
void video_output_set_view_effect(VideoOutput* output, uint32_t index, const ScreenEffectParams* params);

// The same for its VHS knobs.
void video_output_set_view_vhs(VideoOutput* output, uint32_t index, const VhsParams* params);

// What the GUI draws for view `index` (a chain's output 1:1 at the
// viewport's place; a plain one with its filter). False when it wasn't
// prepared this frame.
bool video_output_view_image(const VideoOutput* output, uint32_t index, ShownImage* image);

// Frees the chains of views `from` and up (the views went). Waits for the GPU
// only when one had a chain.
void video_output_free_views(VideoOutput* output, const ShaderLibrary* library, AppShell* shell, uint32_t from);

// Frees everything. Waits for the GPU. Safe on an empty output.
void video_output_destroy(VideoOutput* output, const ShaderLibrary* library, AppShell* shell);
