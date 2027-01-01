# Code shared by every frontend (piccolo, libretro-test-frontend, piccoletto,
# later Multitap). Four static libraries and two tools:
#   frontend_settings  the settings model, the UI text, the screen effects' values (no GUI)
#   frontend_common    Vulkan instance/device, swapchain, frame rendering, Dear ImGui
#                      glue, audio output, the input router, rewind, archives
#   frontend_download  signature checks, HTTP downloads, SHA-256 of files (where a backend exists)
#   frontend_net       the network's frontend half, on top of multitap-net (when it is there)
#   net_probe          the network from the command line (needs frontend_net)
# frontend_common and frontend_net come in two names: X_core is the library,
# which shows nothing of ImGui to what links it (a frontend's logic, blind to
# its screens: an #include "imgui.h" there fails to compile); X is X_core plus
# ImGui's headers (the frontend's screens). frontend_settings and
# frontend_download have no ImGui at all. tests/no_imgui_test.cpp checks it.
#   multitap_strings_generator  a frontend's strings.txt -> string IDs, English table, .pot
# Plain static libraries, no frontend-specific code. Links host_common for its
# file helpers (host_fs: atomic writes); the other direction (hosts using
# frontend or SDL code) is what's not allowed.
# A library: it doesn't build alone. The frontend adds hosts-common first,
# defines imgui, SDL3::SDL3 and Vulkan::Vulkan (unless MULTITAP_GPU_VULKAN is OFF), and sets MULTITAP_DEPS_DIR to
# its deps folder (libsamplerate, gamemode, miniz, 7zip, monocypher), built
# here from their sources.
# Networking: a frontend that also adds multitap-net (deps/common/multitap-net,
# before this folder) gets frontend_net, the network's frontend half.

# Vulkan in the build (default): the window tries it first, OpenGL ES after.
# OFF: OpenGL ES only, nothing links libvulkan (the Android 5 APK: Android 5
# has no libvulkan.so). The Vulkan modules' entry points are then stubs
# (vk_none.cpp, app_shell_vulkan_none.cpp, debug_ui_vulkan_none.cpp);
# their headers stay (vulkan.h comes with the NDK and the system).
if(NOT DEFINED MULTITAP_GPU_VULKAN)
    set(MULTITAP_GPU_VULKAN ON)
endif()
if(MULTITAP_GPU_VULKAN)
    multitap_require(frontends-common host_common imgui SDL3::SDL3 Vulkan::Vulkan VAR:MULTITAP_DEPS_DIR)
else()
    multitap_require(frontends-common host_common imgui SDL3::SDL3 VAR:MULTITAP_DEPS_DIR)
endif()

# libsamplerate (deps/, BSD-2-Clause): audio_output's resampler, chosen by
# measurement (a tool, tools/resampler_measure.cpp, that git history keeps). Built from its sources without
# our warning flags; it wants a generated config.h: ours, in the build folder.
set(LIBSAMPLERATE_CONFIG "${CMAKE_CURRENT_BINARY_DIR}/libsamplerate_config")
file(WRITE "${LIBSAMPLERATE_CONFIG}/config.h"
     "#define PACKAGE \"libsamplerate\"\n#define VERSION \"0.2.2\"\n"
     "#define CPU_CLIPS_NEGATIVE 0\n#define CPU_CLIPS_POSITIVE 0\n"
     "#define HAVE_STDBOOL_H 1\n#define HAVE_STDINT_H 1\n"
     "#define ENABLE_SINC_FAST_CONVERTER 1\n#define ENABLE_SINC_MEDIUM_CONVERTER 1\n"
     "#define ENABLE_SINC_BEST_CONVERTER 1\n")
add_library(multitap_dep_libsamplerate STATIC
    "${MULTITAP_DEPS_DIR}/libsamplerate/src/samplerate.c"
    "${MULTITAP_DEPS_DIR}/libsamplerate/src/src_linear.c"
    "${MULTITAP_DEPS_DIR}/libsamplerate/src/src_sinc.c"
    "${MULTITAP_DEPS_DIR}/libsamplerate/src/src_zoh.c")
target_include_directories(multitap_dep_libsamplerate SYSTEM PUBLIC "${MULTITAP_DEPS_DIR}/libsamplerate/include")
target_include_directories(multitap_dep_libsamplerate PRIVATE "${LIBSAMPLERATE_CONFIG}")
target_compile_definitions(multitap_dep_libsamplerate PRIVATE HAVE_CONFIG_H)
# Optimized even in Debug builds: it runs for every audio frame and we don't debug it.
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(multitap_dep_libsamplerate PRIVATE -O2)
endif()
find_library(MATH_LIBRARY m)
if(MATH_LIBRARY)
    target_link_libraries(multitap_dep_libsamplerate PUBLIC ${MATH_LIBRARY})
endif()

