// A picture read back from the GPU (video_capture.h).

#include "video_capture.h"

void video_capture_free(VideoCapture* capture)
{
    delete[] capture->pixels;
    *capture = VideoCapture{};
}
