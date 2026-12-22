// The player menu and the notices over the picture (port/include/port/ui.h): one RmlUi context holds their documents.
// For each picture that has something to show, the context is laid out in the picture's own pixels and recorded as
// triangles (ui_render.hpp); what shows the picture draws those. Nothing is loaded before the first thing to show, and
// nothing is laid out while there is none.
//
// The drawing with SDL_RenderGeometryRaw is Holyland's launcher's, by way of Citadel.
#include <SDL3/SDL.h>

#include <RmlUi/Core.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "key_glyphs.hpp"
#include "player_menu.hpp"
#include "ring_pictures.hpp"
#include "rows_rml.hpp"
#include "ui_frame.h"
#include "ui_pixels.hpp"
#include "ui_render.hpp"
#include "ui_ties.hpp"

extern "C" {
#include "port/notice.h"
#include "port/platform.h"
#include "port/settings.h"
#include "port/ui.h"
#include "port/window.h"
}

namespace {

// The style sheets are laid out for a picture of 1260 x 780 dp: the dp fitted to the window, never below 0.4 pixels
constexpr float LAYOUT_WIDTH_DP = 1260.0f, LAYOUT_HEIGHT_DP = 780.0f, LEAST_DP = 0.4f;

class Pictures final : public ui::ImageSource {
  public:
    bool has(const std::string &source) const override {
        return ui::is_key_glyph_source(source) || ui::is_ring_source(source);
    }
    std::optional<ui::TextureUpload> load(const std::string &source) const override {
        return ui::is_ring_source(source) ? ui::load_ring(source) : ui::load_key_glyph(source);
    }
};

class Ui {
  public:
    explicit Ui(bool hint);
    ~Ui();
    Ui(const Ui &) = delete;
    Ui &operator=(const Ui &) = delete;

    // The menu, or nullptr when it did not load (said once)
    ui::PlayerMenu *menu() { return ready_ ? &menu_ : nullptr; }
    const ui::Frame *frame(int width, int height);
    void draw_sdl(SDL_Renderer *renderer);
    void draw_pixels(uint32_t *pixels, int width, int height);

  private:
    bool notice_shows();

    ui::SystemTies system_;
    ui::AssetFiles files_;
    Pictures pictures_;
    ui::Recorder recorder_;
    bool rml_started_ = false, ready_ = false;
    Rml::Context *context_ = nullptr;
    ui::PlayerMenu menu_;
    Rml::ElementDocument *notice_ = nullptr;
    std::string notice_text_;
    bool notice_shown_ = false;

