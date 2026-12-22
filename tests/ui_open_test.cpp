// The whole menu (port/include/port/ui.h), without a window or a game: opened, moved about in and closed by SDL's
// events, its rows' settings changed, and its picture drawn on the CPU
#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "card_saves.hpp"
#include "settings_rows.hpp"

extern "C" {
#include "port/cheats.h"
#include "port/controls.h"
#include "port/native.h"
#include "port/notice.h"
#include "port/platform.h"
#include "port/play_controls.h"
#include "port/save_data.h"
#include "port/screen_look.h"
#include "port/settings.h"
#include "port/ui.h"
#include "port/window.h"
}

namespace {

constexpr float EMBLEM_X = 130, EMBLEM_Y = 110; // on the title's ring, in a picture of 1280x720

int failures;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond);                                            \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

int key(SDL_Scancode code) {
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.scancode = code;
    event.key.down = true;
    const int taken = port_ui_event(&event);
    event.type = SDL_EVENT_KEY_UP;
    event.key.down = false;
    port_ui_event(&event);
    return taken;
}

int pad(SDL_GamepadButton button, bool down) {
    SDL_Event event{};
    event.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
    event.gbutton.button = uint8_t(button);
    event.gbutton.down = down;
    return port_ui_event(&event);
}

int mouse(uint8_t button, float x, float y) {
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.x = x;
    event.motion.y = y;
    port_ui_event(&event);
    event = SDL_Event{};
    event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    event.button.button = button;
    event.button.down = true;
    event.button.x = x;
    event.button.y = y;
    const int taken = port_ui_event(&event);
    event.type = SDL_EVENT_MOUSE_BUTTON_UP;
    event.button.down = false;
    port_ui_event(&event);
    return taken;
}

void show() { CHECK(port_ui_frame(1280, 720) != nullptr); } // (what a picture does: the page is written and laid out)

void opened_and_closed() {
    CHECK(!port_ui_is_open() && port_ui_frame(1280, 720) == nullptr);
    CHECK(!key(SDL_SCANCODE_F1)); // (bound: it comes as the port's action)
    CHECK(!key(SDL_SCANCODE_W) && !port_ui_is_open());
    port_ui_toggle();
    CHECK(port_ui_is_open() && port_ui_holds_game());
    show();
    CHECK(key(SDL_SCANCODE_W) && key(SDL_SCANCODE_F2)); // open, it takes every key
    CHECK(!key(SDL_SCANCODE_F11));                      // but the window's
    CHECK(key(SDL_SCANCODE_F1) && !port_ui_is_open());
    port_ui_toggle();
    CHECK(key(SDL_SCANCODE_ESCAPE) && !port_ui_is_open() && !port_ui_holds_game());
    port_ui_toggle();
    show();
    CHECK(mouse(SDL_BUTTON_RIGHT, 5, 5) && !port_ui_is_open());

    pad(SDL_GAMEPAD_BUTTON_LEFT_STICK, true);
    CHECK(!port_ui_is_open());
    CHECK(pad(SDL_GAMEPAD_BUTTON_RIGHT_STICK, true) && port_ui_is_open());
    pad(SDL_GAMEPAD_BUTTON_LEFT_STICK, false);
    pad(SDL_GAMEPAD_BUTTON_RIGHT_STICK, false);
    CHECK(pad(SDL_GAMEPAD_BUTTON_EAST, true) && !port_ui_is_open());
    pad(SDL_GAMEPAD_BUTTON_EAST, false);

    // with no key bound to it F1 still opens it, or it could never be opened again
    port_controls_set_binding(ACTION_PLAYER_MENU, 0, BINDING_NONE);
    port_controls_set_binding(ACTION_PLAYER_MENU, 1, BINDING_NONE);
    CHECK(key(SDL_SCANCODE_F1) && port_ui_is_open());
    CHECK(key(SDL_SCANCODE_F1) && !port_ui_is_open());
    const PortControls defaults = port_controls_defaults();
    port_controls_set(&defaults);
}

