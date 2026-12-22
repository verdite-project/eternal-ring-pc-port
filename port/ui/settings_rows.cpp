// The player menu's settings (settings_rows.hpp): the sections and their rows, and the shown sections' shown rows (one
// row's functions: setting_row.cpp). The parts at the end are from Holyland, by way of Citadel, and so are many of the
// rows' words.
#include "settings_rows.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <iterator>
#include <optional>
#include <string_view>

#include "card_saves.hpp"
#include "key_glyphs.hpp"

extern "C" {
#include "port/cheats.h"
#include "port/controls.h"
#include "port/hud.h"
#include "port/native.h"
#include "port/platform.h"
#include "port/play_controls.h"
#include "port/problem_report.h"
#include "port/quick_history.h"
#include "port/quicksave.h"
#include "port/savestate.h"
#include "port/screen_look.h"
#include "port/settings.h"
#include "port/sound_iop.h"
#include "port/ui.h"
#include "port/window.h"
}

namespace ui {
namespace {

// Whether the game reads the play actions of port/include/port/play_controls.h (walking, turning, attacking bound
// directly, the mouse's view). Until it does, the rows for them are not shown.
constexpr bool PLAY_ACTIONS_READ = true;
// Whether there are save states for F5 and F7

bool play_actions() { return PLAY_ACTIONS_READ; }

// ---- What the rows share --------------------------------------------------------------------------------------------

constexpr Choice off_on[] = {{"Off", 0}, {"On", 1}};
void describe_percent(int percent, char *out, size_t size) { std::snprintf(out, size, "%d%%", percent); }

// A setting of the table as a row's value: what it will be at the next start, for those that wait until then
template <PortSetting Setting> int get() { return port_setting_next(Setting); }
template <PortSetting Setting> void set(int value) { port_setting_choose(Setting, value); }

// An action that cannot be taken back is asked for twice: within some seconds, and not by one double click. One at a time.
using Clock = std::chrono::steady_clock;
constexpr std::chrono::milliseconds soonest{350}, latest{6000};
void (*asked)(void);
Clock::time_point asked_at;

bool asks(void (*action)(void)) { return asked == action && Clock::now() - asked_at < latest; }
template <void (*Action)(void)> void twice() {
    if (!asks(Action)) {
        asked = Action;
        asked_at = Clock::now();
    } else if (Clock::now() - asked_at >= soonest) {
        asked = nullptr;
        Action();
    }
}

// ---- Graphics -------------------------------------------------------------------------------------------------------

// The native renderer draws this run, and it takes the setting
template <PortSetting Setting> bool native_takes() {
    return port_native_on != 0 && port_setting_info(Setting)->when != SETTING_NOT_YET;
}
bool native_quality() {
    return native_takes<SETTING_RESOLUTION>() || native_takes<SETTING_ANTIALIASING>() ||
           native_takes<SETTING_ANISOTROPY>() || native_takes<SETTING_BENT_TEXTURES>() || native_takes<SETTING_FRAME_RATE>() ||
           native_takes<SETTING_VSYNC>();
}
bool has_native() { return port_gs_has_renderer("native") != 0; }
bool has_soft() { return port_gs_has_renderer("soft") != 0; }
bool never() { return false; }
constexpr Choice renderers[] = {{"Modern (Vulkan)", PORT_RENDERER_NATIVE, has_native},
                                {"PlayStation 2 (software)", PORT_RENDERER_SOFT, has_soft},
                                {"paraLLEl-GS (developers)", PORT_RENDERER_GS, never}};
// This run may draw with another than the one chosen: just changed, named on the command line, or it did not start
bool renderer_waits() { return port_setting_next(SETTING_RENDERER) != port_setting(SETTING_RENDERER); }
// It did not work on this graphics card (port/game_render/native.c); chosen again, the next start tries it again
bool native_failed() { return !port_native_on && port_setting_text(SETTING_NATIVE_FAILED)[0] != 0; }
void set_renderer(int value) {
    if (value == PORT_RENDERER_NATIVE) {
        port_setting_reset(SETTING_NATIVE_FAILED);
    }
    port_setting_choose(SETTING_RENDERER, value);
}
void describe_renderer(int value, char *out, size_t size) {
    if (value == PORT_RENDERER_NATIVE && native_failed()) {
        std::snprintf(out, size, "Modern (Vulkan), failed here");
        return;
    }
    for (const Choice &choice : renderers) {
        if (choice.value == value && renderer_waits()) {
            if (value == port_setting(SETTING_RENDERER)) {
                std::snprintf(out, size, "%s, running now", choice.label);
            } else if (value == port_setting_next(SETTING_RENDERER)) {
                std::snprintf(out, size, "%s, from the next start", choice.label);
            }
        }
    }
}
const char *renderer_note() {
    static char text[96];
    if (native_failed()) {
        return "Modern failed on this graphics card. Choose it again to try it at the next start.";
    }
    for (const Choice &choice : renderers) {
        if (choice.value == port_setting(SETTING_RENDERER) && renderer_waits()) {
            std::snprintf(text, sizeof(text), "Running now: %s.", choice.label);
            return text;
        }
    }
    return nullptr;
}

// The graphics cards of this machine: the first choice leaves it to the renderer
constexpr int GPUS_SHOWN = 4;
const char *gpu_names[GPUS_SHOWN];
Choice gpus[GPUS_SHOWN + 1] = {{"Automatic", 0}, {"", 1}, {"", 2}, {"", 3}, {"", 4}};
int gpu_count() { return std::min(port_native_gpus(gpu_names, GPUS_SHOWN), GPUS_SHOWN); }
std::span<const Choice> gpu_choices() {
    const int count = gpu_count();
    for (int i = 0; i < count; i++) {
        gpus[i + 1].label = gpu_names[i];
    }
    return {gpus, size_t(count + 1)};
}
void know_gpus();
bool several_gpus() { // (asked before the row is used in any way)
    know_gpus();
    return gpu_count() > 1;
}
int get_gpu() {
    const char *chosen = port_setting_text_next(SETTING_GPU);
    const int count = gpu_count();
    for (int i = 0; i < count && chosen[0] != 0; i++) {
        if (std::strstr(gpu_names[i], chosen) != nullptr) {
            return i + 1;
        }
    }
    return 0;
}
void set_gpu(int choice) {
    port_setting_reset(SETTING_NATIVE_FAILED); // (asked for: it is tried again)
    if (choice == 0) {
        port_setting_reset(SETTING_GPU);
    } else if (choice <= gpu_count()) {
        port_setting_choose_text(SETTING_GPU, gpu_names[choice - 1]);
    }
}
const char *gpu_note() {
    static char text[320];
    if (port_native_gpu()[0] == 0) { // (the software renderer draws)
        return "A change is for the next start.";
    }
    std::snprintf(text, sizeof(text), "Running now: %s. A change is for the next start.", port_native_gpu());
    return text;
}

// Why the picture is less than the default: port/game_render/ease.c
const char *resolution_note() {
    static char text[160];
    int lines = 0, of_samples = 0;
    if (!port_native_eased(&lines, &of_samples) || lines == 0) {
        return "";
    }
    std::snprintf(text, sizeof(text), "%d lines now, so that this graphics card keeps up. A size you choose stays.", lines);
    return text;
}
const char *samples_note() {
    static char text[160];
    int lines = 0, of_samples = 0;
    if (!port_native_eased(&lines, &of_samples) || of_samples == 0) {
        return "";
    }
    std::snprintf(text, sizeof(text), "%s now, so that this graphics card keeps up. A number you choose stays.",
                  of_samples == 2 ? "2x" : of_samples == 4 ? "4x" : "Off");
    return text;
}

const char *shader_note() {
    static char text[160];
    const double ms = port_native_shader_slow();
    if (ms <= 0) {
        return "";
    }
    std::snprintf(text, sizeof(text), "Too much for this graphics card: it takes %.1f ms of each picture's time. Without it, "
                  "the card keeps up.", ms);
    return text;
}

constexpr Choice resolutions[] = {{"The window's", PORT_RESOLUTION_WINDOW},
                                  {"1x (448 lines)", 1},
                                  {"2x (896 lines)", 2},
                                  {"3x (1344 lines)", 3},
                                  {"4x (1792 lines)", 4},
                                  {"5x (2240 lines)", 5},
                                  {"6x (2688 lines)", 6},
                                  {"8x (3584 lines)", 8},
                                  {"10x (4480 lines)", 10}};
void describe_resolution(int scale, char *out, size_t size) {
    if (scale == 7 || scale == 9) { // (from settings.json)
        std::snprintf(out, size, "%dx (%d lines)", scale, scale * 448);
    }
}
constexpr Choice shapes[] = {{"Fill the window", PORT_SHAPE_WINDOW}, {"4:3 (the game's)", PORT_SHAPE_4_3},
                             {"16:9", PORT_SHAPE_16_9},              {"16:10", PORT_SHAPE_16_10},
                             {"21:9", PORT_SHAPE_21_9},              {"32:9", PORT_SHAPE_32_9}};
void describe_view(int degrees, char *out, size_t size) {
    std::snprintf(out, size, degrees == PORT_FIELD_OF_VIEW_GAME ? "%d (the game's)" : "%d", degrees);
}
constexpr Choice distances[] = {{"1x (the game's)", 1}, {"2x", 2}};
constexpr Choice samples[] = {{"Off", 1}, {"2x", 2}, {"4x", 4}, {"8x", 8}};
constexpr Choice taps[] = {{"Off", 1}, {"2x", 2}, {"4x", 4}, {"8x", 8}, {"16x", 16}};

constexpr Choice frame_rates[] = {{"30", 30},   {"40", 40},   {"45", 45},   {"60 (the game's)", PORT_FRAME_RATE_GAME},
                                  {"90", 90},   {"120", 120}, {"144", 144}, {"165", 165},
                                  {"180", 180}, {"240", 240}, {"360", 360}, {"The screen's", PORT_FRAME_RATE_SCREEN}};
void describe_frame_rate(int rate, char *out, size_t size) {
    if (rate == PORT_FRAME_RATE_SCREEN) {
        std::snprintf(out, size, "The screen's (%d)", int(std::lround(port_window_refresh_rate())));
    } else if (rate != PORT_FRAME_RATE_GAME) { // (any other from settings.json too)
        std::snprintf(out, size, "%d", rate);
    }
}

// The window's sizes. The heights alone are as wide as the picture's shape; the rest are screens' own, for a screen that has
// room for them.
struct WindowSize {
    int width, height;
};
constexpr WindowSize window_sizes[] = {{0, 720},  {0, 900},     {0, 1080},    {0, 1440},
                                       {0, 2160}, {2560, 1600}, {3440, 1440}, {3840, 2400}};
constexpr Choice window_size_choices[] = {{"720p", 0},  {"900p", 1},        {"1080p", 2},       {"1440p", 3},
                                          {"4K", 4},    {"2560 x 1600", 5}, {"3440 x 1440", 6}, {"3840 x 2400", 7}};
static_assert(std::size(window_sizes) == std::size(window_size_choices));
std::array<Choice, std::size(window_size_choices)> window_sizes_here;
std::span<const Choice> window_choices() {
    PortWindowPlace place;
    size_t count = 0;
    port_window_place(&place);
    for (const Choice &choice : window_size_choices) {
        const WindowSize &size = window_sizes[choice.value];
        if (size.width == 0 || (size.width <= place.screen_width && size.height <= place.screen_height)) {
            window_sizes_here[count++] = choice;
        }
    }
    return {window_sizes_here.data(), count};
}
WindowSize window_size(int index) {
    WindowSize size = window_sizes[index];
    if (size.width == 0) {
        int across = 4, down = 3;
        switch (port_native_on != 0 ? port_setting(SETTING_SHAPE) : PORT_SHAPE_4_3) {
        case PORT_SHAPE_16_9:
        case PORT_SHAPE_WINDOW: // (any will do: the most usual)
            across = 16, down = 9;
            break;
        case PORT_SHAPE_16_10:
            across = 16, down = 10;
            break;
        case PORT_SHAPE_21_9:
            across = 21, down = 9;
            break;
        case PORT_SHAPE_32_9:
            across = 32, down = 9;
            break;
        default:
            break;
        }
        size.width = (size.height * across + down / 2) / down;
    }
    return size;
}
// The one chosen last and what it made: a size that did not fit, or that the list has twice, would else be another's or
// none's, and the next step begin from there
struct {
    int index = -1, width = 0, height = 0;
} size_chosen;
int get_window_size() {
    int width = 0, height = 0;
    port_window_size(&width, &height);
    if (size_chosen.index >= 0 && size_chosen.width == width && size_chosen.height == height) {
        return size_chosen.index;
    }
    for (int i = 0; i < int(std::size(window_sizes)); i++) {
        if (window_size(i).width == width && window_size(i).height == height) {
            return i;
        }
    }
    return -1;
}
void set_window_size(int index) {
    port_window_resize(window_size(index).width, window_size(index).height);
    size_chosen.index = index;
    port_window_size(&size_chosen.width, &size_chosen.height);
}
void describe_window_size(int, char *out, size_t size) {
    int width = 0, height = 0;
    port_window_size(&width, &height);
    out[0] = 0; // (a run without a window)
    if (width > 0) {
        std::snprintf(out, size, "%d x %d", width, height);
    }
}
void know_window_sizes();
bool size_known() { // (asked before the row is used in any way)
    know_window_sizes();
    return true;
}
bool windowed() { return port_window_is_open() != 0 && port_window_fullscreen() == 0; }

// vsync and adaptive_sync as one choice
enum Sync { SYNC_OFF, SYNC_ON, SYNC_ADAPTIVE };
constexpr Choice syncs[] = {{"Off", SYNC_OFF}, {"On", SYNC_ON}, {"Adaptive", SYNC_ADAPTIVE}};
int get_sync() {
    return get<SETTING_ADAPTIVE_SYNC>() ? SYNC_ADAPTIVE : get<SETTING_VSYNC>() ? SYNC_ON : SYNC_OFF;
}
void set_sync(int sync) {
    set<SETTING_ADAPTIVE_SYNC>(sync == SYNC_ADAPTIVE);
    if (sync != SYNC_ADAPTIVE) {
        set<SETTING_VSYNC>(sync == SYNC_ON);
    }
}

// The screen shaders (port/screen_look.h), with rows of their own for two of them
constexpr Choice screen_shaders[] = {{"Off", PORT_SCREEN_OFF},
                                     {"Scanlines", PORT_SCREEN_SCANLINES},
                                     {"CRT", PORT_SCREEN_CRT},
                                     {"Curved CRT", PORT_SCREEN_CRT_CURVED},
                                     {"Hyllian CRT", PORT_SCREEN_CRT_HYLLIAN},
                                     {"Retro", PORT_SCREEN_RETRO}};
template <int Shader> bool screen_is() {
    return native_takes<SETTING_SCREEN_SHADER>() && get<SETTING_SCREEN_SHADER>() == Shader;
}
constexpr auto hyllian = screen_is<PORT_SCREEN_CRT_HYLLIAN>;
constexpr auto retro = screen_is<PORT_SCREEN_RETRO>;
bool no_screen_shader() { return get<SETTING_SCREEN_SHADER>() == PORT_SCREEN_OFF; }
void describe_sharpening(int percent, char *out, size_t size) {
    if (percent == 0) {
        std::snprintf(out, size, "Off");
    } else {
        describe_percent(percent, out, size);
    }
}
constexpr Choice crt_masks[] = {{"None", PORT_CRT_MASK_NONE},
                                {"Aperture Grille", PORT_CRT_MASK_APERTURE},
                                {"Aperture Grille 4K", PORT_CRT_MASK_APERTURE_4K},
                                {"Slot Mask", PORT_CRT_MASK_SLOT},
                                {"Slot Mask 4K", PORT_CRT_MASK_SLOT_4K},
                                {"Dot Mask", PORT_CRT_MASK_DOT},
                                {"Dot Mask 4K", PORT_CRT_MASK_DOT_4K},
                                {"TV Shadow Mask", PORT_CRT_MASK_TV}};
constexpr Choice retro_dithers[] = {{"Off", PORT_RETRO_DITHER_NONE},
                                    {"Bayer 2 x 2", PORT_RETRO_DITHER_BAYER2},
                                    {"Bayer 4 x 4", PORT_RETRO_DITHER_BAYER4},
                                    {"Bayer 8 x 8", PORT_RETRO_DITHER_BAYER8},
                                    {"Noise", PORT_RETRO_DITHER_NOISE}};
constexpr Choice retro_tints[] = {{"None", PORT_RETRO_TINT_NONE},     {"Sepia", PORT_RETRO_TINT_SEPIA},
                                  {"Green", PORT_RETRO_TINT_GREEN},   {"Amber", PORT_RETRO_TINT_AMBER},
                                  {"Cold", PORT_RETRO_TINT_COLD},     {"Purple", PORT_RETRO_TINT_PURPLE},
                                  {"Blue", PORT_RETRO_TINT_BLUE},     {"Red", PORT_RETRO_TINT_RED},
                                  {"Pink", PORT_RETRO_TINT_PINK}};
constexpr Choice retro_depths[] = {{"1 bit (2)", 1},  {"2 bit (4)", 2},  {"3 bit (8)", 3},   {"4 bit (16)", 4},
                                   {"5 bit (32)", 5}, {"6 bit (64)", 6}, {"7 bit (128)", 7}, {"8 bit (256)", 8}};

// Retro's presets, each a value for every one of its settings, so that nothing of the look before stays
constexpr PortSetting retro_settings[] = {
    SETTING_RETRO_PIXELS,     SETTING_RETRO_BITS,       SETTING_RETRO_DITHER,     SETTING_RETRO_DITHER_AMOUNT,
    SETTING_RETRO_GRAY,       SETTING_RETRO_TINT,       SETTING_RETRO_GAMMA,      SETTING_RETRO_CONTRAST,
    SETTING_RETRO_SATURATION, SETTING_RETRO_SCANLINES,  SETTING_RETRO_CURVATURE,  SETTING_RETRO_VIGNETTE,
    SETTING_RETRO_BRIGHTNESS, SETTING_RETRO_VHS_CHROMA, SETTING_RETRO_VHS_WOBBLE, SETTING_RETRO_VHS_NOISE,
    SETTING_RETRO_VHS_CUT,    SETTING_RETRO_VHS_SLIP,   SETTING_RETRO_VHS_BARS};
struct RetroPreset {
    const char *name;
    int values[std::size(retro_settings)];
};
constexpr RetroPreset retro_presets[] = {
    {"Queen's Domain", {1, 4, PORT_RETRO_DITHER_BAYER4, 100, 0, PORT_RETRO_TINT_NONE, 100, 108, 100, 0, 0, 0, 100}},
    {"CRT", {1, 6, PORT_RETRO_DITHER_BAYER4, 100, 0, PORT_RETRO_TINT_NONE, 110, 105, 105, 65, 1, 25, 112}},
    {"VHS",
     {1, 7, PORT_RETRO_DITHER_BAYER4, 35, 0, PORT_RETRO_TINT_NONE, 105, 102, 105, 20, 0, 10, 100, 3, 60, 45, 60, 30, 40}},
    {"PS1", {1, 5, PORT_RETRO_DITHER_BAYER4, 55, 0, PORT_RETRO_TINT_NONE, 100, 100, 100, 0, 0, 0, 100}},
    {"Game Boy", {1, 2, PORT_RETRO_DITHER_BAYER8, 100, 1, PORT_RETRO_TINT_GREEN, 140, 105, 100, 0, 0, 0, 110}},
    {"Amber Terminal", {1, 2, PORT_RETRO_DITHER_BAYER8, 100, 1, PORT_RETRO_TINT_AMBER, 140, 110, 100, 0, 0, 10, 110}},
    {"1-Bit", {1, 1, PORT_RETRO_DITHER_BAYER8, 100, 1, PORT_RETRO_TINT_NONE, 110, 115, 100, 0, 0, 0, 100}},
};
constexpr int retro_vhs = 2;
static_assert(std::string_view(retro_presets[retro_vhs].name) == "VHS");
constexpr int retro_custom = -1; // none of them: chosen by itself, it changes nothing
int get_retro_preset() {
    for (int i = 0; i < int(std::size(retro_presets)); i++) {
        bool same = true;
        for (size_t k = 0; k < std::size(retro_settings); k++) {
            same = same && port_setting_next(retro_settings[k]) == retro_presets[i].values[k];
        }
        if (same) {
            return i;
        }
    }
    return retro_custom;
}

// The tape's faults, the last of Retro's settings: their rows show while they are on, also when one after the other is
// turned down to nothing
constexpr size_t tape_first = 13;
static_assert(retro_settings[tape_first] == SETTING_RETRO_VHS_CHROMA);
constexpr size_t tape_faults = std::size(retro_settings) - tape_first;
bool tape_open;
int tape_before[tape_faults]; // what they were when they were turned off in this run
bool tape_has_faults() {
    return std::any_of(retro_settings + tape_first, std::end(retro_settings),
                       [](PortSetting setting) { return port_setting_next(setting) != 0; });
}
int tape_on() {
    tape_open = tape_open || tape_has_faults();
    return tape_open;
}
bool tape() { return retro() && tape_on() != 0; }
void set_tape(int on) {
    const bool known = std::any_of(tape_before, tape_before + tape_faults, [](int value) { return value != 0; });
    if (on == tape_on()) {
        return;
    }
    for (size_t k = 0; k < tape_faults; k++) {
        const PortSetting setting = retro_settings[tape_first + k];
        if (on == 0) {
            tape_before[k] = port_setting_next(setting);
        }
        port_setting_choose(setting, on == 0 ? 0 : known ? tape_before[k] : retro_presets[retro_vhs].values[tape_first + k]);
    }
    tape_open = on != 0;
}
void set_retro_preset(int preset) {
    if (preset != retro_custom) {
        tape_open = false;
    }
    for (size_t k = 0; preset != retro_custom && k < std::size(retro_settings); k++) {
        port_setting_choose(retro_settings[k], retro_presets[preset].values[k]);
    }
}
constexpr auto retro_preset_choices = [] {
    std::array<Choice, std::size(retro_presets) + 1> choices{};
    choices[0] = {"Custom", retro_custom};
    for (size_t i = 0; i < std::size(retro_presets); i++) {
        choices[i + 1] = {retro_presets[i].name, int(i)};
    }
    return choices;
}();

// A setting's row with nothing special about it: its range or choices, and when it is shown
template <PortSetting Setting>
constexpr SettingRow percent_row(const char *label, const char *help, NumberRange range, bool (*shown)()) {
    return {label, help, RowKind::number, {}, range, get<Setting>, set<Setting>, nullptr, describe_percent, shown};
}
template <PortSetting Setting>
constexpr SettingRow choice_row(const char *label, const char *help, std::span<const Choice> choices, bool (*shown)(),
                                const char *(*note)() = nullptr) {
    return {label, help, RowKind::choice, choices, {}, get<Setting>, set<Setting>, nullptr, nullptr, shown, nullptr, note};
}
template <PortSetting Setting> constexpr SettingRow toggle_row(const char *label, const char *help, bool (*shown)()) {
    return {label, help, RowKind::toggle, off_on, {}, get<Setting>, set<Setting>, nullptr, nullptr, shown};
}
constexpr SettingRow heading_row(const char *label, bool (*shown)()) {
    return {label, "", RowKind::heading, {}, {}, nullptr, nullptr, nullptr, nullptr, shown};
}

constexpr Choice hud_areas[] = {
    {"Edges", PORT_HUD_EDGES}, {"21:9", PORT_HUD_21_9}, {"16:9", PORT_HUD_16_9}, {"4:3", PORT_HUD_4_3}};
constexpr Choice hud_fades[] = {{"Off", PORT_HUD_FADE_OFF}, {"Dim", PORT_HUD_FADE_DIM}, {"Hide", PORT_HUD_FADE_HIDE}};
bool wide_picture() { return native_takes<SETTING_HUD_AREA>() && get<SETTING_SHAPE>() != PORT_SHAPE_4_3; }

SettingRow graphics_rows[] = {
    {"Fullscreen",
     "The game over the whole screen.\nF11 does the same.",
     RowKind::toggle,
     off_on,
     {},
     get<SETTING_FULLSCREEN>,
     set<SETTING_FULLSCREEN>},
    {"Window Size",
     "The window's size when not full screen. You can also drag its edges.\nA size larger than the screen becomes the "
     "largest that fits.",
     RowKind::choice,
     window_size_choices,
     {},
     get_window_size,
     set_window_size,
     nullptr,
     describe_window_size,
     size_known,
     windowed},
    {"Picture Shape",
     "How wide the picture is. Wider than 4:3 shows more of the world at both sides.\nThe title and the movies are 4:3 in any.",
     RowKind::choice,
     shapes,
     {},
     get<SETTING_SHAPE>,
     set<SETTING_SHAPE>,
     nullptr,
     nullptr,
     native_takes<SETTING_SHAPE>},
    {"Field of View",
     "How much of the world a 4:3 picture shows across, in degrees. A wider picture adds its sides to that.",
     RowKind::number,
     {},
     {50, 110, 2},
     get<SETTING_FIELD_OF_VIEW>,
     set<SETTING_FIELD_OF_VIEW>,
     nullptr,
     describe_view,
     native_takes<SETTING_FIELD_OF_VIEW>},
    choice_row<SETTING_HUD_AREA>(
        "HUD Area",
        "Where health, magic and the rings are in a wide picture: at its edges, or nearer the middle, as in a picture of "
        "that shape.",
        hud_areas, wide_picture),
    choice_row<SETTING_HUD_FADE>("HUD Fade",
                                 "Health, magic and the rings fade after a few seconds without a fight or a spell, and "
                                 "come back with the next, or when you are hurt or healed.\nDim: to a quarter. Hide: "
                                 "completely, the warning of enemies too.",
                                 hud_fades, native_takes<SETTING_HUD_FADE>),
    {"Draw Distance",
     "How far away the world is still drawn. Its fog and darkness stay where they are, so many places look the same.",
     RowKind::choice,
     distances,
     {},
     get<SETTING_DRAW_DISTANCE>,
     set<SETTING_DRAW_DISTANCE>,
     nullptr,
     nullptr,
     native_takes<SETTING_DRAW_DISTANCE>},
    {"Quality", "", RowKind::heading, {}, {}, nullptr, nullptr, nullptr, nullptr, native_quality},
    {"Resolution",
     "The lines the picture is drawn with, then fitted to the window. The window's: as many as it has.\n"
     "More than the window has makes edges smoother, and asks more of the graphics card.",
     RowKind::choice,
     resolutions,
     {},
     get<SETTING_RESOLUTION>,
     set<SETTING_RESOLUTION>,
     nullptr,
     describe_resolution,
     native_takes<SETTING_RESOLUTION>,
     nullptr,
     resolution_note},
    {"Anti-Aliasing",
     "Smooths the jagged edges of things.",
     RowKind::choice,
     samples,
     {},
     get<SETTING_ANTIALIASING>,
     set<SETTING_ANTIALIASING>,
     nullptr,
     nullptr,
     native_takes<SETTING_ANTIALIASING>,
     nullptr,
     samples_note},
    {"Anisotropic Filtering",
     "Keeps floors and walls sharp where they run away from you.",
     RowKind::choice,
     taps,
     {},
     get<SETTING_ANISOTROPY>,
     set<SETTING_ANISOTROPY>,
     nullptr,
     nullptr,
     native_takes<SETTING_ANISOTROPY>},
    {"Sharpening",
     "Makes the finished picture crisper, most where it is soft.",
     RowKind::number,
     {},
     {0, 100, 5},
     get<SETTING_SHARPENING>,
     set<SETTING_SHARPENING>,
     nullptr,
     describe_sharpening,
     native_takes<SETTING_SHARPENING>,
     no_screen_shader,
     shader_note},
    {"Frame Rate",
     "Pictures a second. The game's own steps stay 60 and its speed the same: the pictures between them show things part "
     "of the way.\nBelow 60 is for a graphics card that does not keep up, or to spare a battery. 40 is even on a 120 Hz "
     "screen, 45 on a 90 Hz one (Steam Deck OLED).",
     RowKind::choice,
     frame_rates,
     {},
     get<SETTING_FRAME_RATE>,
     set<SETTING_FRAME_RATE>,
     nullptr,
     describe_frame_rate,
     native_takes<SETTING_FRAME_RATE>},
    {"VSync",
     "On: each picture waits for the screen, so none is torn.\nOff: pictures are shown a little sooner.\nAdaptive: the "
     "screen waits for the pictures (FreeSync or G-Sync, which must be on in your system's display settings too).",
     RowKind::choice,
     syncs,
     {},
     get_sync,
     set_sync,
     nullptr,
     nullptr,
     native_takes<SETTING_VSYNC>},
    heading_row("Screen Shader", native_takes<SETTING_SCREEN_SHADER>),
    choice_row<SETTING_SCREEN_SHADER>(
        "Screen Shader",
        "The picture as an old television shows it.\nScanlines: dark gaps between the lines.\nCRT: scanlines and a phosphor "
        "grille.\nCurved CRT: the same on a curved screen.\nHyllian CRT: the most detailed, with its own settings "
        "below.\nRetro: fewer pixels and colours, with every part its own setting below.",
        screen_shaders, native_takes<SETTING_SCREEN_SHADER>, shader_note),
    choice_row<SETTING_CRT_MASK>(
        "Phosphor Mask",
        "The pattern of red, green and blue dots on the screen. The 4K masks are larger, for 4K screens.", crt_masks,
        hyllian),
    toggle_row<SETTING_CRT_CURVATURE>("Curvature", "A rounded screen with dark corners.", hyllian),
    percent_row<SETTING_CRT_SCANLINES>("Scanline Strength", "How dark the gaps between lines are.", {0, 100, 4}, hyllian),
    percent_row<SETTING_CRT_BRIGHTNESS>("Brightness", "Light added back for what the mask and scanlines take away.",
                                        {100, 200, 5}, hyllian),
    {"Preset", "A whole look at once. Change any row below after.", RowKind::choice, retro_preset_choices, {},
     get_retro_preset, set_retro_preset, nullptr, nullptr, retro},
    {"Pixel Size",
     "How many of the PlayStation 2's pixels a block is wide and high.\n1: its own pixels. 2 and up: coarser.",
     RowKind::number, {}, {1, 8, 1}, get<SETTING_RETRO_PIXELS>, set<SETTING_RETRO_PIXELS>, nullptr, nullptr, retro},
    choice_row<SETTING_RETRO_BITS>(
        "Colour Depth", "The levels each colour channel has, from 2 (1 bit) to 256 (8 bits, the picture's own).",
        retro_depths, retro),
    choice_row<SETTING_RETRO_DITHER>("Dithering",
                                     "How the shades between two levels are split between them.\nBayer: a grid of "
                                     "dots, the classic look.\nNoise: a grain instead, with no grid.",
                                     retro_dithers, retro),
    percent_row<SETTING_RETRO_DITHER_AMOUNT>(
        "Dither Strength", "How much of the dither pattern; less is a cleaner, more banded picture.", {0, 100, 5}, retro),
    toggle_row<SETTING_RETRO_GRAY>("Grayscale", "Black and white, before the tint.", retro),
    choice_row<SETTING_RETRO_TINT>("Tint",
                                   "A colour laid over the picture: a sepia photograph, a green or amber monitor, a cold "
                                   "night, or a purple, blue, red or pink one.",
                                   retro_tints, retro),
    percent_row<SETTING_RETRO_CONTRAST>("Contrast", "More pushes the shades apart; less draws them together.",
                                        {50, 200, 5}, retro),
    percent_row<SETTING_RETRO_GAMMA>("Gamma", "Above 100% brightens the middle shades; below darkens them.",
                                     {50, 200, 5}, retro),
    percent_row<SETTING_RETRO_SATURATION>("Colour", "How much colour the picture keeps: 0% grey, 200% twice its own.",
                                          {0, 200, 5}, retro),
    percent_row<SETTING_RETRO_SCANLINES>("Scanlines", "The dark gaps between the game's lines.", {0, 100, 4}, retro),
    toggle_row<SETTING_RETRO_CURVATURE>("Curvature", "A rounded screen.", retro),
    percent_row<SETTING_RETRO_VIGNETTE>("Vignette", "Dark corners.", {0, 100, 4}, retro),
    percent_row<SETTING_RETRO_BRIGHTNESS>("Brightness", "Light added back for what the dither and scanlines take away.",
                                          {100, 200, 5}, retro),
    {"Video Tape", "The faults of a worn tape. Turned on they are the VHS preset's; each has its own row then.",
     RowKind::toggle, off_on, {}, tape_on, set_tape, nullptr, nullptr, retro},
    {"Chroma Shift", "How far a worn tape's colour comes apart from the picture, in the game's pixels.", RowKind::number,
     {}, {0, 8, 1}, get<SETTING_RETRO_VHS_CHROMA>, set<SETTING_RETRO_VHS_CHROMA>, nullptr, nullptr, tape},
    percent_row<SETTING_RETRO_VHS_WOBBLE>("Wobble", "Every line sways a little to the sides.", {0, 100, 5}, tape),
    percent_row<SETTING_RETRO_VHS_NOISE>("Tape Noise", "Grain, and white specks where the tape is worn.", {0, 100, 5},
                                         tape),
    percent_row<SETTING_RETRO_VHS_CUT>("Tracking", "A band of noise that drifts up the picture, its lines pulled sideways.",
                                       {0, 100, 5}, tape),
    percent_row<SETTING_RETRO_VHS_SLIP>("Slip", "How far the picture jumps up now and then.", {0, 100, 5}, tape),
    percent_row<SETTING_RETRO_VHS_BARS>("Head Switch", "The ragged strip along the bottom.", {0, 100, 5}, tape),
    {"Advanced", "", RowKind::heading},
    {"Frame Rate Counter",
     "The pictures shown a second, in the top right corner.\nF3 does the same.",
     RowKind::toggle,
     off_on,
     {},
     get<SETTING_SHOW_FPS>,
     set<SETTING_SHOW_FPS>},
    {"PlayStation 2 Textures",
     "The textures of people, spells and the sky bend and swim as they come close, as on the PlayStation 2.\nOff: they "
     "stay straight.",
     RowKind::toggle,
     off_on,
     {},
     get<SETTING_BENT_TEXTURES>,
     set<SETTING_BENT_TEXTURES>,
     nullptr,
     nullptr,
     native_takes<SETTING_BENT_TEXTURES>},
    {"Renderer",
     "What draws the game.\nModern: the graphics card, at any resolution and shape.\nPlayStation 2: the picture as the "
     "PlayStation 2 made it, drawn by the processor. Slow; for comparing.",
     RowKind::choice,
     renderers,
     {},
     get<SETTING_RENDERER>,
     set_renderer,
     nullptr,
     describe_renderer,
     nullptr,
     nullptr,
     renderer_note},
    {"Graphics Card",
     "Which of this computer's graphics cards draws the game.\nAutomatic: the fastest kind.",
     RowKind::choice,
     gpus, // (as many as there are: know_gpus)
     {},
     get_gpu,
     set_gpu,
     nullptr,
     nullptr,
     several_gpus,
     nullptr,
     gpu_note},
};

// ---- Sound ----------------------------------------------------------------------------------------------------------

constexpr NumberRange volume_range = {0, 100, 5};
#define HELD "\nWhile this menu holds the game, a tone lets you hear the new volume."

// (the game is silent now: a tone at the volume just chosen)
void sound_sample(PortSetting setting) {
    const int own = setting == SETTING_VOLUME_MASTER ? 100 : port_setting(setting);
    port_sound_sample(port_setting(SETTING_MUTE) != 0
                          ? 0.0f
                          : float(port_setting(SETTING_VOLUME_MASTER)) * float(own) / 10000.0f);
}
template <PortSetting Setting> void set_volume(int percent) {
    port_setting_choose(Setting, percent);
    sound_sample(Setting);
}
void set_mute(int on) {
    port_setting_choose(SETTING_MUTE, on);
    sound_sample(SETTING_VOLUME_MASTER);
}

const SettingRow sound_rows[] = {
    {"Master Volume", "Everything you hear. The volumes below are parts of this one." HELD, RowKind::number, {},
     volume_range, get<SETTING_VOLUME_MASTER>, set_volume<SETTING_VOLUME_MASTER>, nullptr, describe_percent},
    {"Mute", "No sound at all. The volumes stay as they are for when it is turned off again.", RowKind::toggle, off_on,
     {}, get<SETTING_MUTE>, set_mute},
    {"Volumes", "", RowKind::heading},
    {"Music", "The music of each place." HELD, RowKind::number, {}, volume_range, get<SETTING_VOLUME_MUSIC>,
     set_volume<SETTING_VOLUME_MUSIC>, nullptr, describe_percent},
    {"Sound Effects", "Steps, blows, spells, creatures, doors." HELD, RowKind::number, {}, volume_range,
     get<SETTING_VOLUME_EFFECTS>, set_volume<SETTING_VOLUME_EFFECTS>, nullptr, describe_percent},
    {"Voices", "What people say." HELD, RowKind::number, {}, volume_range, get<SETTING_VOLUME_VOICE>,
     set_volume<SETTING_VOLUME_VOICE>, nullptr, describe_percent},
    {"Movies", "The sound of the movies." HELD, RowKind::number, {}, volume_range, get<SETTING_VOLUME_MOVIES>,
     set_volume<SETTING_VOLUME_MOVIES>, nullptr, describe_percent},
};
#undef HELD

// ---- Controls -------------------------------------------------------------------------------------------------------
// The controls' table (port/include/port/controls.h): each row changes a copy of the one in use and sets it

template <int PortControls::*Field> int get_control() { return port_controls()->*Field; }
template <int PortControls::*Field> void set_control(int value) {
    PortControls c = *port_controls();
    c.*Field = value;
    port_controls_set(&c);
}
bool mouse_lead_shown() { return play_actions() && port_native_on; } // (the pictures between are the modern renderer's)
bool mouse_look_on() { return port_controls()->mouse_look != 0; }
int get_sensitivity() { return int(std::lround(port_controls()->mouse_sensitivity * 100.0)); }
void set_sensitivity(int percent) {
    PortControls c = *port_controls();
    c.mouse_sensitivity = percent / 100.0;
    port_controls_set(&c);
}

// The play actions' presets; Custom once a slot is changed (shown, never chosen)
const auto preset_choices = [] {
    std::array<Choice, PLAY_PRESET_COUNT + 1> choices{};
    for (int preset = 0; preset < PLAY_PRESET_COUNT; preset++) {
        choices[size_t(preset)] = {play_preset_label(preset), preset};
    }
    choices[PLAY_PRESET_COUNT] = {"Custom", -1, never};
    return choices;
}();
int get_preset() { return port_controls_preset_of(port_controls()); }
void set_preset(int preset) {
    PortControls c = *port_controls();
    port_controls_apply_preset(&c, preset);
    port_controls_set(&c);
}

void reset_controls() {
    const PortControls defaults = port_controls_defaults();
    port_controls_set(&defaults);
}
const char *reset_controls_note() { return asks(reset_controls) ? "Press again to reset all controls." : nullptr; }

const SettingRow controls_rows[] = {
    {"Control Preset",
     "Keys and buttons for walking, looking and fighting, all at once. Any of them can be changed in Key Bindings.\n"
     "Twin-stick: walk with the left stick, look with the right.\nOriginal A to D: the game's own four.",
     RowKind::choice, preset_choices, {}, get_preset, set_preset, nullptr, nullptr, play_actions},
    {"Controller", "", RowKind::heading, {}, {}, nullptr, nullptr, nullptr, nullptr, play_actions},
    {"Turning Speed", "How fast the right stick turns you when pushed all the way. 100% is the game's own.",
     RowKind::number, {}, {PORT_STICK_TURN_SPEED_MIN, PORT_STICK_TURN_SPEED_MAX, 10},
     get_control<&PortControls::stick_turn_speed>, set_control<&PortControls::stick_turn_speed>, nullptr,
     describe_percent, play_actions},
    {"Invert Right Stick X", "Pushing the right stick left turns you right.", RowKind::toggle, off_on, {},
     get_control<&PortControls::invert_stick_x>, set_control<&PortControls::invert_stick_x>, nullptr, nullptr,
     play_actions},
    {"Invert Right Stick Y", "Pushing the right stick up looks down.", RowKind::toggle, off_on, {},
     get_control<&PortControls::invert_stick_y>, set_control<&PortControls::invert_stick_y>, nullptr, nullptr,
     play_actions},
    {"Rumble", "The controller shakes when the game says so.", RowKind::toggle, off_on, {},
     get_control<&PortControls::rumble>, set_control<&PortControls::rumble>, nullptr, nullptr, play_actions},
    {"Trigger Press Point",
     "How far a trigger is pulled before it counts as pressed. Less presses sooner.",
     RowKind::number, {}, {PORT_TRIGGER_PRESS_MIN, PORT_TRIGGER_PRESS_MAX, 5},
     get_control<&PortControls::trigger_press>, set_control<&PortControls::trigger_press>, nullptr, describe_percent},
    {"Mouse", "", RowKind::heading, {}, {}, nullptr, nullptr, nullptr, nullptr, play_actions},
    {"Mouse Look", "Moving the mouse turns you and looks up and down.", RowKind::toggle, off_on, {},
     get_control<&PortControls::mouse_look>, set_control<&PortControls::mouse_look>, nullptr, nullptr, play_actions},
    {"Mouse Sensitivity", "How far a move of the mouse turns you.", RowKind::number, {}, {25, 400, 5}, get_sensitivity,
     set_sensitivity, nullptr, describe_percent, play_actions, mouse_look_on},
    {"Low-Latency Mouse Look",
     "The picture turns with the mouse as soon as it moves. Off: with the game's next step. What you hit is the same.",
     RowKind::toggle, off_on, {}, get_control<&PortControls::mouse_lead>, set_control<&PortControls::mouse_lead>, nullptr,
     nullptr, mouse_lead_shown, mouse_look_on},
    {"Invert Mouse Y", "Moving the mouse up looks down.", RowKind::toggle, off_on, {},
     get_control<&PortControls::invert_y>, set_control<&PortControls::invert_y>, nullptr, nullptr, play_actions,
     mouse_look_on},
    {"Reset", "", RowKind::heading},
    {"Reset All Controls", "This page and all key bindings as they were at the first start, when pressed twice.",
     RowKind::action, {}, {}, nullptr, nullptr, twice<reset_controls>, nullptr, nullptr, nullptr, reset_controls_note},
};

// ---- Key Bindings ---------------------------------------------------------------------------------------------------
// A row for each action under a heading for each group: made from the action list, so a new action is a new row

#define SLOTS                                                                                                          \
    "\nTwo keys or mouse buttons, then two controller buttons. Left and Right choose the slot. Confirm waits for the " \
    "next key or button pressed."
constexpr const char *PLAY_HELP = "What you do in play." SLOTS;
constexpr const char *PAD_HELP =
    "A button of the PlayStation 2's controller, as the game knows it: its menus, messages and prompts name it." SLOTS;
constexpr const char *OWN_HELP = "One of this version's own keys." SLOTS;
#undef SLOTS

const char *listening_note() {
    int action = -1;
    if (port_controls_listening(&action, nullptr) == 0) {
        return nullptr;
    }
    static char text[96];
    std::snprintf(text, sizeof(text), "Waiting for the key or button for %s...", port_controls_action_label(action));
    return text;
}

void reset_bindings() {
    PortControls c = *port_controls();
    const PortControls defaults = port_controls_defaults();
    std::copy(&defaults.bindings[0][0], &defaults.bindings[0][0] + ACTION_COUNT * BINDING_SLOTS, &c.bindings[0][0]);
    port_controls_apply_preset(&c, c.play_preset);
    port_controls_set(&c);
}
const char *reset_bindings_note() { return asks(reset_bindings) ? "Press again to reset the key bindings." : nullptr; }
bool bindings_changed() {
    for (int action = 0; action < ACTION_COUNT; action++) {
        if (port_controls_changed(port_controls(), action) != 0) {
            return true;
        }
    }
    return false;
}

struct BindingGroup {
    const char *heading;
    int first, last; // actions, both included
    const char *help;
    bool (*shown)();
};
constexpr BindingGroup binding_groups[] = {
    {"Movement", ACTION_WALK_FORWARD, ACTION_WALK_SLOWLY, PLAY_HELP, play_actions},
    {"Actions", ACTION_INTERACT, ACTION_GAME_MENU, PLAY_HELP, play_actions},
    {"The Controller's Buttons", ACTION_UP, ACTION_SELECT, PAD_HELP, nullptr},
    {"The Controller's Sticks", ACTION_LEFT_STICK_UP, ACTION_RIGHT_STICK_RIGHT, PAD_HELP, nullptr},
    {"This Version's Own", PORT_ACTION_HOST_FIRST, PORT_ACTION_PLAY_FIRST - 1, OWN_HELP, nullptr},
};

std::array<SettingRow, std::size(binding_groups) + ACTION_COUNT + 2> make_binding_rows() noexcept {
    std::array<SettingRow, std::size(binding_groups) + ACTION_COUNT + 2> rows{};
    size_t n = 0;
    for (const BindingGroup &group : binding_groups) {
        rows[n] = {group.heading, "", RowKind::heading};
        rows[n++].shown = group.shown;
        for (int action = group.first; action <= group.last; action++) {
            SettingRow &r = rows[n++];
            r = {port_controls_action_label(action), group.help, RowKind::binding};
            r.shown = group.shown;
            r.note = listening_note;
            r.action = action;
        }
    }
    rows[n++] = {"Reset", "", RowKind::heading};
    rows[n++] = {"Reset Key Bindings",
                 "Every key and button above as its preset and this version's first start had them, when pressed twice. A row "
                 "that you changed has a gold mark.",
                 RowKind::action, {}, {}, nullptr, nullptr, twice<reset_bindings>, nullptr, nullptr, bindings_changed,
                 reset_bindings_note};
    return rows;
}
const auto binding_rows = make_binding_rows();

// ---- Gameplay: quick saves (port/include/port/quicksave.h, quick_history.h) -----------------------------------------

constexpr std::array<Choice, PORT_QUICK_SLOTS> quick_slots = [] {
    constexpr const char *names[] = {"Slot 0", "Slot 1", "Slot 2", "Slot 3", "Slot 4",
                                     "Slot 5", "Slot 6", "Slot 7", "Slot 8", "Slot 9"};
    static_assert(std::size(names) == PORT_QUICK_SLOTS);
    std::array<Choice, PORT_QUICK_SLOTS> choices{};
    for (int slot = 0; slot < PORT_QUICK_SLOTS; slot++) {
        choices[size_t(slot)] = {names[slot], slot};
    }
    return choices;
}();
void describe_slot(int slot, char *out, size_t size) {
    PortQuickInfo info{};
    if (port_quick_info(slot, &info) == 0) {
        std::snprintf(out, size, "Slot %d: empty", slot);
    } else {
        std::snprintf(out, size, "Slot %d: %.*s", slot, int(sizeof(info.place)), info.place);
    }
}
// "Level 12, HP 80/120, MP 30/40. Played 3:05:20."
const char *describe_save(const PortQuickInfo &info) {
    static char text[128];
    const unsigned played = info.clock / PORT_QUICK_CLOCK_RATE;
    std::snprintf(text, sizeof(text), "%.*s: level %d, HP %d/%d, MP %d/%d. Played %u:%02u:%02u.",
                  int(sizeof(info.place)), info.place, int(info.level), int(info.hp), int(info.hp_max), int(info.mp),
                  int(info.mp_max), played / 3600, played / 60 % 60, played % 60);
    return text;
}
const char *slot_note() {
    PortQuickInfo info{};
    return port_quick_info(port_setting(SETTING_QUICK_SLOT), &info) != 0 ? describe_save(info) : nullptr;
}
bool slot_full() {
    PortQuickInfo info{};
    return port_quick_info(port_setting(SETTING_QUICK_SLOT), &info) != 0;
}
// (the game has to run for it: the menu closes)
void quick_save() {
    port_quick_request_save(port_setting(SETTING_QUICK_SLOT));
    port_ui_toggle();
}
void quick_load() {
    port_quick_request_load(port_setting(SETTING_QUICK_SLOT));
    port_ui_toggle();
}

// The history's saves, newest first, chosen by their place
int history_choice = 0;
bool history_any() { return port_quick_history_count() > 0; }
int history_top() { return std::max(port_quick_history_count() - 1, 0); }
int get_history_choice() {
    history_choice = std::min(history_choice, history_top());
    return history_choice;
}
void set_history_choice(int index) { history_choice = index; }
// how long ago it was saved, by the computer's clock: "Just now", "12 min ago", "2 h 5 min ago", "3 days ago"
void describe_age(int64_t time, char *out, size_t size) {
    constexpr long long HOUR = 60, DAY = 24 * HOUR;
    const long long minutes = std::max(0LL, (long long)(std::time(nullptr) - time) / 60);
    if (minutes < 1) {
        std::snprintf(out, size, "Just now");
    } else if (minutes < HOUR) {
        std::snprintf(out, size, "%lld min ago", minutes);
    } else if (minutes < DAY && minutes % HOUR == 0) {
        std::snprintf(out, size, "%lld h ago", minutes / HOUR);
    } else if (minutes < DAY) {
        std::snprintf(out, size, "%lld h %lld min ago", minutes / HOUR, minutes % HOUR);
    } else if (minutes < 2 * DAY) {
        std::snprintf(out, size, "1 day ago");
    } else {
        std::snprintf(out, size, "%lld days ago", minutes / DAY);
    }
}
void describe_history_choice(int index, char *out, size_t size) {
    PortQuickInfo info{};
    if (port_quick_history_info(index, &info) == 0) {
        std::snprintf(out, size, "-");
    } else {
        describe_age(info.time, out, size);
    }
}
const char *history_note() {
    PortQuickInfo info{};
    return port_quick_history_info(get_history_choice(), &info) != 0 ? describe_save(info) : nullptr;
}
void history_load() {
    port_quick_history_request_load(get_history_choice());
    port_ui_toggle();
}

// Save states (port/include/port/savestate.h): the one slot of the keys
bool state_there() {
    int64_t time = 0;
    return port_state_check(0, &time) == nullptr;
}
const char *state_note() {
    static char text[128];
    int64_t time = 0;
    const char *why = port_state_check(0, &time);
    if (why != nullptr) {
        std::snprintf(text, sizeof(text), "None to load: %s.", why);
    } else {
        char age[40];
        describe_age(time, age, sizeof(age));
        std::snprintf(text, sizeof(text), "Saved: %s.", age);
    }
    return text;
}
void state_save() {
    port_state_request_save(0);
    port_ui_toggle();
}
void state_load() {
    port_state_request_load(0);
    port_ui_toggle();
}

constexpr Choice game_speeds[] = {{"1x", 100}, {"1.25x", 125}, {"1.5x", 150}, {"1.75x", 175}, {"2x", 200}};

// Saves from an emulator's memory card (card_saves.hpp): a row for each that is on it
constexpr Choice card_choices[] = {{"Memory Card 1", 0}, {"Memory Card 2", 1}};
template <int Save> SettingRow card_save_row() {
    static_assert(Save < CARD_SAVES);
    return {card_save_label(Save), card_save_help(Save), RowKind::action, {}, {}, nullptr, nullptr,
            [] { card_save_import(Save); }, [](int, char *out, size_t size) { card_save_state(Save, out, size); },
            [] { return card_save_listed(Save); }, [] { return card_save_importable(Save); }, card_save_note};
}

const SettingRow gameplay_rows[] = {
    {"Game Speed",
     "How fast the game goes while you play. Everything is faster alike: you, the creatures and the time of day.\nMessages, "
     "menus, scenes, music and sounds are as before.",
     RowKind::choice, game_speeds, {}, get<SETTING_GAME_SPEED>, set<SETTING_GAME_SPEED>},
    {"Quick Saves", "", RowKind::heading},
    {"Slot",
     "The slot that the quick save keys and the rows below use.\nA quick save is the game's own save, made where you "
     "stand. The save points' saves are not touched.",
     RowKind::choice, quick_slots, {}, get<SETTING_QUICK_SLOT>, set<SETTING_QUICK_SLOT>, nullptr, describe_slot,
     nullptr, nullptr, slot_note},
    {"Quick Save", "Closes this menu and saves. Not while someone talks, in the game's menus or as you die.",
     RowKind::action, {}, {}, nullptr, nullptr, quick_save, nullptr, nullptr, nullptr, slot_note},
    {"Quick Load", "Closes this menu and loads. Creatures are back where the place puts them.", RowKind::action, {},
     {}, nullptr, nullptr, quick_load, nullptr, nullptr, slot_full, slot_note},
    {"Earlier Save",
     "Every quick save is kept here as well, in case one was made at a bad moment: the newest few, then one for every "
     "ten minutes of play, and the last one in each place before you left it.",
     RowKind::number, {}, {0, 0, 1}, get_history_choice, set_history_choice, nullptr, describe_history_choice,
     history_any, nullptr, history_note, -1, history_top},
    {"Load Earlier Save", "Closes this menu and loads. Creatures are back where the place puts them.",
     RowKind::action, {}, {}, nullptr, nullptr, history_load, nullptr, history_any, nullptr, history_note},
    {"Save States", "", RowKind::heading},
    {"Save State",
     "Closes this menu and keeps this very moment, in events and the game's menus too.\nIt is lost with the next update "
     "of this program and with another renderer. To keep your progress, use a quick save or a save point.",
     RowKind::action, {}, {}, nullptr, nullptr, state_save, nullptr, nullptr, nullptr, state_note},
    {"Load State", "Closes this menu and goes back to that very moment.", RowKind::action, {}, {}, nullptr, nullptr,
     state_load, nullptr, state_there, nullptr, state_note},
    {"Saves from an Emulator", "", RowKind::heading},
    {"Choose a Card File",
     "Opens a file chooser to pick a memory card (.ps2) from PCSX2, RetroArch or another PS2 emulator. Its saves of this "
     "game are listed here.\nThe card is only read, never changed.",
     RowKind::action, {}, {}, nullptr, nullptr, card_saves_choose_file, nullptr, nullptr, nullptr, card_saves_note},
    {"Choose a Card Folder",
     "The same for a folder card of PCSX2: a folder with a name like Mcd001.ps2.\nThe card is only read, never changed.",
     RowKind::action, {}, {}, nullptr, nullptr, card_saves_choose_folder, nullptr, nullptr, nullptr, card_saves_note},
    {"Import To", "The memory card that the saves below go to, as the game's own menus count them.", RowKind::choice,
     card_choices, {}, card_saves_target, card_saves_set_target, nullptr, nullptr, card_saves_any},
    card_save_row<0>(), card_save_row<1>(), card_save_row<2>(), card_save_row<3>(),
    card_save_row<4>(), card_save_row<5>(), card_save_row<6>(), card_save_row<7>(),
    {"This Menu", "", RowKind::heading},
    {"Pause While Open",
     "The game holds still while this menu is open, its sound too.\nOff: it goes on behind the menu, and you cannot "
     "move.",
     RowKind::toggle, off_on, {}, get<SETTING_PAUSE_WHEN_OPEN>, set<SETTING_PAUSE_WHEN_OPEN>},
};

// ---- Report a Problem (port/include/port/problem_report.h) -----------------------------------------------------------

void make_report() {
    port_report_start();
    port_ui_toggle(); // (the quick save is made in play; then it is opened again, port/report/problem_report.cpp)
}

const SettingRow report_rows[] = {
    {"Make a Report",
     "Saves a report as one file and opens a form for it in your browser. The game waits until you close this menu. Nothing is sent by the game: "
     "you drag the file into the form, or you do not. The form is on GitHub, where everybody can read what is posted. The "
     "browser opens it with your PC's facts filled in, which GitHub gets with the page's address.\n"
     "In the file: the log, your PC's system, processor, memory, graphics card, screens and controllers, these settings, "
     "the game's last picture, your saves, and a quick save of this moment.\n"
     "Your name, your home folder's, your computer's and e-mail addresses are taken out of the texts.",
     RowKind::action, {}, {}, nullptr, nullptr, make_report, nullptr, nullptr, nullptr, port_report_message},
};

// ---- Quit -----------------------------------------------------------------------------------------------------------

const char *quit_note() { return asks(port_window_quit) ? "Press again to quit." : nullptr; }

const SettingRow quit_rows[] = {
    {"Quit to Desktop",
     "Closes Eternal Ring, when pressed twice.\nNothing is saved for you: what you did since your last save or quick "
     "save is lost.",
     RowKind::action, {}, {}, nullptr, nullptr, twice<port_window_quit>, nullptr, nullptr, nullptr, quit_note},
};

void know_gpus() {
    for (SettingRow &row : graphics_rows) {
        if (row.get == get_gpu) {
            row.choices = gpu_choices();
        }
    }
}

void know_window_sizes() {
    for (SettingRow &row : graphics_rows) {
        if (row.get == get_window_size) {
            row.choices = window_choices();
        }
    }
}

// A section's id is also its ring's name (ring_pictures.cpp)
// ---- Cheats: hidden until the title's ring is clicked five times (player_menu.cpp), as in Holyland --------------------
template <int Things> void give() { port_cheat_give(Things); }

const PortCheatStage *cheat_stages = nullptr;
int cheat_stage, cheat_entrance; // (the stage's place in the list)

int cheat_stage_count() {
    static int count = port_cheat_stages != nullptr ? port_cheat_stages(&cheat_stages) : 0;
    return count;
}
bool stages_found() { return cheat_stage_count() > 0; }
const PortCheatStage &chosen_stage() { return cheat_stages[cheat_stage]; }
void set_cheat_stage(int stage) {
    cheat_stage = stage;
    cheat_entrance = 0;
}
// (some places are of several parts with one name: "Water Shrine (2)")
void describe_stage(int stage, char *out, size_t size) {
    const char *name = cheat_stages[stage].name;
    int part = 1, parts = 0;
    for (int i = 0; i < cheat_stage_count(); i++) {
        if (std::strcmp(cheat_stages[i].name, name) == 0) {
            parts++;
            part += i < stage ? 1 : 0;
        }
    }
    if (parts > 1) {
        std::snprintf(out, size, "%s (%d)", name, part);
    } else {
        std::snprintf(out, size, "%s", name);
    }
}
void describe_entrance(int entrance, char *out, size_t size) {
    std::snprintf(out, size, "%d of %d", entrance + 1, chosen_stage().entrances);
}
const char *entrance_note() {
    static char text[64];
    if (!stages_found()) {
        return nullptr;
    }
    std::snprintf(text, sizeof(text), "This one: from %s.", chosen_stage().from[cheat_entrance]);
    return text;
}

constexpr char give_help[] = "Done once you are in play. A save made after keeps it.";

const SettingRow cheats_rows[] = {
    {"Invincible", "No HP lost. Off again at the next start.", RowKind::toggle, off_on, {},
     [] { return port_cheat_invincible; }, [](int on) { port_cheat_invincible = on; }},
    {"Teleport", "", RowKind::heading, {}, {}, nullptr, nullptr, nullptr, nullptr, stages_found},
    {.label = "Place", .help = "Any place on the disc that a way leads to.", .kind = RowKind::number, .range = {0, 0, 1},
     .get = [] { return cheat_stage; }, .set = set_cheat_stage, .describe = describe_stage, .shown = stages_found,
     .range_max = [] { return cheat_stage_count() - 1; }},
    {.label = "Way In", .help = "Where in that place you arrive, by the place one comes from.", .kind = RowKind::number,
     .range = {0, 0, 1}, .get = [] { return cheat_entrance; }, .set = [](int entrance) { cheat_entrance = entrance; },
     .describe = describe_entrance, .shown = stages_found, .note = entrance_note,
     .range_max = [] { return chosen_stage().entrances - 1; }},
    {.label = "Go There",
     .help = "Takes you there when the menu closes, with all you have. The story does not know that you skipped a part: a "
             "place you could not reach yet may not behave as in a real playthrough.",
     .kind = RowKind::action, .act = [] { port_cheat_go(chosen_stage().stage, cheat_entrance); }, .shown = stages_found,
     .note = port_cheat_message},
    {"Give", "", RowKind::heading},
    {.label = "All Weapons", .help = give_help, .kind = RowKind::action, .act = give<PORT_CHEAT_WEAPONS>,
     .note = port_cheat_message},
    {.label = "All Rings", .help = give_help, .kind = RowKind::action, .act = give<PORT_CHEAT_RINGS>,
     .note = port_cheat_message},
    {.label = "All Items (99 Each)", .help = "Not the keys and the other things of the story.\nDone once you are in play. "
     "A save made after keeps it.", .kind = RowKind::action, .act = give<PORT_CHEAT_ITEMS>, .note = port_cheat_message},
    {.label = "All Gems (99 Each)", .help = give_help, .kind = RowKind::action, .act = give<PORT_CHEAT_GEMS>,
     .note = port_cheat_message},
    {.label = "Everything", .help = give_help, .kind = RowKind::action, .act = give<PORT_CHEAT_ALL>,
     .note = port_cheat_message},
};

bool cheats_shown() { return port_setting(SETTING_SHOW_CHEATS) != 0; }

const SettingTab tabs[] = {
    {"graphics", "Graphics", graphics_rows},     {"sound", "Sound", sound_rows},
    {"controls", "Controls", controls_rows},     {"bindings", "Key Bindings", binding_rows},
    {"gameplay", "Gameplay", gameplay_rows},     {"cheats", "Cheats", cheats_rows, cheats_shown},
    {"report", "Report", report_rows},           {"quit", "Quit", quit_rows},
};

} // namespace

std::span<const SettingTab> setting_tabs() { return tabs; }

// ---- The shown tabs' shown rows -------------------------------------------------------------------------------------
namespace {

bool tab_shown(const SettingTab &t) { return t.shown == nullptr || t.shown(); }

bool row_shown(const SettingRow &r) { return r.shown == nullptr || r.shown(); }

// The shown tab at that place among the shown, or nullptr
const SettingTab *shown_tab(int tab) {
    for (const SettingTab &t : tabs) {
        if (tab_shown(t) && tab-- == 0) {
            return &t;
        }
    }
    return nullptr;
}

// The shown row at that place among the tab's shown, or nullptr
const SettingRow *shown_row(int tab, int row) {
    const SettingTab *t = shown_tab(tab);
    if (t == nullptr) {
        return nullptr;
    }
    for (const SettingRow &r : t->rows) {
        if (row_shown(r) && row-- == 0) {
            return &r;
        }
    }
    return nullptr;
}

const SettingRow empty_row = {"", "", RowKind::heading};

} // namespace

int SettingsRows::tab_count() const {
    int count = 0;
    for (const SettingTab &t : tabs) {
        count += tab_shown(t) ? 1 : 0;
    }
    return count;
}

int SettingsRows::row_count(int tab) const {
    const SettingTab *t = shown_tab(tab);
    int count = 0;
    for (size_t i = 0; t != nullptr && i < t->rows.size(); i++) {
        count += row_shown(t->rows[i]) ? 1 : 0;
    }
    return count;
}

RowShape SettingsRows::shape(int tab, int row) const { return row_shape(this->row(tab, row)); }

void SettingsRows::choose(int tab, int row, int choice) { row_choose(this->row(tab, row), choice); }

void SettingsRows::step(int tab, int row, int delta) { row_step(this->row(tab, row), delta); }

void SettingsRows::activate(int tab, int row) { row_activate(this->row(tab, row)); }

void SettingsRows::listen(int tab, int row, int slot) {
    const SettingRow &r = this->row(tab, row);
    if (r.kind == RowKind::binding) {
        port_controls_listen(r.action, slot);
    }
}

void SettingsRows::clear(int tab, int row, int slot) {
    const SettingRow &r = this->row(tab, row);
    if (r.kind == RowKind::binding) {
        port_controls_set_binding(r.action, slot, BINDING_NONE);
    }
}

std::string SettingsRows::slot_text(int tab, int row, int slot) const {
    return row_slot_text(this->row(tab, row), slot);
}

bool SettingsRows::slot_listening(int tab, int row, int slot) const {
    return row_slot_listening(this->row(tab, row), slot);
}

std::string SettingsRows::slot_rml(int tab, int row, int slot) const {
    const SettingRow &r = this->row(tab, row);
    if (r.kind != RowKind::binding || r.action < 0 || r.action >= ACTION_COUNT || slot < 0 || slot >= BINDING_SLOTS) {
        return {};
    }
    const int binding = port_controls()->bindings[r.action][slot];
    const std::optional<PadButton> button = pad_button_of_binding(binding);
    if (button) {
        return pad_glyph_rml(pad_family_, *button);
    }
    if (BINDING_KIND(binding) != BINDING_KEY && BINDING_KIND(binding) != BINDING_MOUSE) {
        return {}; // (none, or a button with no picture: its words)
    }
    char label[64] = "";
    port_controls_binding_label(binding, label, sizeof(label));
    return key_glyph_rml(label);
}

std::string SettingsRows::row_classes(int tab, int row) const {
    const SettingRow &r = this->row(tab, row);
    return r.kind == RowKind::binding && r.action >= 0 && r.action < ACTION_COUNT &&
                   port_controls_changed(port_controls(), r.action) != 0
               ? "changed"
               : "";
}

bool SettingsRows::choice_enabled(int tab, int row, int choice) const {
    return row_choice_enabled(this->row(tab, row), choice);
}

const SettingRow &SettingsRows::row(int tab, int row) const {
    const SettingRow *r = shown_row(tab, row);
    return r != nullptr ? *r : empty_row;
}

std::string SettingsRows::value_text(int tab, int row) const { return row_value_text(this->row(tab, row)); }

float SettingsRows::number_fraction(int tab, int row) const { return row_number_fraction(this->row(tab, row)); }

const SettingTab &SettingsRows::tab(int tab) const {
    static const SettingTab none = {"", "", {}};
    const SettingTab *t = shown_tab(tab);
    return t != nullptr ? *t : none;
}

int SettingsRows::tab_of(const char *id) const {
    for (int i = 0; i < tab_count(); i++) {
        if (std::strcmp(tab(i).id, id) == 0) {
            return i;
        }
    }
    return -1;
}

} // namespace ui
