// What the menu and the first start's page (disc_page.cpp) share: their pictures, their size, and their triangles drawn
// by SDL's renderer.
#pragma once

#include <SDL3/SDL.h>

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "ui_frame.h"
#include "ui_render.hpp"

namespace ui {

// The style sheets are laid out for a picture of 1260 x 780 dp: the pixels of a dp in one of that size, 0.4 at least
float dp_for(int width, int height);

// The keys' pictures and the rings
class MenuPictures final : public ImageSource {
  public:
    bool has(const std::string &source) const override;
    std::optional<TextureUpload> load(const std::string &source) const override;
};

class SdlDrawer {
  public:
    SdlDrawer() = default;
    ~SdlDrawer(); // (before its renderer goes)
    SdlDrawer(const SdlDrawer &) = delete;
    SdlDrawer &operator=(const SdlDrawer &) = delete;

    // Over what the renderer has drawn, in its output's pixels
    void draw(const Frame &frame, SDL_Renderer *renderer);

  private:
    std::unordered_map<TextureId, SDL_Texture *> textures_;
    std::vector<float> xy_, uv_;
    std::vector<SDL_FColor> colours_;
};

} // namespace ui