void rows_changed() {
    CHECK(port_ui_input("page.sound") && port_ui_is_open());
    show();
    key(SDL_SCANCODE_LEFT);
    CHECK(port_setting(SETTING_VOLUME_MASTER) == 95);
    key(SDL_SCANCODE_DOWN);
    key(SDL_SCANCODE_RETURN);
    CHECK(port_setting(SETTING_MUTE) == 1);
    show();
    port_setting_reset(SETTING_MUTE);
    port_setting_reset(SETTING_VOLUME_MASTER);

    // a key for a slot: Confirm waits, the next key is it; F1 stops the wait and nothing else
    CHECK(port_ui_input("page.bindings"));
    show();
    key(SDL_SCANCODE_RETURN);
    CHECK(port_controls_listening(nullptr, nullptr));
    show();
    port_ui_toggle(); // (closed in the middle: no slot waits on)
    CHECK(!port_controls_listening(nullptr, nullptr));

    port_setting_choose(SETTING_PAUSE_WHEN_OPEN, 0);
    port_ui_toggle();
    CHECK(port_ui_is_open() && !port_ui_holds_game());
    port_ui_toggle();
    port_setting_reset(SETTING_PAUSE_WHEN_OPEN);
}

// a changed binding is marked, and all go back to their preset, asked twice
void bindings_reset() {
    PortControls c = *port_controls();
    port_controls_apply_preset(&c, c.play_preset == 0 ? 1 : 0);
    c.mouse_sensitivity = 2.0;
    port_controls_set(&c);
    for (int action = 0; action < ACTION_COUNT; action++) {
        CHECK(!port_controls_changed(port_controls(), action));
    }
    port_controls_set_binding(ACTION_CROSS, 1, BINDING_NONE);
    port_controls_set_binding(ACTION_ATTACK, 0, BINDING_KEY | SDL_SCANCODE_K);
    CHECK(port_controls_changed(port_controls(), ACTION_CROSS) && port_controls_changed(port_controls(), ACTION_ATTACK) &&
          !port_controls_changed(port_controls(), ACTION_CIRCLE));
    CHECK(port_ui_input("page.bindings"));
    show();
    for (int i = 0; i < 80; i++) { // (to the last row)
        key(SDL_SCANCODE_DOWN);
    }
    key(SDL_SCANCODE_RETURN); // (asks)
    CHECK(port_controls_changed(port_controls(), ACTION_CROSS));
    SDL_Delay(400);
    key(SDL_SCANCODE_RETURN);
    CHECK(!port_controls_listening(nullptr, nullptr));
    CHECK(port_controls_same(port_controls(), &c)); // (the preset and the mouse stay)
    port_ui_toggle();
    const PortControls defaults = port_controls_defaults();
    port_controls_set(&defaults);
}

// One press of Quit to Desktop only asks, and a double click is one press
void quit_asks() {
    const ui::SettingsRows rows;
    const int tab = rows.tab_count() - 1;
    const ui::SettingRow &row = rows.row(tab, 0);
    CHECK(std::strcmp(row.label, "Quit to Desktop") == 0 && row.note() == nullptr);
    ui::row_activate(row);
    CHECK(row.note() != nullptr);
    ui::row_activate(row);
    CHECK(row.note() != nullptr);
    SDL_Delay(400);
    ui::row_activate(row);
    CHECK(row.note() == nullptr); // (it has quit; there is no window here)
}

const ui::SettingRow *find_row(const ui::SettingsRows &rows, const char *page, std::string_view label) {
    const int tab = rows.tab_of(page);
    for (int i = 0; i < rows.row_count(tab); i++) {
        if (rows.row(tab, i).label == label) {
            return &rows.row(tab, i);
        }
    }
    return nullptr;
}

