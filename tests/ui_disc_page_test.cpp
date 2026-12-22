// The first start's page (port/ui/disc_page.hpp): its keys, what it says of a file that is no disc, and its window on
// SDL's dummy video driver, closed and given a file. Arguments: a folder for its pictures, and sizes
// (1280x720 ...); or --disc and the player's own disc
#include <SDL3/SDL.h>

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "disc_page.hpp"
#include "ui_pixels.hpp"

extern "C" {
#include "port/disc_page.h"
#include "port/platform.h"
#include "port/png.h"
}

namespace {

int failures;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

using Wants = ui::DiscPage::Wants;

SDL_Event key(SDL_Scancode code) {
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.scancode = code;
    event.key.down = true;
    return event;
}

void page(int argc, char **argv) {
    ui::DiscPage page("");
    CHECK(page.ready());
    ui::PixelDrawer drawer; // (it gets every frame: each brings only its new textures)
    std::vector<uint32_t> first(1280 * 720);
    const ui::Frame *frame = page.frame(1280, 720);
    CHECK(frame->draws.size() > 5);
    drawer.draw(*frame, first.data(), 1280, 720);
    CHECK(page.event(key(SDL_SCANCODE_RETURN)) == Wants::chooser);
    CHECK(page.event(key(SDL_SCANCODE_DOWN)) == Wants::nothing);
    CHECK(page.event(key(SDL_SCANCODE_RETURN)) == Wants::quit);
    page.event(key(SDL_SCANCODE_UP));
    CHECK(!page.take("no such file.iso"));

    SDL_Event click{};
    click.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    click.button.button = SDL_BUTTON_LEFT;
    click.button.x = 10;
    click.button.y = 10;
    CHECK(page.event(click) == Wants::nothing);
    int on_chooser = 0, on_quit = 0; // (down the middle, both buttons are met, the chooser first)
    for (int y = 0; y < 720; y += 4) {
        click.button.x = 640;
        click.button.y = float(y);
        const Wants wants = page.event(click);
        on_chooser += wants == Wants::chooser;
        on_quit += wants == Wants::quit;
        CHECK(wants != Wants::chooser || on_quit == 0);
    }
    CHECK(on_chooser > 5 && on_quit > 5);
    page.event(key(SDL_SCANCODE_UP));

    for (int i = 2; i < argc; i++) {
        int width = 0, height = 0;
        if (std::sscanf(argv[i], "%dx%d", &width, &height) == 2) {
            std::vector<uint32_t> pixels(size_t(width) * size_t(height), 0xFF000000u);
            drawer.draw(*page.frame(width, height), pixels.data(), width, height);
            const std::string path = std::string(argv[1]) + "/disc_" + argv[i] + ".png";
            CHECK(port_png_write(path.c_str(), pixels.data(), uint32_t(width), uint32_t(height)));
        }
    }
}

void window() {
    char path[64] = "";
    SDL_Event event{};
    CHECK(SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE));
    CHECK(SDL_Init(SDL_INIT_VIDEO)); // (kept up, so that the events below are still there when the page starts)
    event.type = SDL_EVENT_DROP_FILE;
    event.drop.data = "no such file.iso";
    CHECK(SDL_PushEvent(&event));
    event = SDL_Event{};
    event.type = SDL_EVENT_QUIT;
    CHECK(SDL_PushEvent(&event));
    CHECK(port_disc_page(nullptr, path, sizeof(path)) == 0 && path[0] == 0);
}

} // namespace

// (the program's own, main_host.c)
extern "C" PortOptions port_options;
PortOptions port_options;
extern "C" void port_log(const char *, ...) {}

int main(int argc, char **argv) {
    if (argc == 3 && std::string(argv[1]) == "--disc") { // the player's: dropped on the window, it is taken
        char path[1024] = "";
        SDL_Event event{};
        CHECK(SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE) && SDL_Init(SDL_INIT_VIDEO));
        event.type = SDL_EVENT_DROP_FILE;
        event.drop.data = argv[2];
        CHECK(SDL_PushEvent(&event));
        CHECK(port_disc_page("no", path, sizeof(path)) == 1 && std::string(path) == argv[2]);
        std::printf("ui_disc_page: %d failed\n", failures);
        return failures != 0;
    }
    page(argc, argv);
    window();
    std::printf(failures == 0 ? "ui_disc_page: all passed\n" : "ui_disc_page: %d failed\n", failures);
    return failures != 0;
}
