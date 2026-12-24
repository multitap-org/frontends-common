# frontends-common

Code shared by multitap's frontends (piccolo, libretro-test-frontend,
piccoletto, later Multitap): Vulkan rendering, the window, Dear ImGui glue,
audio output, settings, localization, the input router (devices, ports,
bindings, remaps, combos, macros, turbo, the cursor), rewind (history of
savestates), zip and 7z reading with a cache, and downloads (HTTP, SHA-256,
signature checks). No host code.

The renderer knows no GUI toolkit: it runs the core's frame through the
shaders and screen effects into a texture and hands the GUI a `ShownImage`
(that texture over a rectangle, `ui_texture.h`'s handle); retroui's
`game_view` puts it on screen. `frontend_settings` (the settings model, the
UI text, and from `video/` the screen effects' and the VHS look's values)
builds without ImGui's include path, so a frontend's logic can link it alone;
`frontend_common` links it for everything else.

A library: it doesn't build on its own. A frontend adds it as a submodule,
after hosts-common, defines `imgui`, `SDL3::SDL3` and `Vulkan::Vulkan`, and
sets `MULTITAP_DEPS_DIR` to its `deps/` folder (libsamplerate, gamemode, miniz,
7zip, monocypher, librashader).

Networking: the network core (connections, pairing, access, SHARE) is
[multitap-net](https://github.com/multitap-org/multitap-net). A frontend that
adds it before this library also gets `frontend_net`: remote play, remote pads
in the router, settings from a client, and the threads that run them.

MIT License (see LICENSE).