// Another row's press is no answer to the first one's question
void resets_ask() {
    const ui::SettingsRows rows;
    const ui::SettingRow *reset = find_row(rows, "controls", "Reset All Controls");
    const ui::SettingRow *quit = find_row(rows, "quit", "Quit to Desktop");
    PortControls c = *port_controls();
    c.mouse_sensitivity = 2.0;
    port_controls_set(&c);
    CHECK(reset != nullptr && quit != nullptr && reset->note() == nullptr);
    ui::row_activate(*reset);
    CHECK(reset->note() != nullptr && quit->note() == nullptr);
    SDL_Delay(400);
    ui::row_activate(*quit);
    CHECK(reset->note() == nullptr && quit->note() != nullptr);
    ui::row_activate(*reset);
    CHECK(port_controls_same(port_controls(), &c));
    SDL_Delay(400);
    ui::row_activate(*reset);
    CHECK(!port_controls_same(port_controls(), &c) && reset->note() == nullptr);
}

// The port opens the menu itself to hold the game, also where the player wants it to go on behind the menu
void held_open() {
    port_setting_choose(SETTING_PAUSE_WHEN_OPEN, 0);
    port_ui_hold_at("report");
    CHECK(port_ui_is_open() && port_ui_holds_game());
    show();
    port_ui_toggle();
    CHECK(!port_ui_is_open() && !port_ui_holds_game());
    port_ui_toggle();
    CHECK(port_ui_is_open() && !port_ui_holds_game()); // (the player's own opening is as set)
    port_ui_toggle();
    port_setting_reset(SETTING_PAUSE_WHEN_OPEN);
}

// The tape's rows: one switch, which keeps what they were, and none of them goes while it is changed
void video_tape() {
    const ui::SettingsRows rows;
    PortSetting faults[] = {SETTING_RETRO_VHS_CHROMA, SETTING_RETRO_VHS_WOBBLE, SETTING_RETRO_VHS_NOISE,
                            SETTING_RETRO_VHS_CUT,    SETTING_RETRO_VHS_SLIP,   SETTING_RETRO_VHS_BARS};
    const auto all = [&](auto is) { return std::all_of(std::begin(faults), std::end(faults), is); };
    const int native = port_native_on;
    port_native_on = 1;
    port_setting_choose(SETTING_SCREEN_SHADER, PORT_SCREEN_RETRO);
    const ui::SettingRow *tape = find_row(rows, "graphics", "Video Tape");
    CHECK(tape != nullptr && tape->get() == 0 && find_row(rows, "graphics", "Wobble") == nullptr);
    if (tape != nullptr) {
        tape->set(1);
        CHECK(all([](PortSetting s) { return port_setting(s) != 0; }) && find_row(rows, "graphics", "Wobble") != nullptr);
        port_setting_choose(SETTING_RETRO_VHS_WOBBLE, 15);
        tape->set(0);
        CHECK(all([](PortSetting s) { return port_setting(s) == 0; }) && find_row(rows, "graphics", "Wobble") == nullptr);
        tape->set(1);
        CHECK(port_setting(SETTING_RETRO_VHS_WOBBLE) == 15);
        for (PortSetting fault : faults) {
            port_setting_choose(fault, 0);
            CHECK(find_row(rows, "graphics", "Wobble") != nullptr);
        }
        find_row(rows, "graphics", "Preset")->set(0); // (one without a tape)
        CHECK(find_row(rows, "graphics", "Wobble") == nullptr);
    }
    for (PortSetting fault : faults) {
        port_setting_reset(fault);
    }
    port_setting_reset(SETTING_SCREEN_SHADER);
    port_native_on = native;
}

// The counter shows without the menu, and only while its setting is on
void counter() {
    CHECK(port_ui_frame(1280, 720) == nullptr);
    port_setting_choose(SETTING_SHOW_FPS, 1);
    show();
    port_setting_reset(SETTING_SHOW_FPS);
    CHECK(port_ui_frame(1280, 720) == nullptr);
}

