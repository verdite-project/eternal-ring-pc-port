// The menu's triangles by SDL's renderer (ui_sdl.hpp). From Holyland's launcher, by way of Citadel.
#include "ui_sdl.hpp"

#include <algorithm>

#include "key_glyphs.hpp"
#include "ring_pictures.hpp"

extern "C" {
#include "port/platform.h"
}

namespace ui {

float dp_for(int width, int height) {
    constexpr float WIDTH_DP = 1260.0f, HEIGHT_DP = 780.0f, LEAST = 0.4f;
    return std::max(std::min(float(width) / WIDTH_DP, float(height) / HEIGHT_DP), LEAST);
}

bool MenuPictures::has(const std::string &source) const {
    return is_key_glyph_source(source) || is_ring_source(source);
}

std::optional<TextureUpload> MenuPictures::load(const std::string &source) const {
    return is_ring_source(source) ? load_ring(source) : load_key_glyph(source);
}

SdlDrawer::~SdlDrawer() {
    for (auto &[id, texture] : textures_) {
        SDL_DestroyTexture(texture);
    }
}

// The new textures made, the triangles drawn (colours and textures are
// premultiplied), the textures no longer used let go
void SdlDrawer::draw(const Frame &frame, SDL_Renderer *renderer) {
    bool good = true;
    for (const TextureUpload &upload : frame.uploads) {
        SDL_Texture *texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC,
                                                 upload.width, upload.height);
        if (texture == nullptr || !SDL_UpdateTexture(texture, nullptr, upload.rgba.data(), upload.width * 4) ||
            !SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND_PREMULTIPLIED) ||
            !SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR)) {
            good = false;
            SDL_DestroyTexture(texture);
            continue;
        }
        textures_[upload.id] = texture;
    }
    good = SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND_PREMULTIPLIED) && good;
    for (const Draw &draw : frame.draws) {
        SDL_Texture *texture = nullptr;
        if (draw.texture != 0) {
            auto found = textures_.find(draw.texture);
            if (found == textures_.end()) {
                continue;
            }
            texture = found->second;
        }
        // the draw's vertices: those its indices reach, from vertex_offset
        uint32_t highest = 0;
        for (uint32_t i = 0; i < draw.index_count; i++) {
            highest = std::max(highest, frame.indices[draw.first_index + i]);
        }
        const size_t count = size_t(highest) + 1;
        xy_.resize(count * 2);
        colours_.resize(count);
        uv_.resize(count * 2);
        for (size_t i = 0; i < count; i++) {
            const Vertex &v = frame.vertices[draw.vertex_offset + i];
            xy_[i * 2] = v.x + draw.translate_x;
            xy_[i * 2 + 1] = v.y + draw.translate_y;
            colours_[i] = SDL_FColor{float(v.r) / 255.0f, float(v.g) / 255.0f, float(v.b) / 255.0f, float(v.a) / 255.0f};
            uv_[i * 2] = v.u;
            uv_[i * 2 + 1] = v.v;
        }
        const SDL_Rect clip{draw.clip.x, draw.clip.y, draw.clip.width, draw.clip.height};
        good = SDL_SetRenderClipRect(renderer, draw.clipped ? &clip : nullptr) &&
               SDL_RenderGeometryRaw(renderer, texture, xy_.data(), sizeof(float) * 2, colours_.data(),
                                     sizeof(SDL_FColor), uv_.data(), sizeof(float) * 2, int(count),
                                     &frame.indices[draw.first_index], int(draw.index_count), sizeof(uint32_t)) &&
               good;
    }
    good = SDL_SetRenderClipRect(renderer, nullptr) && good;
    good = SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE) && good;
    if (!good) {
        static bool said;
        if (!said) {
            said = true;
            port_log("ui: SDL did not draw all of the menu: %s", SDL_GetError());
        }
    }
    for (TextureId id : frame.releases) {
        auto found = textures_.find(id);
        if (found != textures_.end()) {
            SDL_DestroyTexture(found->second);
            textures_.erase(found);
        }
    }
}

} // namespace ui
