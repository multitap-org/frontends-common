#pragma once

// A picture read back from the GPU (a GPU screenshot), and where one is on
// its way: the screen effect pass makes them on both APIs (vk_screen_effect.h,
// gl_screen_effect.h), video_output.h hands them to the frontend.
// video_capture.cpp.

#include <cstdint>

// A picture read back from the GPU (a GPU screenshot): rows top first, 4
// bytes a pixel. Owned: free with video_capture_free().
enum class VideoCaptureFormat
{
    bgra8,   // B, G, R, A bytes (Vulkan's B8G8R8A8)
    rgba8,   // R, G, B, A bytes (OpenGL ES)
};

struct VideoCapture
{
    uint8_t*           pixels = nullptr;
    uint32_t           width  = 0;
    uint32_t           height = 0;
    uint32_t           pitch  = 0;   // bytes a row
    VideoCaptureFormat format = VideoCaptureFormat::rgba8;
};

void video_capture_free(VideoCapture* capture);

// Where a capture is (both APIs).
enum class ScreenEffectCaptureState
{
    none,
    requested,   // the next record copies the image
    recorded,    // copied in frame `capture_serial`; waiting for that frame's fence
    ready,       // read: screen_effect_capture_take hands it out
};

// Asks for a capture: `state` goes to requested. False if one is already on
// its way (not none).
bool video_capture_request(ScreenEffectCaptureState* state);

// Hands out the capture once it's ready: `held` moves into `out` (the caller
// frees it) and `state` goes back to none. False while it isn't ready.
bool video_capture_take(ScreenEffectCaptureState* state, VideoCapture* held, VideoCapture* out);
