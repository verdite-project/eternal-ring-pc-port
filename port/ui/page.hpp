// A page of its own, outside the game: a document with a few buttons, one above the other (the first start's disc_page.cpp,
// a crash's stopped_page.cpp), and the window that shows it. The page works without a window, for the tests.
#pragma once

#include <SDL3/SDL.h>

#include <initializer_list>
#include <memory>
#include <string>

#include "ui_frame.h"

namespace ui {

class SdlDrawer;

class Page {
  public:
    static constexpr int NOTHING = -1, CLOSED = -2; // else the button pressed, from 0

    // The document's file and its buttons' ids, from the top
    Page(const char *document, std::initializer_list<const char *> buttons);
    ~Page();
    Page(const Page &) = delete;
    Page &operator=(const Page &) = delete;

    bool ready() const; // its files loaded
    // By the keys, a controller or the mouse; the wheel scrolls what is under it
    int event(const SDL_Event &event);
    void set_text(const char *id, const std::string &text);
    void set_rml(const char *id, const std::string &rml);
    void scroll_to_end(const char *id); // and keeps it there, in every size, until the wheel is turned
    const Frame *frame(int width, int height);

  private:
    struct State;
    std::unique_ptr<State> state_;
};

// SDL started for a page alone, its window on the screen, and SDL ended again
class PageWindow {
  public:
    PageWindow();
    ~PageWindow();
    PageWindow(const PageWindow &) = delete;
    PageWindow &operator=(const PageWindow &) = delete;

    bool ready() const { return renderer_ != nullptr; } // (else SDL_GetError says why)
    SDL_Window *window() const { return window_; }
    void show(Page &page);

  private:
    bool started_ = false;
    SDL_Window *window_ = nullptr;
    SDL_Renderer *renderer_ = nullptr;
    std::unique_ptr<SdlDrawer> drawer_;
};

} // namespace ui
