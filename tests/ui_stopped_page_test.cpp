// The page after a crash (port/ui/stopped_page.hpp): its buttons, the log's end, and its window on SDL's dummy video driver.
// Arguments: a folder for its pictures, and sizes (1280x720 ...)
#include <SDL3/SDL.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "stopped_page.hpp"
#include "ui_pixels.hpp"

extern "C" {
#include "port/platform.h"
#include "port/png.h"
#include "port/problem_report.h"
#include "port/stopped_page.h"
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

using Wants = ui::StoppedPage::Wants;

SDL_Event key(SDL_Scancode code) {
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.scancode = code;
    event.key.down = true;
    return event;
}

void lines() {
    CHECK(ui::last_lines("a\nb\nc\n", 2) == "b\nc");
    CHECK(ui::last_lines("a\nb", 9) == "a\nb");
    CHECK(ui::last_lines("", 3).empty() && ui::last_lines("\n\n", 3).empty());
}

void write_pictures(ui::StoppedPage &page, ui::PixelDrawer &drawer, int argc, char **argv) {
    for (int i = 2; i < argc; i++) {
        int width = 0, height = 0;
        if (std::sscanf(argv[i], "%dx%d", &width, &height) == 2) {
            std::vector<uint32_t> pixels(size_t(width) * size_t(height), 0xFF000000u);
            drawer.draw(*page.frame(width, height), pixels.data(), width, height);
            const std::string path = std::string(argv[1]) + "/stopped_" + argv[i] + ".png";
            CHECK(port_png_write(path.c_str(), pixels.data(), uint32_t(width), uint32_t(height)));
        }
    }
}

void page(int argc, char **argv) {
    std::string log;
    for (int i = 0; i < 300; i++) {
        log += "   12.34 [port] line " + std::to_string(i) + (i % 40 == 39 ? " <long> " + std::string(300, 'w') : "") + "\n";
    }
    ui::StoppedPage page("exception 0xC0000005 in eternal-ring.exe+0x123456", log);
    CHECK(page.ready());
    ui::PixelDrawer drawer;
    std::vector<uint32_t> end(1280 * 720), up = end;
    drawer.draw(*page.frame(1280, 720), end.data(), 1280, 720);
    write_pictures(page, drawer, argc, argv);
    page.frame(1280, 720); // (laid out in this size again, for the mouse)
    CHECK(page.event(key(SDL_SCANCODE_RETURN)) == Wants::again);
    page.event(key(SDL_SCANCODE_DOWN));
    CHECK(page.event(key(SDL_SCANCODE_RETURN)) == Wants::report);
    page.event(key(SDL_SCANCODE_DOWN));
    CHECK(page.event(key(SDL_SCANCODE_RETURN)) == Wants::folder);
    page.event(key(SDL_SCANCODE_DOWN));
    page.event(key(SDL_SCANCODE_DOWN));
    CHECK(page.event(key(SDL_SCANCODE_RETURN)) == Wants::close);

    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_MOTION; // the wheel over the log goes back in it
    event.motion.x = 640;
    event.motion.y = 250;
    page.event(event);
    event = SDL_Event{};
    event.type = SDL_EVENT_MOUSE_WHEEL;
    event.wheel.y = 5;
    page.event(event);
    drawer.draw(*page.frame(1280, 720), up.data(), 1280, 720);
    int changed = 0;
    for (int i = 0; i < 1280 * 450; i++) {
        changed += end[size_t(i)] != up[size_t(i)];
    }
    CHECK(changed > 1000);
}

// The page's report (port_report_crash): a zip, and as nothing may be opened here, the form's link beside it
void report() {
    namespace fs = std::filesystem;
    const fs::path folder = fs::path("ui_stopped_page_test_files");
    char message[1024] = "";
    fs::remove_all(folder);
    fs::create_directories(folder);
    std::ofstream(folder / "game.log") << "the first line\nthe last line\n";
    std::ofstream(folder / "settings.json") << "{}\n";
    CHECK(port_report_crash("signal 11", folder.string().c_str(), message, sizeof(message)) == 1);
    CHECK(std::string(message).find("Report saved: eternal-ring-crash-") == 0);
    int zips = 0, links = 0;
    for (const auto &file : fs::directory_iterator(folder / "reports")) {
        const std::string name = file.path().filename().string();
        zips += name.ends_with(".zip");
        if (name.ends_with(".zip.url.txt")) {
            std::string link;
            std::ifstream(file.path()) >> link;
            links += link.find("/issues/new?template=report.yml&title=The%20game%20stopped%3A%20signal%2011") != std::string::npos &&
                     link.find("the%20last%20line") != std::string::npos;
        }
    }
    CHECK(zips == 1 && links == 1);
    fs::remove_all(folder);
}

// The page's window with that event waiting for it. (SDL forgets its hints when it ends, as it does after each page:
// without the dummy driver nothing is opened at all.)
PortStopped window(SDL_Event event) {
    if (!SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE) || !SDL_Init(SDL_INIT_VIDEO) ||
        std::string(SDL_GetCurrentVideoDriver()) != "dummy" || !SDL_PushEvent(&event)) {
        CHECK(!"SDL's dummy video driver");
        std::exit(1);
    }
    return port_stopped_page("why", "no such folder");
}

void windows() {
    CHECK(window(key(SDL_SCANCODE_RETURN)) == PORT_STOPPED_AGAIN);
    SDL_Event quit{};
    quit.type = SDL_EVENT_QUIT;
    CHECK(window(quit) == PORT_STOPPED_CLOSED);
}

} // namespace

// (the program's own, main_host.c)
extern "C" PortOptions port_options;
PortOptions port_options;
extern "C" void port_log(const char *, ...) {}

int main(int argc, char **argv) {
#ifdef _WIN32
    _putenv_s("ER_REPORT_NO_OPEN", "1"); // (no browser)
#else
    setenv("ER_REPORT_NO_OPEN", "1", 1);
#endif
    lines();
    page(argc, argv);
    windows();
    report();
    std::printf(failures == 0 ? "ui_stopped_page: all passed\n" : "ui_stopped_page: %d failed\n", failures);
    return failures != 0;
}
