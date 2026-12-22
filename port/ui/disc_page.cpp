// The first start's page and its window (disc_page.hpp, port/include/port/disc_page.h): it asks for the disc image, by
// the system's file chooser or a file dropped on it, and does not end before it has the right one or is closed.
#include "disc_page.hpp"

#include <SDL3/SDL.h>

#include <cstdio>
#include <mutex>
#include <optional>

#include "page.hpp"

extern "C" {
#include "port/disc_check.h"
#include "port/disc_page.h"
#include "port/platform.h"
}

namespace ui {

DiscPage::DiscPage(const std::string &problem) : page_("disc.rml", {"choose", "quit"}) {
    if (ready()) {
        say(problem);
    }
}

void DiscPage::say(const std::string &problem) { page_.set_text("problem", problem); }

bool DiscPage::take(const std::string &path) {
    const char *why = port_disc_check(path.c_str());
    if (why != nullptr) {
        port_log("disc: %s: %s", path.c_str(), why);
        say(why);
    }
    return why == nullptr;
}

DiscPage::Wants DiscPage::event(const SDL_Event &event) {
    switch (page_.event(event)) {
    case 0:
        return Wants::chooser;
    case 1:
    case Page::CLOSED:
        return Wants::quit;
    default:
        return Wants::nothing;
    }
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
std::optional<std::string> ask(DiscPage &page, PageWindow &window) {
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
                        show_chooser(window.window());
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
        window.show(page.page());
    }
}

} // namespace

} // namespace ui

extern "C" int port_disc_page(const char *why, char *path, size_t size) {
    ui::PageWindow window;
    if (!window.ready()) {
        port_log("disc: no window to ask for it in: %s", SDL_GetError());
        return -1;
    }
    ui::DiscPage page(why != nullptr ? why : "");
    if (!page.ready()) {
        return -1;
    }
    const std::optional<std::string> file = ui::ask(page, window);
    if (!file || file->size() >= size) {
        return 0;
    }
    std::snprintf(path, size, "%s", file->c_str());
    return 1;
}
