// The first start's page and its window (disc_page.hpp, port/include/port/disc_page.h): it asks for the disc image, by
// the system's file chooser or a file dropped on it, and does not end before it has the right one or is closed.
#include "disc_page.hpp"

#include <SDL3/SDL.h>

#include <RmlUi/Core.h>

#include <cmath>
#include <cstdio>
#include <mutex>
#include <optional>

#include "key_glyphs.hpp"
#include "pad_glyphs.hpp"
#include "ring_pictures.hpp"
#include "rows_rml.hpp"
#include "ui_render.hpp"
#include "ui_sdl.hpp"
#include "ui_ties.hpp"

extern "C" {
#include "port/disc_check.h"
#include "port/disc_page.h"
#include "port/platform.h"
}

namespace ui {

namespace {
constexpr float EMBLEM_DP = 200; // its side in disc.rcss
constexpr const char *buttons[] = {"choose", "quit"};
} // namespace

struct DiscPage::State {
    SystemTies system;
    AssetFiles files;
    MenuPictures pictures;
    Recorder recorder;
    bool started = false;
    Rml::Context *context = nullptr;
    Rml::ElementDocument *document = nullptr;
    int focus = 0;
    std::optional<PadFamily> pad; // a controller was used last
    std::string problem, shown_emblem, shown_problem, shown_prompts;

