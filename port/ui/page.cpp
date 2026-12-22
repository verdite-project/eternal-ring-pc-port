// A page outside the game and its window (page.hpp)
#include "page.hpp"

#include <RmlUi/Core.h>

#include <cmath>
#include <map>
#include <optional>
#include <vector>

#include "key_glyphs.hpp"
#include "pad_glyphs.hpp"
#include "ring_pictures.hpp"
#include "rows_rml.hpp"
#include "ui_render.hpp"
#include "ui_sdl.hpp"
#include "ui_ties.hpp"

namespace ui {

struct Page::State {
    SystemTies system;
    AssetFiles files;
    MenuPictures pictures;
    Recorder recorder;
    bool started = false;
    Rml::Context *context = nullptr;
    Rml::ElementDocument *document = nullptr;
    std::vector<std::string> buttons;
    int focus = 0;
    std::optional<PadFamily> pad; // a controller was used last
    std::map<std::string, std::string> shown;
    std::string scroll_to_end;

    void part(const std::string &id, const std::string &now) {
        Rml::Element *element = document->GetElementById(id);
        if (element != nullptr && (shown.count(id) == 0 || shown[id] != now)) {
            shown[id] = now;
            element->SetInnerRML(now);
        }
    }
    int button_under_mouse() const {
        for (Rml::Element *e = context->GetHoverElement(); e != nullptr; e = e->GetParentNode()) {
            for (size_t b = 0; b < buttons.size(); b++) {
                if (e->GetId() == buttons[b]) {
                    return int(b);
                }
            }
        }
        return NOTHING;
    }
    void move(int by) {
        const int to = focus + by;
        focus = to < 0 || to >= int(buttons.size()) ? focus : to;
    }
    std::string prompts() const {
        auto prompt = [](const std::string &keys, const char *words) {
            return "<prompt>" + keys + "<words>" + words + "</words></prompt>";
        };
        if (pad) {
            return prompt(pad_glyph_rml(*pad, PadButton::dpad_vertical), "Move") +
                   prompt(pad_glyph_rml(*pad, PadButton::south), "Choose");
        }
        return prompt(key_glyph_rml("Up") + key_glyph_rml("Down"), "Move") + prompt(key_glyph_rml("Return"), "Choose");
    }
    int key(const SDL_KeyboardEvent &event) {
        pad.reset();
        switch (event.scancode) {
        case SDL_SCANCODE_UP:
        case SDL_SCANCODE_W:
            move(-1);
            break;
        case SDL_SCANCODE_DOWN:
        case SDL_SCANCODE_S:
            move(1);
            break;
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER:
        case SDL_SCANCODE_SPACE:
            return event.repeat ? NOTHING : focus;
        default:
            break;
        }
        return NOTHING;
    }
    int pad_button(const SDL_GamepadButtonEvent &event) {
        pad = pad_family(SDL_GetGamepadTypeForID(event.which));
        switch (event.button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP:
            move(-1);
            break;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
            move(1);
            break;
        case SDL_GAMEPAD_BUTTON_SOUTH:
            return focus;
        default:
            break;
        }
        return NOTHING;
    }
    int mouse(const SDL_Event &event) {
        const bool click = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        SDL_Window *window = SDL_GetWindowFromID(click ? event.button.windowID : event.motion.windowID);
        const float density = window != nullptr ? SDL_GetWindowPixelDensity(window) : 1.0f;
        const float x = (click ? event.button.x : event.motion.x) * density;
        const float y = (click ? event.button.y : event.motion.y) * density;
        context->ProcessMouseMove(int(x), int(y), 0);
        const int button = button_under_mouse();
        if (button >= 0) {
            focus = button;
        }
        return click && event.button.button == SDL_BUTTON_LEFT ? button : NOTHING;
    }
};

Page::Page(const char *document, std::initializer_list<const char *> buttons) : state_(std::make_unique<State>()) {
    State &s = *state_;
    s.buttons.assign(buttons.begin(), buttons.end());
    Rml::SetSystemInterface(&s.system);
    Rml::SetFileInterface(&s.files);
    s.recorder.set_images(&s.pictures);
    Rml::SetRenderInterface(&s.recorder);
    s.started = Rml::Initialise();
    s.context = s.started ? Rml::CreateContext("page", Rml::Vector2i(1280, 720)) : nullptr;
    if (s.context != nullptr && load_fonts()) {
        s.document = s.context->LoadDocument(document);
    }
    if (s.document != nullptr) {
        s.document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
    }
}

Page::~Page() {
    if (state_->started) {
        Rml::Shutdown();
    }
}

bool Page::ready() const { return state_->document != nullptr; }

int Page::event(const SDL_Event &event) {
    switch (event.type) {
    case SDL_EVENT_QUIT:
        return CLOSED;
    case SDL_EVENT_KEY_DOWN:
        return state_->key(event.key);
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        return state_->pad_button(event.gbutton);
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        return state_->mouse(event);
    case SDL_EVENT_MOUSE_WHEEL:
        state_->scroll_to_end.clear();
        state_->context->ProcessMouseWheel(Rml::Vector2f(0.0f, -event.wheel.y), 0);
        break;
    default:
        break;
    }
    return NOTHING;
}

void Page::set_text(const char *id, const std::string &text) {
    std::string rml;
    rml_escaped(rml, text);
    state_->part(id, rml);
}

void Page::set_rml(const char *id, const std::string &rml) { state_->part(id, rml); }

void Page::scroll_to_end(const char *id) { state_->scroll_to_end = id; }

const Frame *Page::frame(int width, int height) {
    State &s = *state_;
    const float dp = dp_for(width, height);
    if (Rml::Element *emblem = s.document->GetElementById("emblem")) {
        const float side = emblem->GetProperty<float>("width"); // (in dp)
        s.part("emblem", "<img src=\"" + ring_source("title", true, int(std::lround(side * dp))) + "\"/>");
    }
    s.part("prompts", s.prompts());
    for (size_t b = 0; b < s.buttons.size(); b++) {
        if (Rml::Element *element = s.document->GetElementById(s.buttons[b])) {
            element->SetClass("focused", int(b) == s.focus);
        }
    }
    s.recorder.begin_frame(width, height);
    s.context->SetDimensions(Rml::Vector2i(width, height));
    s.context->SetDensityIndependentPixelRatio(dp);
    s.context->Update();
    if (Rml::Element *element = s.scroll_to_end.empty() ? nullptr : s.document->GetElementById(s.scroll_to_end)) {
        element->SetScrollTop(element->GetScrollHeight());
        s.context->Update();
    }
    s.context->Render();
    s.recorder.end_frame();
    return &s.recorder.frame();
}

PageWindow::PageWindow() {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        return;
    }
    started_ = true;
    window_ = SDL_CreateWindow("Eternal Ring", 1120, 700, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    renderer_ = window_ != nullptr ? SDL_CreateRenderer(window_, nullptr) : nullptr;
    if (renderer_ != nullptr) {
        SDL_SetRenderVSync(renderer_, 1);
        drawer_ = std::make_unique<SdlDrawer>();
    }
}

PageWindow::~PageWindow() {
    drawer_.reset();
    if (renderer_ != nullptr) {
        SDL_DestroyRenderer(renderer_);
    }
    if (window_ != nullptr) {
        SDL_DestroyWindow(window_);
    }
    if (started_) {
        SDL_Quit();
    }
}

void PageWindow::show(Page &page) {
    int width = 0, height = 0;
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);
    if (SDL_GetCurrentRenderOutputSize(renderer_, &width, &height) && width > 0 && height > 0) {
        drawer_->draw(*page.frame(width, height), renderer_);
    }
    SDL_RenderPresent(renderer_);
}

} // namespace ui
