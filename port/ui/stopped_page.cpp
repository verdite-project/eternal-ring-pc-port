// The page after a crash and its window (stopped_page.hpp, port/include/port/stopped_page.h)
#include "stopped_page.hpp"

#include <SDL3/SDL.h>

#include <filesystem>
#include <fstream>
#include <sstream>

#include "../report/report_link.hpp"
#include "rows_rml.hpp"

extern "C" {
#include "port/log_file.h"
#include "port/platform.h"
#include "port/problem_report.h"
#include "port/stopped_page.h"
#include "port/window.h"
}

namespace ui {

namespace {
constexpr int LINES_SHOWN = 200;
} // namespace

std::string last_lines(const std::string &text, int lines) {
    size_t at = text.size();
    while (at > 0 && text[at - 1] == '\n') {
        at--;
    }
    const size_t end = at;
    while (at > 0 && (text[at - 1] != '\n' || --lines > 0)) {
        at--;
    }
    return text.substr(at, end - at);
}

StoppedPage::StoppedPage(const std::string &why, const std::string &log)
    : page_("stopped.rml", {"again", "report", "folder", "close"}) {
    if (!ready()) {
        return;
    }
    page_.set_text("why", "(" + why + ")");
    std::istringstream lines(last_lines(log, LINES_SHOWN));
    std::string rml;
    for (std::string line; std::getline(lines, line);) {
        rml += "<line>";
        rml_escaped(rml, line.empty() ? " " : line);
        rml += "</line>";
    }
    page_.set_rml("log", rml);
    page_.scroll_to_end("log");
}

StoppedPage::Wants StoppedPage::event(const SDL_Event &event) {
    switch (page_.event(event)) {
    case 0:
        return Wants::again;
    case 1:
        return Wants::report;
    case 2:
        return Wants::folder;
    case 3:
    case Page::CLOSED:
        return Wants::close;
    default:
        return Wants::nothing;
    }
}

} // namespace ui

extern "C" PortStopped port_stopped_page(const char *why, const char *folder) {
    std::ifstream file(std::string(folder) + "/" PORT_LOG_FILE, std::ios::binary);
    std::stringstream log;
    log << file.rdbuf();
    ui::PageWindow window;
    if (!window.ready()) {
        port_log("Eternal Ring stopped: %s", why);
        return PORT_STOPPED_CLOSED;
    }
    ui::StoppedPage page(why, log.str());
    while (page.ready()) {
        SDL_Event event;
        if (SDL_WaitEventTimeout(&event, 30)) {
            do {
                if (event.type == SDL_EVENT_GAMEPAD_ADDED) {
                    SDL_OpenGamepad(event.gdevice.which);
                }
                switch (page.event(event)) {
                case ui::StoppedPage::Wants::again:
                    return PORT_STOPPED_AGAIN;
                case ui::StoppedPage::Wants::report: {
                    char message[1024] = "";
                    port_report_crash(why, folder, message, sizeof(message));
                    page.say(message);
                    break;
                }
                case ui::StoppedPage::Wants::folder:
                    if (!port_window_open_link(report::file_link(std::filesystem::path(folder).generic_string()).c_str())) {
                        port_log("the log's folder does not open: %s", SDL_GetError());
                    }
                    break;
                case ui::StoppedPage::Wants::close:
                    return PORT_STOPPED_CLOSED;
                case ui::StoppedPage::Wants::nothing:
                    break;
                }
            } while (SDL_PollEvent(&event));
        }
        window.show(page.page());
    }
    return PORT_STOPPED_CLOSED;
}
