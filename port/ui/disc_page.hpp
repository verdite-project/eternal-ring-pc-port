// The first start's page (port/include/port/disc_page.h): the page itself, apart from its window, so that a test can use
// and see it.
#pragma once

#include <string>

#include "page.hpp"

namespace ui {

class DiscPage {
  public:
    enum class Wants { nothing, chooser, quit }; // what a press asked for
    explicit DiscPage(const std::string &problem);

    bool ready() const { return page_.ready(); } // its files loaded
    Wants event(const SDL_Event &event);
    // The file chosen or dropped: true when it is the disc; else the page says why not
    bool take(const std::string &path);
    void say(const std::string &problem);
    const Frame *frame(int width, int height) { return page_.frame(width, height); }
    Page &page() { return page_; }

  private:
    Page page_;
};

} // namespace ui
