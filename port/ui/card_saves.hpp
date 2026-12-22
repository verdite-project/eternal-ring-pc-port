// Saves brought in from an emulator's memory card, for the Gameplay page's rows (settings_rows.cpp): the card the player
// picks with the system's file chooser, this game's saves on it, and where each goes. The reading and writing are
// port/include/port/card_import.h. After Holyland's port/ui/emulator_saves.cpp (github.com/verdite-project/holyland, MIT);
// unlike there, nothing is looked for by itself. The game's thread.
#pragma once

#include <cstddef>
#include <string>

namespace ui {

inline constexpr int CARD_SAVES = 8;

// Each picture while the menu is open: takes the chooser's answer. And when it opens: where each save would go now.
void card_saves_update();
void card_saves_menu_opened();
// Without the chooser
void card_saves_take(const std::string &path);

// Opens the chooser. Where nobody sees a window, ER_CHOOSE_CARD is its answer (for tests).
void card_saves_choose_file();
void card_saves_choose_folder();
// What came of the last card
const char *card_saves_note();
bool card_saves_any();
// The memory card they go to, 0 or 1
int card_saves_target();
void card_saves_set_target(int card);

// A save's row. Its texts stay where they are, so that a row can point at them, and change with the card.
const char *card_save_label(int save);
const char *card_save_help(int save);
const char *card_save_note(); // why the last one was not imported, or ""
void card_save_state(int save, char *out, size_t size);
bool card_save_listed(int save);
bool card_save_importable(int save);
void card_save_import(int save);

} // namespace ui
