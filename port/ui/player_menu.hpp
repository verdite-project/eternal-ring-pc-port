// The player menu (docs/PLAYER_MENU.md): the settings in sections, each a ring along the top; under them the section's
// rows and the focused row's help, and what the keys do along the bottom. Its document is port/ui/res/menu.rml (its look
// menu.rcss), its rows are settings_rows.hpp's, its moving about is menu_model.hpp's. After Holyland's player UI
// (github.com/verdite-project/holyland) and Citadel's.
//
//   Up / Down (W / S), d-pad, left stick      the row before / after
//   Left / Right (A / D)                      the value before / after
//   Enter / Space, the lower button           opens a choice's list, turns a toggle over, does an action
//   Esc / Backspace, the right button         closes the list, then the menu
//   Q / E, Tab, Page Up / Down, L1 / R1       the section before / after
//   the menu's key (F1), Start, L3 + R3       closes the menu
//   the mouse                                 over a row focuses it, a click is Enter, the arrows step, the right
//                                             button is Back, a click on a section shows it
//
// All on the game's thread.
#pragma once

#include <memory>
#include <string_view>

union SDL_Event;

namespace Rml {
class Context;
}

namespace ui {

class PlayerMenu {
  public:
    PlayerMenu();
    ~PlayerMenu();
    PlayerMenu(const PlayerMenu &) = delete;
    PlayerMenu &operator=(const PlayerMenu &) = delete;

    // Once, after Rml::Initialise and the fonts: its documents loaded into context, hidden. False if they did not load.
    bool load(Rml::Context &context, bool with_hint);
    // An event of the window's: true when it took it, which nothing else may see. While it is open that is every key,
    // button, mouse and controller event; else only L3 + R3, which opens it (and F1 when no key is bound to do so).
    bool event(const SDL_Event &event);
    // The player's key for it
    void toggle();
    // One input of a script: a MenuInput by name (up, down, left, right, confirm, back, next_tab, previous_tab, clear),
    // page.<section>, pad.xbox, pad.playstation, pad.nintendo, keyboard, click.X.Y, hint, close. False: no such input.
    // With act false it is only looked up.
    bool input(std::string_view name, bool act);
    bool shown() const;
    // Where the open menu's frame and its line of keys begin, in the picture's pixels from its top; false: not open
    bool place(int &top, int &keys_top) const;
    // Each picture it shows, before the context's Update: what changed is written again. dp: the picture's pixels to one
    // of the style sheet's.
    void update(float dp);
    // The picture has another size: what comes under a pointer at rest by that does not take the focus
    void resized();
    // After the context's Update: the row that the wheel brought under the pointer takes the focus
    void laid_out();
    // Each picture: whether the "how to open" hint (menu_hint.hpp) shows
    bool update_hint();

    struct State; // (player_menu.cpp's own)

  private:
    std::unique_ptr<State> state_;
};

} // namespace ui