# Zip and 7z reading (archive.cpp, content_cache.cpp): only for frontends
# that have deps/miniz and deps/7zip (piccoletto runs no games: it doesn't).
set(MULTITAP_ARCHIVES OFF)
if(EXISTS "${MULTITAP_DEPS_DIR}/miniz/miniz_zip.c" AND EXISTS "${MULTITAP_DEPS_DIR}/7zip/C/7zDec.c")
    set(MULTITAP_ARCHIVES ON)

    # miniz (deps/, MIT): reading zip archives (archive.cpp), nothing else:
    # inflate + the zip reader. miniz.c only adds its CRC-32 and allocation
    # helpers (the zlib-style API, deflate and zip writing are switched off).
    # Its headers include a CMake-generated miniz_export.h: ours, in the build
    # folder (a static library: nothing to export).
    set(MINIZ_CONFIG "${CMAKE_CURRENT_BINARY_DIR}/miniz_config")
    file(WRITE "${MINIZ_CONFIG}/miniz_export.h" "#pragma once\n#define MINIZ_EXPORT\n")
    add_library(multitap_dep_miniz STATIC
        "${MULTITAP_DEPS_DIR}/miniz/miniz.c"
        "${MULTITAP_DEPS_DIR}/miniz/miniz_tinfl.c"
        "${MULTITAP_DEPS_DIR}/miniz/miniz_zip.c")
    target_include_directories(multitap_dep_miniz SYSTEM PUBLIC "${MULTITAP_DEPS_DIR}/miniz" "${MINIZ_CONFIG}")
    # No stdio either: archives are read through SDL (UTF-8 paths on Windows).
    # (MINIZ_NO_DEFLATE_APIS also turns off zip writing, miniz.h does that itself.)
    target_compile_definitions(multitap_dep_miniz PUBLIC MINIZ_NO_STDIO MINIZ_NO_TIME MINIZ_NO_ZLIB_APIS
                               MINIZ_NO_DEFLATE_APIS)

    # 7-Zip's C code (deps/7zip/C, the LZMA SDK, public domain): reading 7z
    # archives (archive.cpp). Only the decoder: LZMA, LZMA2 and the BCJ / BCJ2 /
    # delta filters (7zDec.c needs Bra*, Delta and CpuArch for those). No PPMd
    # (rare in 7z files people make: refused as unsupported), no asm, no encoder.
    set(SEVEN_ZIP_C "${MULTITAP_DEPS_DIR}/7zip/C")
    add_library(multitap_dep_7z STATIC
        "${SEVEN_ZIP_C}/7zArcIn.c" "${SEVEN_ZIP_C}/7zBuf.c" "${SEVEN_ZIP_C}/7zBuf2.c"
        "${SEVEN_ZIP_C}/7zCrc.c" "${SEVEN_ZIP_C}/7zCrcOpt.c" "${SEVEN_ZIP_C}/7zDec.c"
        "${SEVEN_ZIP_C}/7zStream.c" "${SEVEN_ZIP_C}/Bcj2.c" "${SEVEN_ZIP_C}/Bra.c"
        "${SEVEN_ZIP_C}/Bra86.c" "${SEVEN_ZIP_C}/BraIA64.c" "${SEVEN_ZIP_C}/CpuArch.c"
        "${SEVEN_ZIP_C}/Delta.c" "${SEVEN_ZIP_C}/Lzma2Dec.c" "${SEVEN_ZIP_C}/LzmaDec.c"
        # SHA-256 (file_hash.cpp: checking downloads).
        "${SEVEN_ZIP_C}/Sha256.c" "${SEVEN_ZIP_C}/Sha256Opt.c")
    target_include_directories(multitap_dep_7z SYSTEM PUBLIC "${SEVEN_ZIP_C}")
    target_compile_definitions(multitap_dep_7z PRIVATE Z7_EXTRACT_ONLY)
    # Decoding runs when a game loads; optimized even in Debug builds, like libsamplerate.
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(multitap_dep_miniz PRIVATE -O2)
        target_compile_options(multitap_dep_7z PRIVATE -O2)
    endif()
endif()

# SHA-256 for file_hash.cpp (downloads, the build proof: net_build.h): 7-Zip's,
# inside multitap_dep_7z where archives are read; on its own for a frontend
# that has deps/7zip but reads no archives (piccoletto: its build proof).
set(MULTITAP_SHA256_LIBRARY "")
if(MULTITAP_ARCHIVES)
    set(MULTITAP_SHA256_LIBRARY multitap_dep_7z)
elseif(EXISTS "${MULTITAP_DEPS_DIR}/7zip/C/Sha256.c")
    set(SEVEN_ZIP_C "${MULTITAP_DEPS_DIR}/7zip/C")
    add_library(multitap_dep_sha256 STATIC
        "${SEVEN_ZIP_C}/Sha256.c" "${SEVEN_ZIP_C}/Sha256Opt.c" "${SEVEN_ZIP_C}/CpuArch.c")
    target_include_directories(multitap_dep_sha256 SYSTEM PUBLIC "${SEVEN_ZIP_C}")
    target_compile_definitions(multitap_dep_sha256 PRIVATE Z7_EXTRACT_ONLY)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(multitap_dep_sha256 PRIVATE -O2)
    endif()
    set(MULTITAP_SHA256_LIBRARY multitap_dep_sha256)
endif()

# The network core (ENet, Monocypher, the beacon's wire library,
# libdatachannel, Mbed TLS on Android) is built by multitap-net, which also
# tells us which transports it has (MULTITAP_HAVE_RTC, MULTITAP_HAVE_WEBRTC_JS).

# The topic folders. Every target that exposes the library's headers exposes
# all of them, so a header is still included by its bare name from anywhere
# (the same as piccolo's PICCOLO_SOURCE_FOLDERS). File names are unique
# across the folders.
set(FRONTENDS_COMMON_FOLDERS
    "${CMAKE_CURRENT_SOURCE_DIR}/shell" "${CMAKE_CURRENT_SOURCE_DIR}/video"
    "${CMAKE_CURRENT_SOURCE_DIR}/vulkan" "${CMAKE_CURRENT_SOURCE_DIR}/gl"
    "${CMAKE_CURRENT_SOURCE_DIR}/audio" "${CMAKE_CURRENT_SOURCE_DIR}/input"
    "${CMAKE_CURRENT_SOURCE_DIR}/net" "${CMAKE_CURRENT_SOURCE_DIR}/download"
    "${CMAKE_CURRENT_SOURCE_DIR}/settings" "${CMAKE_CURRENT_SOURCE_DIR}/rewind"
    "${CMAKE_CURRENT_SOURCE_DIR}/content")

