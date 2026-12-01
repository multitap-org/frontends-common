// frontend_settings, frontend_common_core and frontend_net_core show nothing
// of ImGui to what links them: a frontend's logic links them to stay blind to
// its screens. This file is built linking only those, so it fails to compile
// if one of them brings ImGui's include path again (imgui linked PUBLIC) or a
// header they show includes ImGui. Exit code 0 = all checks passed.

#if __has_include("imgui.h") || __has_include("imgui_impl_sdl3.h")
#error "ImGui's headers reach a target linking only frontend_*_core: link imgui PRIVATE there (frontends-common/CMakeLists.txt)"
#endif

#include <cstdio>

#include "app_paths.h"
#include "app_shell.h"
#include "app_window.h"
#include "clipboard.h"
#include "debug_ui.h"
#include "frame_delay.h"
#include "localization.h"
#include "settings.h"

#if defined(MULTITAP_TEST_NET)
#include "net_client_service.h"
#include "net_device_info.h"
#include "net_input.h"
#include "net_service.h"
#include "net_settings.h"
#endif

int main()
{
    // Something of the core called, so the test links against it too.
    if (auto_frame_delay_start_ms(60.0) != 12)
    {
        std::printf("FAIL auto_frame_delay_start_ms(60) is 12\n");
        return 1;
    }
    std::printf("no imgui: all checks passed\n");
    return 0;
}