// The graphics cards' row, as the menu asks for it: only what there is, by its name, also once the names are others
void graphics_cards() {
    const ui::SettingsRows rows;
    const auto card_row = [&rows]() -> const ui::SettingRow * {
        for (int i = 0; i < rows.row_count(0); i++) {
            if (std::strcmp(rows.row(0, i).label, "Graphics Card") == 0) {
                return &rows.row(0, i);
            }
        }
        return nullptr;
    };
    const char *one[] = {"First"}, *two[] = {"First", "Second"}, *others[] = {"Third", "Fourth", "Fifth"};
    CHECK(card_row() == nullptr);
    port_native_know_gpus(one, 1);
    CHECK(card_row() == nullptr);
    port_native_know_gpus(two, 2);
    const ui::SettingRow *row = card_row();
    CHECK(row != nullptr && row->choices.size() == 3 && std::strcmp(row->choices[2].label, "Second") == 0);
    if (row != nullptr) {
        ui::row_choose(*row, 2);
        CHECK(std::strcmp(port_setting_text_next(SETTING_GPU), "Second") == 0 && row->get() == 2);
        ui::row_choose(*row, 0);
        CHECK(port_setting_text_next(SETTING_GPU)[0] == 0 && row->get() == 0);
    }
    port_native_know_gpus(others, 3);
    row = card_row();
    CHECK(row != nullptr && row->choices.size() == 4 && std::strcmp(row->choices[1].label, "Third") == 0);
    port_native_know_gpus(nullptr, 0);
}

void drawn() {
    std::vector<uint32_t> first(1280 * 720, 0xFF000000u), again = first, small(640 * 360, 0xFF000000u);
    CHECK(port_ui_input("page.graphics"));
    port_ui_draw_pixels(first.data(), 1280, 720);
    port_ui_draw_pixels(again.data(), 1280, 720);
    int lit = 0;
    for (uint32_t pixel : first) {
        lit += (pixel & 0xFFFFFF) != 0;
    }
    CHECK(lit > 1280 * 720 / 2);
    CHECK(first == again);
    port_ui_draw_pixels(small.data(), 640, 360); // another size in the same run
    port_ui_draw_pixels(again.data(), 1280, 720);
    CHECK(small[320 + 180 * 640] != 0xFF000000u);
    port_ui_input("close");
    CHECK(!port_ui_is_open());
}

// Saves from an emulator's memory card: chosen, listed, imported once, and never over one
void card_saves() {
    namespace fs = std::filesystem;
    const fs::path here = "ui_open_test_files", card = here / "Mcd001.ps2";
    fs::remove_all(here);
    fs::create_directories(card / "BISLUS-2001502");
    fs::create_directories(card / "BESLES-00000");
    std::string data(PORT_SAVE_BYTES, 1), title(976, 0);
    title[0xC0 + 0x27] = 0x50;
    title[0xC0 + 0x29] = 0x51;
    std::ofstream(card / "BISLUS-2001502" / "BISLUS-2001502", std::ios::binary) << data;
    std::ofstream(card / "BISLUS-2001502" / "icon.sys", std::ios::binary) << title;
    const std::string saves = (here / "saves").string();
    port_options.saves = saves.c_str();

    const ui::SettingsRows rows;
    const int tab = rows.tab_of("gameplay");
    const auto row_of = [&](std::string_view label) {
        for (int row = 0; row < rows.row_count(tab); row++) {
            if (label == rows.row(tab, row).label) {
                return row;
            }
        }
        return -1;
    };
    CHECK(row_of("Import To") < 0);
    rows.row(tab, row_of("Choose a Card File")).act(); // (without a window: no chooser, and it says so)
    CHECK(rows.row(tab, row_of("Choose a Card File")).note()[0] != 0 && row_of("Import To") < 0);
    ui::card_saves_take(card.string());
    CHECK(std::strstr(rows.row(tab, row_of("Choose a Card Folder")).note(), "BESLES-00000") != nullptr);
    CHECK(row_of("Save 3, Level 12") > 0 && rows.value_text(tab, row_of("Save 3, Level 12")) == "Import as save 1");
    CHECK(port_ui_input("page.gameplay"));
    show();
    port_ui_toggle();
    rows.row(tab, row_of("Save 3, Level 12")).act();
    CHECK(rows.value_text(tab, row_of("Save 3, Level 12")) == "Imported as save 1");
    CHECK(!rows.shape(tab, row_of("Save 3, Level 12")).enabled);
    CHECK(fs::file_size(here / "saves/mc0/BISLUS-2001500/BISLUS-2001500") == PORT_SAVE_BYTES);
    ui::card_saves_take(card.string());
    CHECK(rows.value_text(tab, row_of("Save 3, Level 12")) == "Already there as save 1");
    ui::card_saves_set_target(1);
    for (int line = 0; line < 8; line++) {
        fs::create_directories(here / "saves/mc1" / ("BISLUS-200150" + std::to_string(line)));
    }
    ui::card_saves_menu_opened();
    CHECK(rows.value_text(tab, row_of("Save 3, Level 12")) == "No free save");
    ui::card_saves_set_target(0);
    ui::card_saves_take((here / "nothing.ps2").string());
    CHECK(std::strstr(rows.row(tab, row_of("Choose a Card File")).note(), "cannot be read") != nullptr);
    CHECK(row_of("Save 3, Level 12") > 0); // (the card before is listed still)
    port_options.saves = nullptr;
    fs::remove_all(here);
}