# The settings model, the UI text and the screen effects' values, with no
# GUI: built without ImGui's include path, so a frontend's logic (its view
# state) can link this alone and a stray #include "imgui.h" there fails to
# compile.
add_library(frontend_settings STATIC
    settings/settings.cpp
    settings/localization.cpp
    video/screen_effect_params.cpp
    video/vhs_effect.cpp
    video/vhs_params.cpp
    settings/picture_settings.cpp
)
target_include_directories(frontend_settings PUBLIC ${FRONTENDS_COMMON_FOLDERS})
# The picture settings' shaders (settings/picture_settings.h: pass 0 and the
# final scale; .slangp here, .glpreset in gl/), for a frontend to ship next to
# its program.
set(FRONTENDS_COMMON_PICTURE_SHADERS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/picture" PARENT_SCOPE)
target_link_libraries(frontend_settings PUBLIC SDL3::SDL3 host_common)
multitap_set_project_flags(frontend_settings)

# frontend_common_core: all of frontend_common's code, with ImGui linked
# PRIVATE: the ImGui glue (debug_ui, app_shell, vk_context's descriptor pool)
# is compiled here with ImGui's headers, but nothing of ImGui is in what a
# target linking it sees (no include path, no definitions; only the library to
# link). A frontend's logic links this (and frontend_net_core) so a stray
# #include "imgui.h" there fails to compile. frontend_common, after it, is this
# plus ImGui, for the frontend's screens.
add_library(frontend_common_core STATIC
    # the app: window, shell, debug UI, where it keeps its files
    shell/app_shell.cpp
    shell/app_shell_gl.cpp
    shell/debug_ui.cpp
    shell/window_size.cpp
    shell/app_paths.cpp
    shell/app_links.cpp
    shell/app_args.cpp
    shell/app_console.cpp
    shell/app_crash_log.cpp
    shell/app_assets.cpp
    shell/app_assets_copy.cpp
    shell/build_target.cpp
    shell/web_commands.cpp
    shell/web_document.cpp

    # timing and audio
    audio/audio_output.cpp
    shell/frame_timing.cpp
    audio/rate_control.cpp
    shell/frame_delay.cpp

    # video: textures, screenshots, the GL path, the shader check
    video/viewport.cpp
    video/video_texture.cpp
    video/video_output.cpp
    video/video_capture.cpp
    video/shown_image.cpp
    video/shader_chain_common.cpp
    video/shader_param.cpp
    video/screenshot_writer.cpp
    gl/gl_context.cpp
    gl/gl_texture.cpp
    gl/gl_picture.cpp
    gl/gl_screen_effect.cpp
    gl/gl_shader_chain.cpp
    video/shader_check.cpp

    # frames and savestates: remote play's codec, the rewind history
    net/frame_delta.cpp
    video/frame_pixel_format.cpp
    rewind/state_delta.cpp
    rewind/rewind_buffer.cpp
    rewind/rewind_recorder.cpp

    # input: devices, ports, bindings, the router
    input/text_input.cpp
    input/input_hold.cpp
    input/input_devices.cpp
    input/input_sources.cpp
    input/input_bindings.cpp
    input/input_defaults.cpp
    input/input_controllers.cpp
    input/input_ports.cpp
    input/input_remaps.cpp
    input/input_capture.cpp
    input/input_update.cpp
    input/input_game_layer.cpp
    input/input_sdl.cpp
    input/input_config.cpp
    input/input_sdl_mapping.cpp
    input/input_layouts.cpp
)

# The platform as the release assets name it (build_target.h). Android: the
# ABI; armeabi-v7a is in the main APK and, with OpenGL ES 2 only
# (MULTITAP_GL_ES2), the legacy APK, each its own target.
set(MULTITAP_BUILD_TARGET "")
if(ANDROID AND CMAKE_ANDROID_ARCH_ABI STREQUAL "arm64-v8a")
    set(MULTITAP_BUILD_TARGET "android-arm64-v8a")
elseif(ANDROID AND CMAKE_ANDROID_ARCH_ABI STREQUAL "armeabi-v7a" AND MULTITAP_GL_ES2)
    set(MULTITAP_BUILD_TARGET "android-armeabi-v7a-legacy")
elseif(ANDROID AND CMAKE_ANDROID_ARCH_ABI STREQUAL "armeabi-v7a")
    set(MULTITAP_BUILD_TARGET "android-armeabi-v7a")
elseif(ANDROID AND CMAKE_ANDROID_ARCH_ABI STREQUAL "x86_64")
    set(MULTITAP_BUILD_TARGET "android-x86_64")
elseif(EMSCRIPTEN)
    set(MULTITAP_BUILD_TARGET "web")
elseif(WIN32 AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    set(MULTITAP_BUILD_TARGET "windows-x86_64")
elseif(WIN32 AND CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|ARM64|arm64")
    set(MULTITAP_BUILD_TARGET "windows-arm64")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    set(MULTITAP_BUILD_TARGET "linux-x86_64")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
    set(MULTITAP_BUILD_TARGET "linux-aarch64")
endif()
set_source_files_properties(shell/build_target.cpp PROPERTIES COMPILE_DEFINITIONS "MULTITAP_BUILD_TARGET=\"${MULTITAP_BUILD_TARGET}\"")
message(STATUS "frontends-common: build target \"${MULTITAP_BUILD_TARGET}\"")
# app_links: AF_UNIX sockets (Winsock) and the per-user scheme in the registry.
if(WIN32)
    target_link_libraries(frontend_common_core PRIVATE ws2_32 advapi32)
endif()
if(MULTITAP_GPU_VULKAN)
    target_sources(frontend_common_core PRIVATE vulkan/vk_context.cpp vulkan/vk_barrier.cpp vulkan/vk_swapchain.cpp vulkan/vk_renderer.cpp vulkan/vk_image.cpp vulkan/vk_texture.cpp
                   vulkan/vk_picture.cpp vulkan/vk_screen_effect.cpp shell/app_shell_vulkan.cpp shell/debug_ui_vulkan.cpp)
    target_link_libraries(frontend_common_core PUBLIC Vulkan::Vulkan)
else()
    target_sources(frontend_common_core PRIVATE vulkan/vk_none.cpp shell/app_shell_vulkan_none.cpp shell/debug_ui_vulkan_none.cpp)
endif()

# Who drives the loop and where the frontend's folder lives (app_loop.h,
# app_storage.h): the browser's own versions under Emscripten; the page's half
# is in web/ (multitap-*.js, multitap-*.css, sw.js), which a frontend's
# web package copies next to its page.
if(EMSCRIPTEN)
    target_sources(frontend_common_core PRIVATE shell/app_loop_web.cpp shell/app_storage_web.cpp)
else()
    target_sources(frontend_common_core PRIVATE shell/app_loop.cpp shell/app_storage.cpp)
endif()

# The system clipboard (clipboard.h): SDL's everywhere but the browser, which
# keeps SDL's inside the page; there navigator.clipboard.
if(EMSCRIPTEN)
    target_sources(frontend_common_core PRIVATE shell/clipboard_web.cpp)
else()
    target_sources(frontend_common_core PRIVATE shell/clipboard.cpp)
endif()

# The vibrator (haptics.h): SDL's haptic device on Android, the browser's
# Vibration API under Emscripten, nothing elsewhere. Its timing (haptics.cpp)
# is the same everywhere.
target_sources(frontend_common_core PRIVATE input/haptics.cpp)
if(ANDROID)
    target_sources(frontend_common_core PRIVATE input/haptics_android.cpp)
elseif(EMSCRIPTEN)
    target_sources(frontend_common_core PRIVATE input/haptics_web.cpp)
else()
    target_sources(frontend_common_core PRIVATE input/haptics_none.cpp)
endif()

# The phone UI's ROTATE (app_window.h): Android turns the screen, the others
# swap the window's width and height.
if(ANDROID)
    target_sources(frontend_common_core PRIVATE shell/app_window_android.cpp)
else()
    target_sources(frontend_common_core PRIVATE shell/app_window.cpp)
endif()

# The APK's assets copied out (app_assets.h): the real copy on Android, nothing
# to do elsewhere.
if(ANDROID)
    target_sources(frontend_common_core PRIVATE shell/app_assets_android.cpp)
else()
    target_sources(frontend_common_core PRIVATE shell/app_assets_none.cpp)
endif()

# GameMode (deps/gamemode, BSD-3-Clause): only its client header, which
# loads libgamemode at run time (nothing linked). Linux only; elsewhere a
# stub, chosen here instead of #if in the code. (The Android build says
# "Linux" to CMake, see hosts-common's cmake/android-toolchain.cmake: hence NOT ANDROID.)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT ANDROID)
    target_sources(frontend_common_core PRIVATE shell/game_mode_linux.cpp)
    target_include_directories(frontend_common_core SYSTEM PRIVATE "${MULTITAP_DEPS_DIR}/gamemode/lib")
    target_link_libraries(frontend_common_core PRIVATE ${CMAKE_DL_LIBS})
else()
    target_sources(frontend_common_core PRIVATE shell/game_mode_none.cpp)
endif()

# Shader presets (shader_chain): only librashader's MIT C header from
# deps/librashader (nothing built from its Rust tree; the library is loaded
# at run time). Built only for frontends that have that submodule.
set(MULTITAP_LIBRASHADER_INCLUDE "${MULTITAP_DEPS_DIR}/librashader/include")
if(EXISTS "${MULTITAP_LIBRASHADER_INCLUDE}/librashader.h")
    if(MULTITAP_GPU_VULKAN)
        target_sources(frontend_common_core PRIVATE vulkan/vk_shader_chain.cpp vulkan/shader_library.cpp)
    endif()
    target_sources(frontend_common_core PRIVATE vulkan/shader_library_default.cpp)
    target_include_directories(frontend_common_core SYSTEM PUBLIC "${MULTITAP_LIBRASHADER_INCLUDE}")
    target_compile_definitions(frontend_common_core PUBLIC LIBRA_RUNTIME_VULKAN
        PRIVATE "MULTITAP_LIBRASHADER_FILE=\"librashader${CMAKE_SHARED_LIBRARY_SUFFIX}\"")
    set(MULTITAP_HAS_SHADER_CHAIN ON PARENT_SCOPE)
endif()

target_include_directories(frontend_common_core PUBLIC ${FRONTENDS_COMMON_FOLDERS})

# MULTITAP_DRMINGW (an option of the frontend's): Dr. Mingw's exchndl in the
# program (shell/app_crash_log.h). The frontend adds -g and
# -fno-omit-frame-pointer for everything, and copies the two DLLs.
if(WIN32 AND MULTITAP_DRMINGW)
    find_path(DRMINGW_INCLUDE_DIR exchndl.h)
    find_library(DRMINGW_EXCHNDL exchndl)
    if(NOT DRMINGW_INCLUDE_DIR OR NOT DRMINGW_EXCHNDL)
        message(FATAL_ERROR "MULTITAP_DRMINGW needs Dr. Mingw: pacman -S --needed mingw-w64-ucrt-x86_64-drmingw")
    endif()
    target_compile_definitions(frontend_common_core PRIVATE MULTITAP_DRMINGW=1)
    target_include_directories(frontend_common_core SYSTEM PRIVATE "${DRMINGW_INCLUDE_DIR}")
    target_link_libraries(frontend_common_core PRIVATE "${DRMINGW_EXCHNDL}")
endif()

# Its two DLLs next to `target`'s program, in the build folder and in
# `install_dir` ("": none). Nothing without MULTITAP_DRMINGW.
function(frontends_common_copy_crash_log target install_dir)
    if(NOT WIN32 OR NOT MULTITAP_DRMINGW)
        return()
    endif()
    foreach(_dll exchndl.dll mgwhelp.dll)
        find_file(DRMINGW_${_dll} ${_dll} HINTS "${DRMINGW_INCLUDE_DIR}/../bin" REQUIRED)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${DRMINGW_${_dll}}" "$<TARGET_FILE_DIR:${target}>"
            VERBATIM)
        if(install_dir)
            add_custom_command(TARGET ${target} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E make_directory "${install_dir}"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different "${DRMINGW_${_dll}}" "${install_dir}"
                VERBATIM)
        endif()
    endforeach()
endfunction()
# The GL path (gl_context.h) takes GLES 2's types and constants from SDL's own
# copy of the Khronos headers, not the system's: the functions are looked up
# at run time, so no GL library or header is needed to build (MSYS2's UCRT64
# has no GLES2 headers). The guards are Khronos's, so a file that also
# includes the system's (ImGui's GLES 2 backend) still builds.
target_compile_definitions(frontend_common_core PUBLIC SDL_USE_BUILTIN_OPENGL_DEFINITIONS)
target_link_libraries(frontend_common_core PUBLIC frontend_settings SDL3::SDL3 host_common multitap_dep_libsamplerate
                      PRIVATE imgui)
if(MULTITAP_ARCHIVES)
    target_sources(frontend_common_core PRIVATE content/archive.cpp content/content_cache.cpp
                   content/content_cache_source.cpp)
    target_link_libraries(frontend_common_core PRIVATE multitap_dep_miniz multitap_dep_7z)
endif()

# Downloads (frontend_download: signature checks, HTTP downloads, SHA-256 of
# files) for the core downloader and the build proof. Only for frontends that
# have deps/monocypher and deps/7zip (its SHA-256), and where net_http has a
# backend (net_http_backend.h):
# WinHTTP on Windows (part of the system), HttpURLConnection through JNI on
# Android (part of the system), libcurl where it's found (Linux: the system's;
# the Flatpak runtime has it).
# Monocypher (deps/monocypher, BSD-2-Clause or CC0): EdDSA signature checks.
# The same target as multitap-net's, defined once.
set(MULTITAP_DOWNLOADS OFF)
set(MULTITAP_HTTP_BACKEND "")
if(MULTITAP_SHA256_LIBRARY AND EXISTS "${MULTITAP_DEPS_DIR}/monocypher/src/monocypher.c")
    if(WIN32)
        set(MULTITAP_HTTP_BACKEND winhttp)
    elseif(ANDROID)
        set(MULTITAP_HTTP_BACKEND android)
    else()
        find_package(CURL QUIET)
        if(CURL_FOUND)
            set(MULTITAP_HTTP_BACKEND curl)
        endif()
    endif()
endif()
if(MULTITAP_HTTP_BACKEND)
    set(MULTITAP_DOWNLOADS ON)
    if(NOT TARGET multitap_dep_monocypher)
        add_library(multitap_dep_monocypher STATIC "${MULTITAP_DEPS_DIR}/monocypher/src/monocypher.c")
        target_include_directories(multitap_dep_monocypher SYSTEM PUBLIC "${MULTITAP_DEPS_DIR}/monocypher/src")
        if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(multitap_dep_monocypher PRIVATE -O2)
        endif()
    endif()

    add_library(frontend_download STATIC
        download/signature.cpp
        download/net_http.cpp
        download/net_http_${MULTITAP_HTTP_BACKEND}.cpp
        download/file_hash.cpp
    )
    target_include_directories(frontend_download PUBLIC ${FRONTENDS_COMMON_FOLDERS})
    target_link_libraries(frontend_download PUBLIC host_common SDL3::SDL3
                          PRIVATE multitap_dep_monocypher ${MULTITAP_SHA256_LIBRARY})
    if(MULTITAP_HTTP_BACKEND STREQUAL "winhttp")
        target_link_libraries(frontend_download PRIVATE winhttp)
    elseif(MULTITAP_HTTP_BACKEND STREQUAL "curl")
        target_link_libraries(frontend_download PRIVATE CURL::libcurl)
    endif()
    message(STATUS "Downloads: net_http with ${MULTITAP_HTTP_BACKEND}")
    multitap_set_project_flags(frontend_download)
endif()

# Vulkan validation layers + debug messenger are enabled in Debug builds only.
target_compile_definitions(frontend_common_core PRIVATE $<$<CONFIG:Debug>:MULTITAP_VULKAN_VALIDATION=1>)
if(MULTITAP_GL_ES2)
    # ImGui's GL backend is built for GLES 2 (top-level option): ask SDL for a GLES 2.0 context.
    target_compile_definitions(frontend_common_core PRIVATE MULTITAP_GL_ES2=1)
endif()

multitap_set_project_flags(frontend_common_core)

# What the frontends' screens link: the code above plus ImGui's headers.
add_library(frontend_common INTERFACE)
target_link_libraries(frontend_common INTERFACE frontend_common_core imgui)

if(TARGET multitap_net)
    # frontend_net(_core): the network's frontend half, on top of multitap-net (the
    # core: connections, pairing, access, SHARE). What needs frontend code:
    # remote play (net_stream, frame_delta), remote pads in the router
    # (net_input, input_net), settings from a client (net_settings), the game
    # folders with archives (net_content_folders), and the threads that run it
    # all (net_service for the host, net_client_service for piccoletto).
    add_library(frontend_net_core STATIC
        net/net_settings.cpp
        net/net_settings_host.cpp
        net/net_service.cpp
        net/net_service_stream.cpp
        net/net_service_beacon.cpp
        net/net_client_service.cpp
        net/net_client_service_audio.cpp
        net/net_link_pipe.cpp
        net/net_stream.cpp
        net/net_input.cpp
        net/net_device_info.cpp
        input/input_net.cpp
    )
    if(MULTITAP_ARCHIVES)
        target_sources(frontend_net_core PRIVATE net/net_content_folders.cpp)   # the host's game folders browse archives
    endif()
    # Where the program is (net_build.h): the native activity's library on Android,
    # the page's hash in the browser, the executable elsewhere.
    if(ANDROID)
        target_sources(frontend_net_core PRIVATE net/net_build_program_android.cpp)
    elseif(EMSCRIPTEN)
        target_sources(frontend_net_core PRIVATE net/net_build_program_web.cpp)
    else()
        target_sources(frontend_net_core PRIVATE net/net_build_program.cpp)
    endif()
    target_include_directories(frontend_net_core PUBLIC ${FRONTENDS_COMMON_FOLDERS})
    find_package(Threads REQUIRED)   # net_service's and net_client_service's threads
    target_link_libraries(frontend_net_core PUBLIC multitap_net frontend_common_core Threads::Threads)
    if(TARGET frontend_download)
        # Build proofs (net_build.h): signature checks and the record's download.
        target_link_libraries(frontend_net_core PUBLIC frontend_download)
        target_sources(frontend_net_core PRIVATE net/net_build_proof.cpp)
    elseif(EMSCRIPTEN AND TARGET multitap_dep_monocypher)
        # In the browser: signature checks only. The page hashes the program
        # and fetches the record (net_build_program_web.cpp, net_build_proof.cpp,
        # web/multitap-page.js).
        target_sources(frontend_net_core PRIVATE download/signature.cpp net/net_build_proof.cpp)
        target_link_libraries(frontend_net_core PRIVATE multitap_dep_monocypher)
    else()
        # No downloads: no proofs, every build unsigned.
        target_sources(frontend_net_core PRIVATE net/net_build_none.cpp)
    endif()
    multitap_set_project_flags(frontend_net_core)
    # frontend_net_core is built without ImGui and shows none (a frontend's
    # logic links it); frontend_net is it plus frontend_common (ImGui), as
    # before, for the frontend's screens.
    add_library(frontend_net INTERFACE)
    target_link_libraries(frontend_net INTERFACE frontend_net_core frontend_common)

    # net_probe: the network from the command line, without a frontend (discovery,
    # pairing, the beacon, pads, settings, remote play, piccolo-share).
    add_executable(net_probe
        tools/net_probe/net_probe.cpp
        tools/net_probe/net_probe_common.cpp
        tools/net_probe/net_probe_discover.cpp
        tools/net_probe/net_probe_host.cpp
        tools/net_probe/net_probe_client.cpp
        tools/net_probe/net_probe_speed.cpp
        tools/net_probe/net_probe_watch.cpp
        tools/net_probe/net_probe_content.cpp
        tools/net_probe/net_probe_share.cpp
    )
    target_link_libraries(net_probe PRIVATE frontend_net)
    multitap_set_project_flags(net_probe)
    if(NOT MULTITAP_BUILD_TESTS)
        # Not part of a default build without tests (a frontend's own build);
        # piccolino's CI asks for it with --target net_probe.
        set_target_properties(net_probe PROPERTIES EXCLUDE_FROM_ALL TRUE)
    endif()
endif()

# Build-time tool: a frontend's strings.txt -> its string IDs, English table
# and .pot (see tools/strings_generator.cpp).
# Cross builds (Android, Emscripten) can't run what they build: there it's an
# imported program, built for the build machine first (piccolo's
# android/build-apk.sh, web/build.sh).
# A frontend without translated strings (piccoletto, for now) doesn't pass
# it: then there's no generator target.
if(ANDROID OR EMSCRIPTEN)
    if(MULTITAP_STRINGS_GENERATOR)
        if(NOT EXISTS "${MULTITAP_STRINGS_GENERATOR}")
            message(FATAL_ERROR "MULTITAP_STRINGS_GENERATOR: ${MULTITAP_STRINGS_GENERATOR} doesn't exist")
        endif()
        add_executable(multitap_strings_generator IMPORTED GLOBAL)
        set_target_properties(multitap_strings_generator PROPERTIES IMPORTED_LOCATION "${MULTITAP_STRINGS_GENERATOR}")
    endif()
else()
    add_executable(multitap_strings_generator tools/strings_generator.cpp)
    target_link_libraries(multitap_strings_generator PRIVATE host_common)
    multitap_set_project_flags(multitap_strings_generator)
endif()

# One test program of this library: tests/<name>_test.cpp as frontend_<name>_test,
# linked PRIVATE to what follows the name, with the project's flags. The
# add_test and its properties stay with each test, as each differs.
function(frontends_common_test name)
    add_executable(frontend_${name}_test tests/${name}_test.cpp)
    target_link_libraries(frontend_${name}_test PRIVATE host_test ${ARGN})
    multitap_set_project_flags(frontend_${name}_test)
endfunction()

if(MULTITAP_BUILD_TESTS)
    frontends_common_test(settings frontend_settings)

    add_test(NAME frontend_settings
             COMMAND frontend_settings_test "${CMAKE_CURRENT_BINARY_DIR}/settings_test")
    set_tests_properties(frontend_settings PROPERTIES
                         FAIL_REGULAR_EXPRESSION "ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    # The _core libraries show no ImGui: the file doesn't compile if they do.
    if(TARGET frontend_net_core)
        frontends_common_test(no_imgui frontend_settings frontend_common_core frontend_net_core)
        target_compile_definitions(frontend_no_imgui_test PRIVATE MULTITAP_TEST_NET)
    else()
        frontends_common_test(no_imgui frontend_settings frontend_common_core)
    endif()
    add_test(NAME frontend_no_imgui COMMAND frontend_no_imgui_test)
    set_tests_properties(frontend_no_imgui PROPERTIES
                         PASS_REGULAR_EXPRESSION "no imgui: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    # The link scheme's hand-over between copies (app_links.h): sockets, so
    # not in the browser; Android has no hand-over.
    # The command line (app_args.h): --help, --version, options, links, errors.
    if(NOT EMSCRIPTEN AND NOT ANDROID)
        frontends_common_test(app_args frontend_common_core)
        add_test(NAME frontend_app_args COMMAND frontend_app_args_test)
        set_tests_properties(frontend_app_args PROPERTIES
                             PASS_REGULAR_EXPRESSION "app args: all checks passed"
                             FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")
    endif()

    if(NOT EMSCRIPTEN AND NOT ANDROID AND NOT WIN32)
        frontends_common_test(app_links frontend_common)
        add_test(NAME frontend_app_links COMMAND frontend_app_links_test)
        set_tests_properties(frontend_app_links PROPERTIES
                             PASS_REGULAR_EXPRESSION "app links: all checks passed"
                             FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")
    endif()

    # The vibrator's timing (haptics.h): the crossing's two ticks, the pulse.
    frontends_common_test(haptics frontend_common_core)
    add_test(NAME frontend_haptics COMMAND frontend_haptics_test)
    set_tests_properties(frontend_haptics PROPERTIES
                         PASS_REGULAR_EXPRESSION "haptics: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    # The migration check needs a scratch folder that doesn't exist yet: a
    # fixture empties it first.
    frontends_common_test(app_paths frontend_common)

    # The APK's assets copied out, from plain folders (POSIX: it changes folder).
    if(UNIX)
        frontends_common_test(app_assets frontend_common)
        add_test(NAME frontend_app_assets COMMAND frontend_app_assets_test "${CMAKE_CURRENT_BINARY_DIR}/app_assets_test")
        set_tests_properties(frontend_app_assets PROPERTIES
                             PASS_REGULAR_EXPRESSION "app assets: all checks passed"
                             FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")
    endif()

    set(APP_PATHS_SCRATCH "${CMAKE_CURRENT_BINARY_DIR}/app_paths_test")
    add_test(NAME frontend_app_paths_clean COMMAND ${CMAKE_COMMAND} -E rm -rf "${APP_PATHS_SCRATCH}")
    set_tests_properties(frontend_app_paths_clean PROPERTIES FIXTURES_SETUP app_paths_scratch)
    add_test(NAME frontend_app_paths COMMAND frontend_app_paths_test "${APP_PATHS_SCRATCH}")
    set_tests_properties(frontend_app_paths PROPERTIES
                         FIXTURES_REQUIRED app_paths_scratch
                         FAIL_REGULAR_EXPRESSION "ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    frontends_common_test(viewport frontend_common)
    add_test(NAME frontend_viewport COMMAND frontend_viewport_test)
    set_tests_properties(frontend_viewport PROPERTIES
                         FAIL_REGULAR_EXPRESSION "ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    # The picture settings (picture_settings.h): the keys, their viewport and
    # pass 0 meaning, MAX OFFSCREEN's steps, the shader files that exist.
    frontends_common_test(picture_settings frontend_common)
    add_test(NAME frontend_picture_settings COMMAND frontend_picture_settings_test "${CMAKE_CURRENT_SOURCE_DIR}/shaders/picture")
    set_tests_properties(frontend_picture_settings PROPERTIES
                         PASS_REGULAR_EXPRESSION "picture settings: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    # A web page's bridge: the JSON the program writes, the commands it takes.
    frontends_common_test(web_bridge frontend_common)
    add_test(NAME frontend_web_bridge COMMAND frontend_web_bridge_test)
    set_tests_properties(frontend_web_bridge PROPERTIES
                         PASS_REGULAR_EXPRESSION "web bridge: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    # The slow shader check: a fast preset goes back to idle, a slow one asks.
    frontends_common_test(shader_check frontend_common)
    add_test(NAME frontend_shader_check COMMAND frontend_shader_check_test)
    set_tests_properties(frontend_shader_check PROPERTIES
        FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    frontends_common_test(input frontend_common)
    add_test(NAME frontend_input COMMAND frontend_input_test)
    set_tests_properties(frontend_input PROPERTIES
                         PASS_REGULAR_EXPRESSION "input: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    frontends_common_test(input_sdl_mapping frontend_common)
    add_test(NAME frontend_input_sdl_mapping COMMAND frontend_input_sdl_mapping_test)

    frontends_common_test(input_sdl_mouse frontend_common)
    add_test(NAME frontend_input_sdl_mouse COMMAND frontend_input_sdl_mouse_test)

    frontends_common_test(window_size frontend_common)
    add_test(NAME frontend_window_size COMMAND frontend_window_size_test)
    set_tests_properties(frontend_window_size PROPERTIES
                         FAIL_REGULAR_EXPRESSION "ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    # ROTATE off Android (app_window.h), on SDL's offscreen video driver.
    if(NOT ANDROID AND NOT EMSCRIPTEN)
        frontends_common_test(app_window frontend_common)
        add_test(NAME frontend_app_window COMMAND frontend_app_window_test)
        set_tests_properties(frontend_app_window PROPERTIES
                             PASS_REGULAR_EXPRESSION "app window: all checks passed"
                             FAIL_REGULAR_EXPRESSION "ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")
    endif()

    frontends_common_test(localization frontend_common)
    add_test(NAME frontend_localization
             COMMAND frontend_localization_test "${CMAKE_CURRENT_BINARY_DIR}/localization_test")
    set_tests_properties(frontend_localization PROPERTIES
                         FAIL_REGULAR_EXPRESSION "ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    frontends_common_test(frame_delay frontend_common)
    add_test(NAME frontend_frame_delay COMMAND frontend_frame_delay_test)
    set_tests_properties(frontend_frame_delay PROPERTIES PASS_REGULAR_EXPRESSION "frame delay: all checks passed")

    # Needs a display and OpenGL ES; skipped (77) without them.
    frontends_common_test(gl_video frontend_common)
    add_test(NAME frontend_gl_video COMMAND frontend_gl_video_test "${CMAKE_CURRENT_BINARY_DIR}/gl_video_test")
    set_tests_properties(frontend_gl_video PROPERTIES
                         SKIP_RETURN_CODE 77
                         PASS_REGULAR_EXPRESSION "gl video: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    # The VHS look's timing and random life (vhs_effect.h), no window.
    frontends_common_test(vhs_effect frontend_settings)
    add_test(NAME frontend_vhs_effect COMMAND frontend_vhs_effect_test)
    set_tests_properties(frontend_vhs_effect PROPERTIES
                         PASS_REGULAR_EXPRESSION "vhs effect: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    frontends_common_test(screen_effect frontend_common)
    foreach(api IN ITEMS vulkan vulkan11 gl)
        add_test(NAME frontend_screen_effect_${api} COMMAND frontend_screen_effect_test ${api}
                 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/picture/scale-nearest.slangp")
        set_tests_properties(frontend_screen_effect_${api} PROPERTIES
                             SKIP_RETURN_CODE 77
                             PASS_REGULAR_EXPRESSION "screen effect \\(${api}\\): all checks passed"
                             FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")
    endforeach()

    frontends_common_test(video_output_capture frontend_common)
    add_test(NAME frontend_video_output_capture COMMAND frontend_video_output_capture_test)
    set_tests_properties(frontend_video_output_capture PROPERTIES
                         PASS_REGULAR_EXPRESSION "video output capture: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    frontends_common_test(frame_delta frontend_common)
    add_test(NAME frontend_frame_delta COMMAND frontend_frame_delta_test)
    set_tests_properties(frontend_frame_delta PROPERTIES
                         PASS_REGULAR_EXPRESSION "frame delta: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    frontends_common_test(state_delta frontend_common)
    add_test(NAME frontend_state_delta COMMAND frontend_state_delta_test)
    set_tests_properties(frontend_state_delta PROPERTIES
                         PASS_REGULAR_EXPRESSION "state delta: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    frontends_common_test(screenshot_writer frontend_common)
    add_test(NAME frontend_screenshot_writer COMMAND frontend_screenshot_writer_test
             "${CMAKE_CURRENT_BINARY_DIR}/screenshot_writer_test")
    set_tests_properties(frontend_screenshot_writer PROPERTIES
                         PASS_REGULAR_EXPRESSION "screenshot writer: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    frontends_common_test(rewind_buffer frontend_common)
    add_test(NAME frontend_rewind_buffer COMMAND frontend_rewind_buffer_test)
    set_tests_properties(frontend_rewind_buffer PROPERTIES
                         PASS_REGULAR_EXPRESSION "rewind buffer: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    frontends_common_test(rewind_recorder frontend_common)
    add_test(NAME frontend_rewind_recorder COMMAND frontend_rewind_recorder_test)
    set_tests_properties(frontend_rewind_recorder PROPERTIES
                         PASS_REGULAR_EXPRESSION "rewind recorder: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:|ThreadSanitizer")

    frontends_common_test(rate_control frontend_common)
    add_test(NAME frontend_rate_control COMMAND frontend_rate_control_test)
    set_tests_properties(frontend_rate_control PROPERTIES
                         FAIL_REGULAR_EXPRESSION "ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    if(MULTITAP_ARCHIVES)
        # Zip and 7z files in tests/data (README.md there says how they were made).
        frontends_common_test(archive frontend_common multitap_dep_miniz)
        add_test(NAME frontend_archive
                 COMMAND frontend_archive_test "${CMAKE_CURRENT_SOURCE_DIR}/tests/data" "${CMAKE_CURRENT_BINARY_DIR}/archive_test")
        set_tests_properties(frontend_archive PROPERTIES
                             PASS_REGULAR_EXPRESSION "archive: all checks passed"
                             FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

        frontends_common_test(content_cache frontend_common)
        set(CONTENT_CACHE_SCRATCH "${CMAKE_CURRENT_BINARY_DIR}/content_cache_test")
        add_test(NAME frontend_content_cache_clean COMMAND ${CMAKE_COMMAND} -E rm -rf "${CONTENT_CACHE_SCRATCH}")
        set_tests_properties(frontend_content_cache_clean PROPERTIES FIXTURES_SETUP content_cache_scratch)
        add_test(NAME frontend_content_cache
                 COMMAND frontend_content_cache_test "${CMAKE_CURRENT_SOURCE_DIR}/tests/data" "${CONTENT_CACHE_SCRATCH}")
        set_tests_properties(frontend_content_cache PROPERTIES
                             FIXTURES_REQUIRED content_cache_scratch
                             PASS_REGULAR_EXPRESSION "content cache: all checks passed"
                             FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")
    endif()

    if(MULTITAP_DOWNLOADS)
        frontends_common_test(signature frontend_download)
        add_test(NAME frontend_signature COMMAND frontend_signature_test)
        set_tests_properties(frontend_signature PROPERTIES
                             PASS_REGULAR_EXPRESSION "signature: all checks passed"
                             FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

        frontends_common_test(net_http frontend_download)
        set(NET_HTTP_SCRATCH "${CMAKE_CURRENT_BINARY_DIR}/net_http_test")
        add_test(NAME frontend_net_http_clean COMMAND ${CMAKE_COMMAND} -E rm -rf "${NET_HTTP_SCRATCH}")
        set_tests_properties(frontend_net_http_clean PROPERTIES FIXTURES_SETUP net_http_scratch)
        add_test(NAME frontend_net_http
                 COMMAND frontend_net_http_test "${CMAKE_CURRENT_SOURCE_DIR}/tests/data" "${NET_HTTP_SCRATCH}")
        set_tests_properties(frontend_net_http PROPERTIES
                             FIXTURES_REQUIRED net_http_scratch
                             PASS_REGULAR_EXPRESSION "net_http: all checks passed"
                             FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")
    endif()
endif()

if(MULTITAP_BUILD_TESTS AND TARGET frontend_net)
    # Games from a client: messages, pages, and the game folders (with archives).
    add_executable(frontend_net_content_test tests/net_content_test.cpp)
    target_link_libraries(frontend_net_content_test PRIVATE host_test frontend_net)
    if(MULTITAP_ARCHIVES)
        target_compile_definitions(frontend_net_content_test PRIVATE MULTITAP_TEST_ARCHIVES)
    endif()
    multitap_set_project_flags(frontend_net_content_test)
    add_test(NAME frontend_net_content
             COMMAND frontend_net_content_test "${CMAKE_CURRENT_SOURCE_DIR}/tests/data" "${CMAKE_CURRENT_BINARY_DIR}/net_content_test")
    set_tests_properties(frontend_net_content PROPERTIES
                         PASS_REGULAR_EXPRESSION "net content: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    # SHARE through net_service (multitap-net checks the protocol and the engine).
    frontends_common_test(net_share_service frontend_net)
    add_test(NAME frontend_net_share_service
             COMMAND frontend_net_share_service_test "${CMAKE_CURRENT_BINARY_DIR}/net_share_service_test")
    set_tests_properties(frontend_net_share_service PROPERTIES
                         PASS_REGULAR_EXPRESSION "net share service: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")
    frontends_common_test(net_share_link frontend_net)
    add_test(NAME frontend_net_share_link
             COMMAND frontend_net_share_link_test "${CMAKE_CURRENT_BINARY_DIR}/net_share_link_test")
    set_tests_properties(frontend_net_share_link PROPERTIES
                         PASS_REGULAR_EXPRESSION "net share link: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")
    # Guest links end to end: the real `beacon` binary, a host and guests over
    # UDP and WebRTC (and the card through net_http where it's built).
    if(MULTITAP_HAVE_RTC AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_executable(frontend_net_guest_link_test tests/net_guest_link_test.cpp)
        target_link_libraries(frontend_net_guest_link_test PRIVATE host_test frontend_net)
        if(TARGET frontend_download)
            target_link_libraries(frontend_net_guest_link_test PRIVATE host_test frontend_download)
            target_compile_definitions(frontend_net_guest_link_test PRIVATE MULTITAP_TEST_HTTP)
        endif()
        add_dependencies(frontend_net_guest_link_test beacon)
        multitap_set_project_flags(frontend_net_guest_link_test)
        add_test(NAME frontend_net_guest_link
                 COMMAND frontend_net_guest_link_test $<TARGET_FILE:beacon> "${CMAKE_CURRENT_BINARY_DIR}/net_guest_link_test")
        set_tests_properties(frontend_net_guest_link PROPERTIES
                             PASS_REGULAR_EXPRESSION "net guest link: all checks passed"
                             FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

        # Netplay LINK mode through the services: a netplay room's host relay
        # and two piccolo guests, against the same local beacon.
        frontends_common_test(net_netplay_link frontend_net)
        add_dependencies(frontend_net_netplay_link_test beacon)
        add_test(NAME frontend_net_netplay_link
                 COMMAND frontend_net_netplay_link_test $<TARGET_FILE:beacon> "${CMAKE_CURRENT_BINARY_DIR}/net_netplay_link_test")
        set_tests_properties(frontend_net_netplay_link PROPERTIES
                             PASS_REGULAR_EXPRESSION "net netplay link: all checks passed"
                             FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")
    endif()

    # SHARE across the internet: against the real beacon server code (Linux
    # only, like the server and multitap-net's multitap_net_beacon).
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        frontends_common_test(net_share_link_beacon frontend_net beacon_core)
        add_test(NAME frontend_net_share_link_beacon
                 COMMAND frontend_net_share_link_beacon_test "${CMAKE_CURRENT_BINARY_DIR}/net_share_link_beacon_test")
        set_tests_properties(frontend_net_share_link_beacon PROPERTIES
                             PASS_REGULAR_EXPRESSION "net share link beacon: all checks passed"
                             FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")
    endif()
    # This device's hello (net_device_info.h).
    frontends_common_test(net_device_info frontend_net)
    add_test(NAME frontend_net_device_info COMMAND frontend_net_device_info_test)
    set_tests_properties(frontend_net_device_info PROPERTIES
                         PASS_REGULAR_EXPRESSION "net device info: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    # Settings and actions from a client: messages, pages, the host's side.
    frontends_common_test(net_settings frontend_net)
    add_test(NAME frontend_net_settings COMMAND frontend_net_settings_test)
    set_tests_properties(frontend_net_settings PROPERTIES
                         PASS_REGULAR_EXPRESSION "net settings: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    # The network on its own thread: events through the queue, sending under the lock.
    frontends_common_test(net_service frontend_net)
    add_test(NAME frontend_net_service
             COMMAND frontend_net_service_test "${CMAKE_CURRENT_BINARY_DIR}/net_service_test")
    set_tests_properties(frontend_net_service PROPERTIES
                         PASS_REGULAR_EXPRESSION "net service: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    # The client's network on its own thread, with remote play against a net_service host.
    # Netplay LINK mode's outbox and sink (net_link_pipe.h), no network.
    frontends_common_test(net_link_pipe frontend_net)
    add_test(NAME frontend_net_link_pipe COMMAND frontend_net_link_pipe_test)
    set_tests_properties(frontend_net_link_pipe PROPERTIES
                         PASS_REGULAR_EXPRESSION "net link pipe: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    frontends_common_test(net_client_service frontend_net)
    add_test(NAME frontend_net_client_service
             COMMAND frontend_net_client_service_test "${CMAKE_CURRENT_BINARY_DIR}/net_client_service_test")
    set_tests_properties(frontend_net_client_service PROPERTIES
                         PASS_REGULAR_EXPRESSION "net client service: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    # Remote play's stream: chunks, reassembly, loss and keyframes, audio.
    frontends_common_test(net_stream frontend_net)
    add_test(NAME frontend_net_stream COMMAND frontend_net_stream_test)
    set_tests_properties(frontend_net_stream PROPERTIES
                         PASS_REGULAR_EXPRESSION "net stream: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")

    # Remote pads: packets, then into the router.
    frontends_common_test(input_net frontend_net)
    add_test(NAME frontend_input_net COMMAND frontend_input_net_test)
    set_tests_properties(frontend_input_net PROPERTIES
                         PASS_REGULAR_EXPRESSION "input net: all checks passed"
                         FAIL_REGULAR_EXPRESSION "FAIL|ERROR: AddressSanitizer|ERROR: LeakSanitizer|runtime error:")
endif()