    void part(const char *id, std::string &shown, const std::string &now) {
        Rml::Element *element = document->GetElementById(id);
        if (element != nullptr && shown != now) {
            shown = now;
            element->SetInnerRML(now);
        }
    }
    int button_under_mouse() const {
        for (Rml::Element *e = context->GetHoverElement(); e != nullptr; e = e->GetParentNode()) {
            for (int b = 0; b < 2; b++) {
                if (e->GetId() == buttons[b]) {
                    return b;
                }
            }
        }
        return -1;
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
};

DiscPage::DiscPage(const std::string &problem) : state_(std::make_unique<State>()) {
    State &s = *state_;
    s.problem = problem;
    Rml::SetSystemInterface(&s.system);
    Rml::SetFileInterface(&s.files);
    s.recorder.set_images(&s.pictures);
    Rml::SetRenderInterface(&s.recorder);
    s.started = Rml::Initialise();
    s.context = s.started ? Rml::CreateContext("disc", Rml::Vector2i(1280, 720)) : nullptr;
    if (s.context != nullptr && load_fonts()) {
        s.document = s.context->LoadDocument("disc.rml");
    }
    if (s.document != nullptr) {
        s.document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
    }
}

DiscPage::~DiscPage() {
    if (state_->started) {
        Rml::Shutdown();
    }
}

bool DiscPage::ready() const { return state_->document != nullptr; }

void DiscPage::say(const std::string &problem) { state_->problem = problem; }

bool DiscPage::take(const std::string &path) {
    const char *why = port_disc_check(path.c_str());
    if (why != nullptr) {
        port_log("disc: %s: %s", path.c_str(), why);
        say(why);
    }
    return why == nullptr;
}

DiscPage::Wants DiscPage::event(const SDL_Event &event) {
    State &s = *state_;
    auto pressed = [&s] { return s.focus == 0 ? Wants::chooser : Wants::quit; };
    switch (event.type) {
    case SDL_EVENT_QUIT:
        return Wants::quit;
    case SDL_EVENT_KEY_DOWN:
        s.pad.reset();
        switch (event.key.scancode) {
        case SDL_SCANCODE_UP:
        case SDL_SCANCODE_W:
            s.focus = 0;
            break;
        case SDL_SCANCODE_DOWN:
        case SDL_SCANCODE_S:
            s.focus = 1;
            break;
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER:
        case SDL_SCANCODE_SPACE:
            return event.key.repeat ? Wants::nothing : pressed();
        default:
            break;
        }
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        s.pad = pad_family(SDL_GetGamepadTypeForID(event.gbutton.which));
        switch (event.gbutton.button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP:
            s.focus = 0;
            break;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
            s.focus = 1;
            break;
        case SDL_GAMEPAD_BUTTON_SOUTH:
            return pressed();
        default:
            break;
        }
        break;
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
        const bool click = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
        SDL_Window *window = SDL_GetWindowFromID(click ? event.button.windowID : event.motion.windowID);
        const float density = window != nullptr ? SDL_GetWindowPixelDensity(window) : 1.0f;
        const float x = (click ? event.button.x : event.motion.x) * density;
        const float y = (click ? event.button.y : event.motion.y) * density;
        s.context->ProcessMouseMove(int(x), int(y), 0);
        const int button = s.button_under_mouse();
        if (button >= 0) {
            s.focus = button;
            if (click && event.button.button == SDL_BUTTON_LEFT) {
                return pressed();
            }
        }
        break;
    }
    default:
        break;
    }
    return Wants::nothing;
}

const Frame *DiscPage::frame(int width, int height) {
    State &s = *state_;
    const float dp = dp_for(width, height);
    std::string problem;
    rml_escaped(problem, s.problem);
    s.part("emblem", s.shown_emblem,
           "<img src=\"" + ring_source("title", true, int(std::lround(EMBLEM_DP * dp))) + "\"/>");
    s.part("problem", s.shown_problem, problem);
    s.part("prompts", s.shown_prompts, s.prompts());
    for (int b = 0; b < 2; b++) {
        if (Rml::Element *element = s.document->GetElementById(buttons[b])) {
            element->SetClass("focused", b == s.focus);
        }
    }
    s.recorder.begin_frame(width, height);
    s.context->SetDimensions(Rml::Vector2i(width, height));
    s.context->SetDensityIndependentPixelRatio(dp);
    s.context->Update();
    s.context->Render();
    s.recorder.end_frame();
    return &s.recorder.frame();
}

namespace {

// The file chooser's answer: SDL may give it on another thread, and after the page is gone
struct Answer {
    std::mutex mutex;
    bool open = false, failed = false;
    std::optional<std::string> file;
};
Answer answer;

void SDLCALL chosen(void *, const char *const *files, int) {
    std::lock_guard<std::mutex> lock(answer.mutex);
    answer.open = false;
    if (files == nullptr) {
        answer.failed = true;
    } else if (files[0] != nullptr) {
        answer.file = files[0];
    }
}

void show_chooser(SDL_Window *window) {
    static const SDL_DialogFileFilter filters[] = {{"Disc images", "iso;chd"}, {"All files", "*"}};
    {
        std::lock_guard<std::mutex> lock(answer.mutex);
        if (answer.open) {
            return;
        }
        answer.open = true;
    }
    SDL_ShowOpenFileDialog(chosen, nullptr, window, filters, 2, nullptr, false);
}

// The page's window until it has the disc (its path) or is closed (none)
std::optional<std::string> ask(DiscPage &page, SDL_Window *window, SDL_Renderer *renderer) {
    SdlDrawer drawer;
    for (;;) {
        SDL_Event event;
        std::optional<std::string> file;
        if (SDL_WaitEventTimeout(&event, 30)) {
            do {
                if (event.type == SDL_EVENT_DROP_FILE && event.drop.data != nullptr) {
                    file = event.drop.data;
                } else if (event.type == SDL_EVENT_GAMEPAD_ADDED) {
                    SDL_OpenGamepad(event.gdevice.which);
                } else {
                    switch (page.event(event)) {
                    case DiscPage::Wants::quit:
                        return std::nullopt;
                    case DiscPage::Wants::chooser:
                        show_chooser(window);
                        break;
                    case DiscPage::Wants::nothing:
                        break;
                    }
                }
            } while (SDL_PollEvent(&event));
        }
        {
            std::lock_guard<std::mutex> lock(answer.mutex);
            if (answer.file) {
                file = answer.file;
                answer.file.reset();
            }
            if (answer.failed) {
                answer.failed = false;
                page.say("This system has no file chooser: drop the file on this window.");
            }
        }
        if (file && page.take(*file)) {
            return file;
        }
        int width = 0, height = 0;
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        if (SDL_GetCurrentRenderOutputSize(renderer, &width, &height) && width > 0 && height > 0) {
            drawer.draw(*page.frame(width, height), renderer);
        }
        SDL_RenderPresent(renderer);
    }
}

} // namespace

} // namespace ui

extern "C" int port_disc_page(const char *why, char *path, size_t size) {
    int result = -1;
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        port_log("disc: no window to ask for it in: %s", SDL_GetError());
        return -1;
    }
    SDL_Window *window =
        SDL_CreateWindow("Eternal Ring", 1120, 700, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    SDL_Renderer *renderer = window != nullptr ? SDL_CreateRenderer(window, nullptr) : nullptr;
    if (renderer != nullptr) {
        SDL_SetRenderVSync(renderer, 1);
        ui::DiscPage page(why != nullptr ? why : "");
        if (page.ready()) {
            const std::optional<std::string> file = ui::ask(page, window, renderer);
            result = 0;
            if (file && file->size() < size) {
                std::snprintf(path, size, "%s", file->c_str());
                result = 1;
            }
        }
    } else {
        port_log("disc: no window to ask for it in: %s", SDL_GetError());
    }
    if (renderer != nullptr) {
        SDL_DestroyRenderer(renderer);
    }
    if (window != nullptr) {
        SDL_DestroyWindow(window);
    }
    SDL_Quit();
    return result;
}