void names() {
    CHECK(port_ui_input_known("up") && port_ui_input_known("page.gameplay") && port_ui_input_known("page.quit") &&
          port_ui_input_known("click.10.20"));
    CHECK(!port_ui_input_known("page.nothing") && !port_ui_input_known("jump") && !port_ui_input_known("click.10"));
}

void notice() {
    CHECK(port_ui_frame(1280, 720) == nullptr);
    port_notice("One & only <notice>");
    show();
}

// The rows of pixels that a notice changes: the first and the last; -1: none
std::pair<int, int> notice_rows(int width, int height) {
    std::vector<uint32_t> without(size_t(width) * height, 0xFF000000u), with = without;
    port_notice_for(0.0, "gone at once");
    port_ui_draw_pixels(without.data(), width, height);
    port_notice_for(60.0, "Quick saved to slot 1");
    port_ui_draw_pixels(with.data(), width, height);
    int first = -1, last = -1;
    for (int y = 0; y < height; y++) {
        if (!std::equal(with.begin() + y * width, with.begin() + (y + 1) * width, without.begin() + y * width)) {
            first = first < 0 ? y : first;
            last = y;
        }
    }
    return {first, last};
}

// While the menu is open a notice covers neither its title and sections nor its line of keys. The menu is 1180x730 of
// the style sheet's units in a picture of at least 1260x780; its head is 118 and its foot 46 of them
void point(float x, float y) {
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.x = x;
    event.motion.y = y;
    port_ui_event(&event);
}

// The volume that a press of Left turns down says which row has the focus; it is put back
PortSetting focused_volume() {
    PortSetting found = SETTING_COUNT;
    key(SDL_SCANCODE_LEFT);
    for (PortSetting s : {SETTING_VOLUME_MASTER, SETTING_VOLUME_MUSIC, SETTING_VOLUME_EFFECTS, SETTING_VOLUME_VOICE}) {
        if (port_setting(s) != 100) {
            found = s;
            port_setting_reset(s);
        }
    }
    return found;
}

