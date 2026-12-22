/* A movie's picture shown by the native renderer (port/include/port/native.h). */
#include "port/native.h"
#include "port/native_draw.h"
#include "port/platform.h"
#include "render.h"

void port_native_movie_picture(const uint32_t *rgba, int width, int height) {
    RenderFrameInfo black = {0};
    RenderStyle2d style = {0};
    RenderPoint2d corners[2] = {{0, 0, 0, 0, 1, {128, 128, 128, 128}},
                                {RENDER_SCREEN_W, RENDER_SCREEN_H, 1, 1, 1, {128, 128, 128, 128}}};

    native_frame_end(); /* (one the game began before it called the player) */
    black.at = port_step_due();
    render_frame_begin(&black);
    style.texture = render_texture_picture(rgba, width, height);
    style.clamp_texture = true;
    style.smooth = true;
    style.blend = RENDER_OPAQUE;
    style.tag = "movie";
    render_sprite(&style, corners);
    render_frame_end();
}