    std::unordered_map<ui::TextureId, SDL_Texture *> textures_; // draw_sdl's
    std::vector<float> xy_, uv_;
    std::vector<SDL_FColor> colours_;
    ui::PixelDrawer pixel_drawer_;
};

Ui::Ui(bool hint) {
    Rml::SetSystemInterface(&system_);
    Rml::SetFileInterface(&files_);
    recorder_.set_images(&pictures_);
    Rml::SetRenderInterface(&recorder_);
    if (!Rml::Initialise()) {
        port_log("ui: RmlUi did not start: no menu");
        return;
    }
    rml_started_ = true;
    context_ = Rml::CreateContext("ui", Rml::Vector2i(1280, 720));
    if (context_ == nullptr || !ui::load_fonts() || !menu_.load(*context_, hint)) {
        port_log("ui: the menu's files did not load: no menu");
        return;
    }
    notice_ = context_->LoadDocument("notice.rml");
    if (notice_ == nullptr) {
        port_log("ui: the notices are only logged");
    }
    ready_ = true;
}

Ui::~Ui() {
    if (rml_started_) {
        Rml::Shutdown(); // (the textures it lets go of go to the recorder: SDL's all go below)
    }
    for (auto &[id, texture] : textures_) {
        SDL_DestroyTexture(texture);
    }
}

bool Ui::notice_shows() {
    double age = 0;
    const char *text = notice_ != nullptr ? port_notice_now(port_wall_seconds(), &age) : nullptr;
    if (text != nullptr && notice_text_ != text) {
        notice_text_ = text;
        if (Rml::Element *element = notice_->GetElementById("text")) {
            std::string rml;
            ui::rml_escaped(rml, notice_text_);
            element->SetInnerRML(rml);
        }
    }
    if ((text != nullptr) != notice_shown_) {
        notice_shown_ = text != nullptr;
        if (notice_shown_) {
            notice_->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
        } else {
            notice_->Hide();
        }
    }
    if (notice_shown_) {
        notice_->PullToFront(); // (over the menu)
        notice_->SetClass("over-menu", menu_.shown());
    }
    return notice_shown_;
}

const ui::Frame *Ui::frame(int width, int height) {
    if (!ready_ || width <= 0 || height <= 0) {
        return nullptr;
    }
    const bool notice = notice_shows(), hint = menu_.update_hint();
    if (!notice && !hint && !menu_.shown()) {
        return nullptr;
    }
    const float dp =
        std::max(std::min(float(width) / LAYOUT_WIDTH_DP, float(height) / LAYOUT_HEIGHT_DP), LEAST_DP);
    recorder_.begin_frame(width, height);
    context_->SetDimensions(Rml::Vector2i(width, height));
    context_->SetDensityIndependentPixelRatio(dp);
    menu_.update(dp);
    context_->Update();
    context_->Render();
    recorder_.end_frame();
    return &recorder_.frame();
}

void Ui::draw_pixels(uint32_t *pixels, int width, int height) {
    if (const ui::Frame *f = frame(width, height)) {
        pixel_drawer_.draw(*f, pixels, width, height);
    }
}

// On SDL's renderer, in its output's pixels: the new textures made, the triangles drawn (colours and textures are
// premultiplied), the textures no longer used let go
void Ui::draw_sdl(SDL_Renderer *renderer) {
    int width = 0, height = 0;
    const ui::Frame *f = SDL_GetCurrentRenderOutputSize(renderer, &width, &height) ? frame(width, height) : nullptr;
    if (f == nullptr) {
        return;
    }
    bool good = true;
    for (const ui::TextureUpload &upload : f->uploads) {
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
    for (const ui::Draw &draw : f->draws) {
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
            highest = std::max(highest, f->indices[draw.first_index + i]);
        }
        const size_t count = size_t(highest) + 1;
        xy_.resize(count * 2);
        colours_.resize(count);
        uv_.resize(count * 2);
        for (size_t i = 0; i < count; i++) {
            const ui::Vertex &v = f->vertices[draw.vertex_offset + i];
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
                                     &f->indices[draw.first_index], int(draw.index_count), sizeof(uint32_t)) &&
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
    for (ui::TextureId id : f->releases) {
        auto found = textures_.find(id);
        if (found != textures_.end()) {
            SDL_DestroyTexture(found->second);
            textures_.erase(found);
        }
    }
}

std::unique_ptr<Ui> the_ui;
bool wanted, with_hint;

// Nothing is loaded for a picture that has nothing on it
bool may_show() {
    double age = 0;
    return the_ui != nullptr || with_hint || port_notice_now(port_wall_seconds(), &age) != nullptr;
}

// Loaded when first needed
Ui *ui_now() {
    if (the_ui == nullptr && wanted) {
        the_ui = std::make_unique<Ui>(with_hint);
    }
    return the_ui.get();
}

ui::PlayerMenu *menu_now() {
    Ui *u = ui_now();
    return u != nullptr ? u->menu() : nullptr;
}

} // namespace

extern "C" void port_ui_init(int hint) {
    wanted = true;
    with_hint = hint != 0;
}

extern "C" void port_ui_shutdown(void) {
    wanted = false;
    the_ui.reset();
}

extern "C" int port_ui_event(const void *sdl_event) {
    ui::PlayerMenu *menu = menu_now();
    return menu != nullptr && menu->event(*static_cast<const SDL_Event *>(sdl_event));
}

extern "C" void port_ui_toggle(void) {
    if (ui::PlayerMenu *menu = menu_now()) {
        menu->toggle();
    }
}

extern "C" int port_ui_is_open(void) {
    return the_ui != nullptr && the_ui->menu() != nullptr && the_ui->menu()->shown();
}

extern "C" int port_ui_holds_game(void) {
    return port_ui_is_open() && port_setting(SETTING_PAUSE_WHEN_OPEN) != 0;
}

extern "C" int port_ui_input(const char *name) {
    ui::PlayerMenu *menu = menu_now();
    return menu != nullptr && menu->input(name, true);
}

extern "C" int port_ui_input_known(const char *name) {
    static ui::PlayerMenu none; // (its documents are not needed for the names)
    return none.input(name, false);
}

extern "C" const void *port_ui_frame(int width, int height) {
    Ui *u = may_show() ? ui_now() : nullptr;
    return u != nullptr ? u->frame(width, height) : nullptr;
}

extern "C" const void *port_ui_window_frame(void) {
    int width = 0, height = 0;
    auto *window = static_cast<SDL_Window *>(port_window_handle());
    if (window == nullptr || !SDL_GetWindowSizeInPixels(window, &width, &height)) {
        return nullptr;
    }
    return port_ui_frame(width, height);
}

extern "C" void port_ui_draw_sdl(void *sdl_renderer) {
    if (Ui *u = may_show() ? ui_now() : nullptr) {
        u->draw_sdl(static_cast<SDL_Renderer *>(sdl_renderer));
    }
}

extern "C" void port_ui_draw_pixels(uint32_t *pixels, int width, int height) {
    if (Ui *u = may_show() ? ui_now() : nullptr) {
        u->draw_pixels(pixels, width, height);
    }
}