// The focus follows the pointer when that moves, not when the page moves under it: a mouse at rest on a row would take
// the focus back from the keys, and from the controller
void pointer_at_rest() {
    CHECK(port_ui_input("page.sound"));
    show();
    show();
    point(200, 318); // Sound Effects
    show();
    CHECK(focused_volume() == SETTING_VOLUME_EFFECTS);
    show();
    key(SDL_SCANCODE_UP);
    show();
    show();
    CHECK(focused_volume() == SETTING_VOLUME_MUSIC);
    show();
    show();
    CHECK(focused_volume() == SETTING_VOLUME_MUSIC);
    point(201, 318); // (on the same row still: moved, it takes the focus again)
    CHECK(focused_volume() == SETTING_VOLUME_EFFECTS);
    // the wheel is the mouse in use as well: the row that comes under the pointer has the focus, and its help is shown
    CHECK(port_ui_input("page.bindings"));
    const auto help = [] {
        std::vector<uint32_t> all(size_t(1280) * 720, 0xFF000000u), part;
        port_ui_textures_lost(); // (this test lays out more pages than it draws)
        port_ui_draw_pixels(all.data(), 1280, 720);
        for (int y = 140; y < 640; y++) {
            part.insert(part.end(), all.begin() + y * 1280 + 850, all.begin() + y * 1280 + 1170);
        }
        return part;
    };
    point(200, 318);
    const auto before = help();
    CHECK(help() == before);
    SDL_Event wheel{};
    wheel.type = SDL_EVENT_MOUSE_WHEEL;
    wheel.wheel.y = -3;
    port_ui_event(&wheel);
    for (int i = 0; i < 40; i++) { // (it scrolls smoothly)
        show();
        SDL_Delay(10);
    }
    CHECK(help() != before);
    CHECK(port_ui_input("page.sound"));
    show();
    show();
    point(200, 319);
    // another size, where the pointer is on another row or on none
    for (const auto &[width, height] : {std::pair{640, 480}, {1280, 960}, {1920, 1080}, {640, 360}, {1280, 720}}) {
        CHECK(port_ui_frame(width, height) != nullptr && port_ui_frame(width, height) != nullptr);
        CHECK(focused_volume() == SETTING_VOLUME_EFFECTS);
    }
    // the first picture of a size is as the second: nothing lit that the pointer is not on
    point(0, 0);
    for (const auto &[width, height] : {std::pair{640, 480}, {1920, 1080}, {1280, 720}}) {
        std::vector<uint32_t> first(size_t(width) * height, 0xFF000000u), second = first;
        port_ui_draw_pixels(first.data(), width, height);
        port_ui_draw_pixels(second.data(), width, height);
        CHECK(first == second);
    }
    port_ui_input("close");
}

void notice_clear_of_menu() {
    const auto closed = notice_rows(1280, 720);
    CHECK(port_ui_input("page.sound"));
    SDL_Event away{}; // (the pointer, left on the title's ring, is on a row in a smaller picture, and takes the focus there)
    away.type = SDL_EVENT_MOUSE_MOTION;
    port_ui_event(&away);
    for (const auto &[width, height] : {std::pair{640, 360}, {640, 480}, {1280, 720}, {1280, 800}, {1280, 960}, {1920, 1080},
                                        {2560, 1080}, {3440, 1440}, {1080, 1920}}) {
        const double unit = std::min(width / 1260.0, height / 780.0);
        const double top = (height - 730 * unit) / 2, keys = height - top - 47 * unit, sections = top + 119 * unit;
        const auto [first, last] = notice_rows(width, height);
        const bool above = first >= 0 && last < top;
        const bool within = first > sections && last < keys;
        if (!above && !within) {
            std::fprintf(stderr, "%dx%d: the notice is at %d to %d, the menu from %.0f, its keys from %.0f\n", width, height,
                         first, last, top, keys);
        }
        CHECK(above || within);
        CHECK(above == (top > 60 * unit)); // (above it wherever there is room)
    }
    port_ui_input("close");
    CHECK(notice_rows(1280, 720) == closed); // (back in its own place)
    port_notice_for(0.0, "gone at once");
}

