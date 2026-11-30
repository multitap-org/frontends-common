// The pixel formats a core's picture comes in: bytes per pixel (frame_pixel_format.h).

#include "frame_pixel_format.h"

uint32_t frame_pixel_bytes(FramePixelFormat format)
{
    return format == FramePixelFormat::xrgb8888 ? 4u : 2u;
}
