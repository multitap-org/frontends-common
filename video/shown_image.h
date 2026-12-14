#pragma once

// What a GUI draws to show a picture: part of a texture over a rectangle,
// with a filter. The renderer side (vk_picture.h, vk_shader_chain.h,
// vk_screen_effect.h, their GL versions, video_output.h) fills one in and knows
// no GUI; the frontend's game view widget draws it (piccolo: retroui's
// game_view_draw). Another GUI only needs a way to draw a texture.

#include <cstdint>

#include "viewport.h"

enum class ShownImageFilter
{
    nearest,
    linear,
};

struct ShownImage
{
    uint64_t texture = 0;   // the GUI's handle for the texture (ui_texture.h)
    float    x       = 0.0f;   // where, in window pixels
    float    y       = 0.0f;
    float    width   = 0.0f;
    float    height  = 0.0f;
    float    u_min   = 0.0f;   // the part of the texture shown
    float    v_min   = 0.0f;
    float    u_max   = 1.0f;
    float    v_max   = 1.0f;
    ShownImageFilter filter = ShownImageFilter::nearest;
    float    alpha   = 1.0f;   // 0..1: a view fading in or out (the views' reflow, screen_layout.h)
};

// The whole of `texture` over the viewport's rectangle, (0, 0) at (origin_x,
// origin_y), nearest: an image already the picture's size, drawn 1:1.
void shown_image_whole(uint64_t texture, const ViewportResult* viewport, float origin_x, float origin_y,
                       ShownImage* image);

// The viewport's source rectangle of a texture `capacity_width` x
// `capacity_height` big (a streaming texture bigger than the frame), with the
// viewport's filter.
void shown_image_part(uint64_t texture, const ViewportResult* viewport, uint32_t capacity_width,
                      uint32_t capacity_height, float origin_x, float origin_y, ShownImage* image);

// Cut to its left half (the texture's left half on the rectangle's): a
// compared picture over the shown one (video_output_compare_image).
void shown_image_left_half(ShownImage* image);

// The viewport's source rectangle in texture coordinates of a texture
// `capacity_width` x `capacity_height` big, as x, y, width, height (what
// the GL copy and the screen effect passes take). Not shown_image_part's
// u_max / v_max: those are (x + width) / capacity, a different float.
void shown_image_source_rect(const ViewportResult* viewport, uint32_t capacity_width, uint32_t capacity_height,
                             float rect[4]);