// Every size of the list can be stepped to, also where the screen has no room for it, or the list has it twice
void window_sizes() {
    CHECK(SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE));
    CHECK(SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER, "software", SDL_HINT_OVERRIDE)); // (no graphics card's driver)
    CHECK(port_window_open(0));
    ui::SettingsRows rows;
    const int tab = rows.tab_of("graphics");
    int row = 0;
    while (row < rows.row_count(tab) - 1 && std::string_view(rows.row(tab, row).label) != "Window Size") {
        row++;
    }
    const int count = rows.shape(tab, row).choice_count;
    CHECK(count == 5);
    rows.choose(tab, row, 0);
    for (int at = 1; at < count; at++) {
        CHECK(rows.shape(tab, row).current == at - 1);
        rows.choose(tab, row, rows.shape(tab, row).current + 1);
    }
    CHECK(rows.shape(tab, row).current == count - 1);
}

} // namespace

// (the program's own, main_host.c)
extern "C" PortOptions port_options;
PortOptions port_options;
extern "C" void port_log(const char *, ...) {}

// The page Cheats: not there until the title's ring is clicked five times in a row, and gone after five more
void cheats_hidden() {
    static const char *const from[] = {"One", "Two"};
    static const PortCheatStage stages[] = {{3, "First Place", 1, from}, {7, "Second Place", 2, from}};
    const auto clicks = [](int count) {
        for (int i = 0; i < count; i++) {
            CHECK(mouse(SDL_BUTTON_LEFT, EMBLEM_X, EMBLEM_Y));
            show();
        }
    };

    port_cheat_stages = [](const PortCheatStage **list) {
        *list = stages;
        return 2;
    };
    CHECK(port_setting(SETTING_SHOW_CHEATS) == 0 && ui::SettingsRows().tab_of("cheats") < 0);
    CHECK(port_ui_input("page.quit"));
    show();
    clicks(4);
    SDL_Delay(1600); // (too late for the fifth)
    clicks(1);
    CHECK(port_setting(SETTING_SHOW_CHEATS) == 0);
    clicks(4);
    CHECK(port_setting(SETTING_SHOW_CHEATS) == 1 && ui::SettingsRows().tab_of("cheats") >= 0);
    key(SDL_SCANCODE_PAGEUP); // (Quit stayed the open page: Report, then Cheats, are before it)
    key(SDL_SCANCODE_PAGEUP);
    show();
    key(SDL_SCANCODE_RETURN);
    CHECK(port_cheat_invincible == 1);
    key(SDL_SCANCODE_RETURN);
    CHECK(port_cheat_invincible == 0);
    key(SDL_SCANCODE_DOWN); // Place
    key(SDL_SCANCODE_RIGHT);
    key(SDL_SCANCODE_DOWN); // Way In
    key(SDL_SCANCODE_RIGHT);
    show();
    key(SDL_SCANCODE_DOWN); // Go There
    key(SDL_SCANCODE_RETURN);
    int stage = 0, entrance = 0;
    CHECK(port_cheat_take_place(&stage, &entrance) && stage == 7 && entrance == 1);
    key(SDL_SCANCODE_DOWN); // All Weapons
    key(SDL_SCANCODE_RETURN);
    CHECK(port_cheat_take_things() == PORT_CHEAT_WEAPONS);
    clicks(5); // (hides the page that is open: the first one then)
    CHECK(port_setting(SETTING_SHOW_CHEATS) == 0 && ui::SettingsRows().tab_of("cheats") < 0 && port_ui_is_open());
    port_ui_toggle();
    port_setting_reset(SETTING_SHOW_CHEATS);
}

int main() {
    const PortControls defaults = port_controls_defaults();
    port_settings_defaults();
    port_controls_set(&defaults);
    names();
    port_ui_init(0);
    opened_and_closed();
    graphics_cards();
    rows_changed();
    bindings_reset();
    quit_asks();
    resets_ask();
    held_open();
    video_tape();
    counter();
    drawn();
    card_saves();
    cheats_hidden();
    notice();
    notice_clear_of_menu();
    pointer_at_rest();
    window_sizes();
    port_ui_shutdown();
    std::printf(failures == 0 ? "ui_open: all passed\n" : "ui_open: %d failed\n", failures);
    return failures != 0;
}
