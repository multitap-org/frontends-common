// video_output's capture bookkeeping without a GPU: a request that the pass
// drops (state back to none) is reported once by video_output_capture_lost(),
// so the frontend can stop waiting for it; a request still on its way, and one
// that was taken, are not reported.
//
// Exit code 0 = all checks passed. Each failure is printed.

#include <cstdio>

#include "video_output.h"

static int g_failures = 0;

static void check(bool condition, const char* what)
{
    if (!condition)
    {
        std::printf("FAIL %s\n", what);
        g_failures++;
    }
}

int main()
{
    VideoOutput* output = new VideoOutput{};
    check(!video_output_capture_lost(output), "nothing asked, nothing lost");

    check(video_output_request_capture(output), "a capture is accepted");
    check(!video_output_request_capture(output), "a second one is refused while one is on its way");
    check(!video_output_capture_lost(output), "waiting is not lost");
    output->effect_pass.capture_state = ScreenEffectCaptureState::recorded;
    check(!video_output_capture_lost(output), "recorded is not lost");

    // The pass dropped it (pipeline failed, picture too big, no capture buffer).
    output->effect_pass.capture_state = ScreenEffectCaptureState::none;
    check(video_output_capture_lost(output), "a dropped request is reported");
    check(!video_output_capture_lost(output), "and only once");
    check(video_output_request_capture(output), "a new capture can be asked for after the drop");

    // Taken normally: never reported lost.
    output->effect_pass.capture_state = ScreenEffectCaptureState::ready;
    VideoCapture capture = {};
    bool taken = video_output_take_capture(output, &capture);
    check(taken, "a ready capture is taken");
    video_capture_free(&capture);
    check(!video_output_capture_lost(output), "a taken capture is not lost");

    delete output;
    if (g_failures != 0)
    {
        return 1;
    }
    std::printf("video output capture: all checks passed\n");
    return 0;
}
