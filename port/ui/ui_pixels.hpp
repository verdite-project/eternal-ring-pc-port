// The menu's triangles drawn on the CPU, for pictures made without a window or a GPU (port_ui_draw_pixels). Colours are
// premultiplied and textures are smoothed, as SDL's renderer and the native one draw them.
#pragma once

#include <cstdint>
#include <unordered_map>

#include "ui_frame.h"

namespace ui {

class PixelDrawer {
  public:
    // over pixels (RGBA, rows from the top), whose size is the frame's
    void draw(const Frame &frame, uint32_t *pixels, int width, int height);

  private:
    std::unordered_map<TextureId, TextureUpload> textures_;
};

} // namespace ui
