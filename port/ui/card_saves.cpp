// card_saves.hpp
#include "card_saves.hpp"

#include <SDL3/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <system_error>

extern "C" {
#include "port/card_import.h"
#include "port/platform.h"
#include "port/save_data.h"
#include "port/window.h"
}

namespace fs = std::filesystem;

namespace ui {

namespace {

static_assert(CARD_SAVES == PORT_CARD_SAVES && PORT_CARD_DATA_BYTES == PORT_SAVE_BYTES);

struct Line {
    char label[48], help[256];
    int imported = -1; // the line it went to in this run
    int held = -1;     // the line that holds it already
};
Line lines[CARD_SAVES];
std::unique_ptr<PortCardSaves> card; // the last one that was read well
std::string note;
bool not_written; // the last import failed
int target = 0;
int free_line = -1;

// The chooser's answer: SDL may give it on another thread, and after the menu has closed
struct Answer {
    std::mutex mutex;
    bool open = false, failed = false;
    std::optional<std::string> path;
};
Answer answer;

void SDLCALL chosen(void *, const char *const *files, int) {
    std::lock_guard<std::mutex> lock(answer.mutex);
    answer.open = false;
    if (files == nullptr) {
        answer.failed = true;
    } else if (files[0] != nullptr) {
        answer.path = files[0];
    }
}

fs::path from_env(const char *name) {
    const char *value = std::getenv(name);
    return value != nullptr && value[0] != 0 ? fs::path(value) : fs::path();
}

// Where the chooser opens: the first of the emulators' own folders that there is, or wherever the system likes
std::string first_place() {
#ifdef _WIN32
    const fs::path home = from_env("USERPROFILE"), data = from_env("APPDATA");
    const fs::path places[] = {home / "Documents" / "PCSX2" / "memcards",
                               home / "OneDrive" / "Documents" / "PCSX2" / "memcards",
                               data / "RetroArch" / "saves",
                               "C:/RetroArch-Win64/saves",
                               "C:/RetroArch/saves"};
#else
    const fs::path home = from_env("HOME");
    fs::path config = from_env("XDG_CONFIG_HOME");
    if (config.empty()) {
        config = home / ".config";
    }
    const fs::path places[] = {config / "PCSX2" / "memcards",
                               home / ".var/app/net.pcsx2.PCSX2/config/PCSX2/memcards",
                               home / "Emulation/saves/pcsx2/saves", // (EmuDeck)
                               config / "retroarch" / "saves",
                               home / ".var/app/org.libretro.RetroArch/config/retroarch/saves"};
#endif
    for (const fs::path &place : places) {
        std::error_code error;
        if (place.is_absolute() && fs::is_directory(place, error)) {
            const std::u8string text = place.u8string();
            return std::string(text.begin(), text.end());
        }
    }
    return {};
}

void choose(bool folder) {
    static const SDL_DialogFileFilter filters[] = {{"PS2 memory cards", "ps2"}, {"All files", "*"}};
    SDL_Window *window = static_cast<SDL_Window *>(port_window_handle());
    if (window == nullptr || port_window_unseen() || (SDL_GetWindowFlags(window) & SDL_WINDOW_HIDDEN) != 0) {
        const char *given = std::getenv("ER_CHOOSE_CARD");
        if (given != nullptr) {
            card_saves_take(given);
        } else {
            note = "There is no window to choose in.";
        }
        return;
    }
    {
        std::lock_guard<std::mutex> lock(answer.mutex);
        if (answer.open) {
            return;
        }
        answer.open = true;
    }
    // (unlocked: SDL may answer at once, on this thread)
    const std::string place = first_place();
    const char *start = place.empty() ? nullptr : place.c_str();
    if (folder) {
        SDL_ShowOpenFolderDialog(chosen, nullptr, window, start, false);
    } else {
        SDL_ShowOpenFileDialog(chosen, nullptr, window, filters, 2, start, false);
    }
}

std::string name_of(const std::string &path) {
    const size_t end = path.find_last_not_of("/\\");
    if (end == std::string::npos) {
        return path;
    }
    const size_t slash = path.find_last_of("/\\", end);
    return path.substr(slash == std::string::npos ? 0 : slash + 1, end - (slash == std::string::npos ? 0 : slash + 1) + 1);
}

// "Also on it, but not usable here: Some Game (BASLUS-12345), and 3 more."
std::string others_of(const PortCardSaves &saves) {
    if (saves.others == 0) {
        return {};
    }
    constexpr int SAID = 4;
    std::string text = " Also on it, but not for this version of the game: ";
    for (int i = 0; i < saves.others && i < SAID; i++) {
        text += i > 0 ? ", " : "";
        text += saves.other_names[i];
    }
    return saves.others > SAID ? text + " and " + std::to_string(saves.others - SAID) + " more." : text + ".";
}

// Where each would go, now
void look_again() {
    const char *folder = card ? port_card_folder(target) : nullptr;
    free_line = folder != nullptr ? port_card_free_line(folder) : -1;
    for (int i = 0; card && i < card->count; i++) {
        lines[i].held = folder != nullptr && card->saves[i].whole ? port_card_held_in(folder, &card->saves[i]) : -1;
        if (lines[i].held != lines[i].imported) {
            lines[i].imported = -1; // (saved over since, or the other card)
        }
    }
}

} // namespace

void card_saves_choose_file() { choose(false); }
void card_saves_choose_folder() { choose(true); }

void card_saves_take(const std::string &path) {
    const std::string name = name_of(path);
    auto read = std::make_unique<PortCardSaves>();
    const PortCardResult result = port_card_read(path.c_str(), port_save_whole, read.get());
    if (result != PORT_CARD_OK) {
        port_card_free(read.get());
        note = name + ": " + port_card_problem(result);
        port_log("card import: %s", note.c_str());
        return; // (the list of the card before stays)
    }
    if (card) {
        port_card_free(card.get());
    }
    card = std::move(read);
    int whole = 0;
    for (int i = 0; i < card->count; i++) {
        const PortCardSave &save = card->saves[i];
        Line &line = lines[i];
        line.imported = -1;
        if (save.whole) {
            whole++;
            std::snprintf(line.label, sizeof(line.label), "Save %d, Level %d", save.number + 1, save.level);
            std::snprintf(line.help, sizeof(line.help),
                          "Imports save %d from %.60s: level %d, %s.\nGoes into the first free save of the memory card; never "
                          "replaces one.",
                          save.number + 1, name.c_str(), save.level, port_save_place(save.area));
        } else {
            std::snprintf(line.label, sizeof(line.label), "Save %d", save.number + 1);
            std::snprintf(line.help, sizeof(line.help), "Its files are damaged.");
        }
    }
    note = name + (card->count == 0   ? ": no saves of Eternal Ring (USA)."
                   : card->count == 1 ? ": 1 save of Eternal Ring, listed below."
                                      : ": " + std::to_string(card->count) + " saves of Eternal Ring, listed below.");
    note += others_of(*card);
    port_log("card import: %s: %d saves of this game, %d of them whole, %d others", name.c_str(), card->count, whole,
             card->others);
    look_again();
}

void card_saves_menu_opened() {
    not_written = false;
    look_again();
}

void card_saves_update() {
    std::optional<std::string> path;
    {
        std::lock_guard<std::mutex> lock(answer.mutex);
        path.swap(answer.path);
        if (answer.failed) {
            answer.failed = false;
            note = "This system has no file chooser. Start the game with --import-card FILE instead.";
        }
    }
    if (path) {
        card_saves_take(*path);
    }
}

const char *card_saves_note() { return note.c_str(); }
bool card_saves_any() { return card && card->count > 0; }
int card_saves_target() { return target; }
void card_saves_set_target(int to) {
    target = to;
    look_again();
}

const char *card_save_label(int save) { return lines[save].label; }
const char *card_save_note() { return not_written ? "It could not be written. Is the disk full?" : ""; }
const char *card_save_help(int save) { return lines[save].help; }
bool card_save_listed(int save) { return card && save < card->count; }
bool card_save_importable(int save) {
    return card_save_listed(save) && card->saves[save].whole && lines[save].held < 0 && free_line >= 0;
}

void card_save_state(int save, char *out, size_t size) {
    if (!card_save_listed(save)) {
        return;
    }
    const Line &line = lines[save];
    if (!card->saves[save].whole) {
        std::snprintf(out, size, "Damaged");
    } else if (line.imported >= 0) {
        std::snprintf(out, size, "Imported as save %d", line.imported + 1);
    } else if (line.held >= 0) {
        std::snprintf(out, size, "Already there as save %d", line.held + 1);
    } else if (free_line < 0) {
        std::snprintf(out, size, "No free save");
    } else {
        std::snprintf(out, size, "Import as save %d", free_line + 1);
    }
}

void card_save_import(int save) {
    if (!card_save_importable(save)) {
        return;
    }
    const char *folder = port_card_folder(target);
    const int line = folder != nullptr ? port_card_import(folder, &card->saves[save]) : -1;
    if (line < 0) {
        port_log("card import: save %d could not be written", card->saves[save].number + 1);
    } else {
        port_log("card import: save %d is save %d of memory card %d", card->saves[save].number + 1, line + 1, target + 1);
    }
    not_written = line < 0;
    look_again();
    lines[save].imported = line;
}

} // namespace ui
