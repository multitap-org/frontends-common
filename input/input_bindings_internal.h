#pragma once

// What the input router's files share (input_bindings.cpp, input_controllers.cpp,
// input_ports.cpp, input_remaps.cpp, input_update.cpp, input_game_layer.cpp). Frontends never include it: the
// router's API is input_bindings.h. Each function's comment is at its
// definition.

#include <cstddef>
#include <cstdint>

#include "input_bindings.h"

// A digital action counts as pressed past this (keys and buttons are 0 or 1).
constexpr float PRESSED_THRESHOLD = 0.5f;

constexpr uint32_t input_action_index(InputAction action)
{
    return static_cast<uint32_t>(action);
}

// input_bindings.cpp: the highest value of the sources (of one action).
float input_sources_value(const InputSource* sources, const InputDevice* device);
float input_binding_value(const InputBindingSet* set, const InputDevice* device, InputAction action);

// input_controllers.cpp (room for "keyboard." and any part's number)
constexpr size_t INPUT_PART_ID_SIZE = 24;
const char* input_controller_profile_id_text(const InputSystem* system, uint32_t controller, char* part_id,
                                             size_t part_id_size);

// input_ports.cpp
int32_t input_ports_join_free(InputSystem* system, uint32_t controller);
void    input_ports_seat(InputSystem* system);
void    input_ports_forget_turbos(InputSystem* system);
void    input_ports_follow_devices(InputSystem* system, InputFrame* frame);

// What input_update adds up over the controllers of one frame, per port.
struct InputFrameSums
{
    // Sticks so far, per port: the member pushing furthest wins.
    int32_t  stick_reach[INPUT_PORT_COUNT][2] = {};
    // The cursors: each port's members' motion (window pixels), and a mouse's
    // position when there is one mouse only (several share the system's).
    float    cursor_dx[INPUT_PORT_COUNT] = {};
    float    cursor_dy[INPUT_PORT_COUNT] = {};
    bool     cursor_absolute[INPUT_PORT_COUNT] = {};
    float    cursor_ax[INPUT_PORT_COUNT] = {};
    float    cursor_ay[INPUT_PORT_COUNT] = {};
    uint32_t mice = 0;                // connected mice
    float    view_width = 0.0f;       // the image's size (640 x 480 when not shown)
    float    view_height = 0.0f;
};

// input_game_layer.cpp
void input_game_layer(InputSystem* system, InputController* controller, uint32_t index, const InputDevice* device,
                      uint64_t now_ms, InputFrameSums* sums, InputFrame* frame);
