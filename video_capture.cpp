// A picture read back from the GPU (video_capture.h): freeing it, and the
// steps of a capture that both screen effect passes share.

#include "video_capture.h"

void video_capture_free(VideoCapture* capture)
{
    delete[] capture->pixels;
    *capture = VideoCapture{};
}

bool video_capture_request(ScreenEffectCaptureState* state)
{
    if (*state != ScreenEffectCaptureState::none)
    {
        return false;
    }
    *state = ScreenEffectCaptureState::requested;
    return true;
}

bool video_capture_take(ScreenEffectCaptureState* state, VideoCapture* held, VideoCapture* out)
{
    if (*state != ScreenEffectCaptureState::ready)
    {
        return false;
    }
    *out = *held;
    *held = VideoCapture{};
    *state = ScreenEffectCaptureState::none;
    return true;
}
