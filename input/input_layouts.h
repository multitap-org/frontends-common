#pragma once

// Controller layouts ("appearances"): how a *type* of controller looks, not
// one model (unlike RetroArch's autoconfig). A layout gives the names of its
// buttons (A at the bottom on Xbox, cross on PlayStation, A on the right on
// Nintendo...), which controls it has (a Genesis pad has no sticks), and the
// SDL types it is picked for. MAP CONTROLLER asks only for what the layout
// has, and every label in the UI comes from the controller's layout.
//
// One file per layout, layouts/<Maker>/<model>.cfg (Nintendo/snes.cfg,
// Microsoft/xbox360.cfg...), in the settings_file dialect, so anyone can add
// one; the folder is the maker the selector groups them by:
//
//   [layout]
//   name = SWITCH PRO CONTROLLER
//   order = 30                      the selector's order (lower first)
//   sdl_types = switchpro joyconpair   SDL_GetGamepadStringForType names it is preselected for
//   dpad = yes                      (no: it has none)
//   sticks = 2                      (0, 1 or 2)
//   face = six                      six face buttons: A B C on x a b (left, bottom,
//                                   right), X Y Z on leftshoulder y rightshoulder
//                                   (the RetroPad's usual places for them);
//                                   L / R, if any, on the triggers
//   controllers = MD Joypad 3 Button | ...   what the cores call it (libretro's controller
//                                   info): a touch pad STYLE of AUTO picks it while the core
//                                   has that one on the port
//   extensions = sfc smc            ...else for the games it's the controller of
//   cores = snes9x bsnes            ...else for these cores (a bin, cue, chd or zip says nothing)
//   pad = no                        only a touch pad STYLE: nobody maps a real one
//   picture = gb                    drawn as this console, not as a pad (retroui pad_picture.h has them)
//
//   [touch]                         the touch pad's buttons and places for it (retroui
//                                   pad_arrangement.h); none = the RetroPad's places
//
//   [labels]                        by SDL's position names; a control left out isn't on the pad
//   a = B                           the bottom face button
//   b = A                           the right one
//   x = Y                           the left one
//   y = X                           the top one
//   leftshoulder = L
//   rightshoulder = R
//   lefttrigger = ZL
//   righttrigger = ZR
//   back = -
//   start = +
//   guide = HOME
//   leftstick = LS
//   rightstick = RS
//
// A layout with [touch] and no [labels] (a touch pad only one) has the buttons
// of [touch], so it can be drawn too. One with `pad = no` and no [touch] is only
// a drawing (a Game Boy, whose STYLE is the NES's): input_layouts_picture_for
// is the one that finds it.

#include <cstdint>
#include <string>
#include <vector>

#include "input_sdl_mapping.h"
#include "settings_file.h"

struct InputLayout
{
    std::string              id;          // "<maker>/<file name without .cfg>" ("Nintendo/snes")
    std::string              maker;       // its folder ("Nintendo")
    std::string              name;        // shown in the selector
    int32_t                  order = 100;
    std::vector<std::string> sdl_types;
    bool                     dpad = true;
    uint32_t                 sticks = 2;
    bool                     six_face = false;   // face = six: A B C below, X Y Z above (Genesis, Saturn)
    bool                     touch_only = false;  // pad = no
    bool                     drawing_only = false;   // ...and no [touch]: neither a STYLE nor a pad to map
    std::string              picture;             // picture = ...: the console it is drawn as ("" a pad)
    std::vector<SettingsFileEntry> touch;         // [touch], as it is in the file: retroui's pad_arrangement_set reads it
    std::vector<std::string> controllers;         // controllers = ...: the cores' names for it
    std::vector<std::string> cores;               // cores = ...: their short names
    std::vector<std::string> extensions;         // extensions = ...: the games it's the controller of, lowercase
    std::string              labels[INPUT_MAP_CONTROL_COUNT];   // "" = no label (d-pad, sticks) or not on the pad
};

struct InputLayouts
{
    std::vector<InputLayout> layouts;   // sorted by order, then name
};

// Reads one layout from its file's contents (replacing one with the same id).
bool input_layouts_add(InputLayouts* layouts, const char* maker, const char* model, const SettingsFile* file);

// Every <Maker>/<model>.cfg under `directory` (later directories win for the same id).
void input_layouts_load_directory(InputLayouts* layouts, const char* directory);

// The makers, in the layouts' order (each once); not those of touch_only layouts.
void input_layouts_makers(const InputLayouts* layouts, std::vector<std::string>* makers);

// GENERIC, built in: when no file defines it, so there is always one.
void input_layouts_ensure_generic(InputLayouts* layouts);

const InputLayout* input_layouts_find(const InputLayouts* layouts, const char* id);

// The first layout listing this game file extension ("sfc", lowercase, no
// dot), or nullptr.
const InputLayout* input_layouts_for_extension(const InputLayouts* layouts, const char* extension);

// The first layout listing a core's name for a controller, or nullptr (also for nullptr).
const InputLayout* input_layouts_for_controller(const InputLayouts* layouts, const char* controller);

// The first layout listing this core, or nullptr.
const InputLayout* input_layouts_for_core(const InputLayouts* layouts, const char* core);

// The same core: its short name (its file's: genesis_plus_gx, melondsds). Case,
// spaces, _ and - don't matter: "genesis plus gx" is too.
bool input_same_core(const char* a, const char* b);

// The first layout drawn as a console (its `picture`) that lists this game file
// extension, else (nullptr or "" for either: not asked) this core; or nullptr.
const InputLayout* input_layouts_picture_for(const InputLayouts* layouts, const char* extension, const char* core);

// The first layout listing this SDL type name ("ps5"...), or nullptr.
const InputLayout* input_layouts_for_type(const InputLayouts* layouts, const char* sdl_type);

// Does a pad of this layout have the control? (MAP CONTROLLER skips the rest.)
bool input_layout_has(const InputLayout* layout, InputMapControl control);
