// The page after a crash (port/include/port/stopped_page.h), apart from its window, so that a test can use and see it.
#pragma once

#include <string>

#include "page.hpp"

namespace ui {

class StoppedPage {
  public:
    enum class Wants { nothing, again, report, folder, close }; // what a press asked for
    StoppedPage(const std::string &why, const std::string &log);

    bool ready() const { return page_.ready(); }
    Wants event(const SDL_Event &event);
    const Frame *frame(int width, int height) { return page_.frame(width, height); }
    Page &page() { return page_; }
    void say(const std::string &text) { page_.set_text("says", text); }

  private:
    Page page_;
};

// A text's last lines, as many as the page has room to scroll through
std::string last_lines(const std::string &text, int lines);

} // namespace ui
