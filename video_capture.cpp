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
