// The player menu and the notices over the picture (port/include/port/ui.h): one RmlUi context holds their documents.
// For each picture that has something to show, the context is laid out in the picture's own pixels and recorded as
// triangles (ui_render.hpp); what shows the picture draws those. Nothing is loaded before the first thing to show, and
// nothing is laid out while there is none.
#include <SDL3/SDL.h>

#include <RmlUi/Core.h>

#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "player_menu.hpp"
#include "rows_rml.hpp"
#include "ui_frame.h"
#include "ui_pixels.hpp"
#include "ui_render.hpp"
#include "ui_sdl.hpp"
#include "ui_ties.hpp"

extern "C" {
#include "port/fps.h"
#include "port/native.h"
#include "port/notice.h"
#include "port/platform.h"
#include "port/settings.h"
#include "port/ui.h"
#include "port/window.h"
}

namespace {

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
    void place_notice(float dp);
    bool fps_shows(bool hint, int width, int height);

    ui::SystemTies system_;
    ui::AssetFiles files_;
    ui::MenuPictures pictures_;
    ui::Recorder recorder_;
    bool rml_started_ = false, ready_ = false;
    Rml::Context *context_ = nullptr;
    ui::PlayerMenu menu_;
    Rml::ElementDocument *notice_ = nullptr;
    std::string notice_text_;
    bool notice_shown_ = false;
    int notice_top_ = -1; // in pixels, while the menu is open; -1: the style sheet's place
    Rml::ElementDocument *fps_ = nullptr;
    std::string fps_text_;
    bool fps_shown_ = false;
    int fps_in_ = 0;

    ui::SdlDrawer sdl_drawer_;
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
    fps_ = context_->LoadDocument("fps.rml");
    ready_ = true;
}

Ui::~Ui() {
    if (rml_started_) {
        Rml::Shutdown();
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
    }
    return notice_shown_;
}

// Over the open menu: in the free space above it where the notice fits, else in it, just above the line of keys. By the
// layout as it is, so the menu's is done before this.
void Ui::place_notice(float dp) {
    Rml::Element *box = notice_->GetElementById("box");
    int menu_top = 0, keys_top = 0, top = -1;
    if (box == nullptr) {
        return;
    }
    if (menu_.place(menu_top, keys_top)) {
        const int high = int(std::ceil(box->GetOffsetHeight())), gap = int(std::ceil(6 * dp));
        top = menu_top >= high + 2 * gap ? (menu_top - high) / 2 : keys_top - high - gap;
    }
    if (top == notice_top_) {
        return;
    }
    notice_top_ = top;
    if (top >= 0) {
        box->SetProperty("top", std::to_string(top) + "px");
    } else {
        box->RemoveProperty("top");
    }
    context_->Update();
}

bool Ui::fps_shows(bool hint, int width, int height) {
    const bool show = fps_ != nullptr && port_setting(SETTING_SHOW_FPS) != 0;
    if (show) {
        std::string text = std::to_string(port_fps(port_wall_seconds()));
        if (text != fps_text_) {
            if (Rml::Element *element = fps_->GetElementById("fps")) {
                element->SetInnerRML(text);
            }
            fps_text_ = std::move(text);
        }
        fps_->SetClass("under-hint", hint);
        const int in = port_native_hud_side(width, height); // (with the HUD)
        if (in != fps_in_) {
            if (Rml::Element *element = fps_->GetElementById("fps")) {
                element->SetProperty("margin-right", std::to_string(in) + "px");
            }
            fps_in_ = in;
        }
    }
    if (show != fps_shown_) {
        fps_shown_ = show;
        if (show) {
            fps_->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
        } else {
            fps_->Hide();
        }
    }
    if (show) {
        fps_->PullToFront(); // (over the menu: its row turns it on)
    }
    return show;
}

const ui::Frame *Ui::frame(int width, int height) {
    if (!ready_ || width <= 0 || height <= 0) {
        return nullptr;
    }
    const bool notice = notice_shows(), hint = menu_.update_hint();
    const bool fps = fps_shows(hint, width, height);
    if (!notice && !hint && !fps && !menu_.shown()) {
        return nullptr;
    }
    const float dp = ui::dp_for(width, height);
    recorder_.begin_frame(width, height);
    if (context_->GetDimensions() != Rml::Vector2i(width, height)) {
        menu_.resized();
        context_->SetDimensions(Rml::Vector2i(width, height));
    }
    context_->SetDensityIndependentPixelRatio(dp);
    menu_.update(dp);
    context_->Update();
    if (menu_.shown()) {
        // (RmlUi asks what is under the pointer before it lays the page out: what was written just now had no place yet,
        // and the wrong thing was lit for a picture)
        context_->Update();
        menu_.laid_out();
    }
    if (notice) {
        place_notice(dp);
    }
    context_->Render();
    recorder_.end_frame();
    return &recorder_.frame();
}

void Ui::draw_pixels(uint32_t *pixels, int width, int height) {
    if (const ui::Frame *f = frame(width, height)) {
        pixel_drawer_.draw(*f, pixels, width, height);
    }
}

void Ui::draw_sdl(SDL_Renderer *renderer) {
    int width = 0, height = 0;
    if (SDL_GetCurrentRenderOutputSize(renderer, &width, &height)) {
        if (const ui::Frame *f = frame(width, height)) {
            sdl_drawer_.draw(*f, renderer);
        }
    }
}

std::unique_ptr<Ui> the_ui;
bool wanted, with_hint;
bool opened_to_hold; // by port_ui_hold_at

// Nothing is loaded for a picture that has nothing on it
bool may_show() {
    double age = 0;
    return the_ui != nullptr || with_hint || port_setting(SETTING_SHOW_FPS) != 0 ||
           port_notice_now(port_wall_seconds(), &age) != nullptr;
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

extern "C" void port_ui_textures_lost(void) {
    if (the_ui != nullptr) {
        Rml::ReleaseTextures();
        Rml::ReleaseFontResources();
    }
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
    opened_to_hold = opened_to_hold && port_ui_is_open(); // (until it is closed)
    return port_ui_is_open() && (opened_to_hold || port_setting(SETTING_PAUSE_WHEN_OPEN) != 0);
}

extern "C" void port_ui_hold_at(const char *page) {
    if (port_ui_input((std::string("page.") + page).c_str())) {
        opened_to_hold = true;
    }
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
