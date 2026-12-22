// The player menu (player_menu.hpp): the keys, the controller and the mouse given to the model, and the page written.
// From Holyland (github.com/verdite-project/holyland), by way of Citadel, less their first-start setup.
#include "player_menu.hpp"

#include <SDL3/SDL.h>

#include <RmlUi/Core.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

#include "card_saves.hpp"
#include "key_glyphs.hpp"
#include "menu_hint.hpp"
#include "menu_model.hpp"
#include "pad_glyphs.hpp"
#include "ring_pictures.hpp"
#include "rows_rml.hpp"
#include "settings_rows.hpp"

extern "C" {
#include "port/controls.h"
#include "port/menu_sounds.h"
#include "port/platform.h"
#include "port/settings.h"
#include "port/version.h"
}

namespace ui {
namespace {

constexpr uint64_t PAD_DELAY_MS = 400;  // a held direction repeats after this
constexpr uint64_t PAD_REPEAT_MS = 110; // and then this often
constexpr float RING_DP = 58, EMBLEM_DP = 84; // the pictures' sides in menu.rcss
constexpr int STICK_HALF = 16384;       // the left stick past half way is a direction

int key_input(SDL_Scancode key, SDL_Keymod modifiers) {
    switch (key) {
    case SDL_SCANCODE_UP:
    case SDL_SCANCODE_W:
        return int(MenuInput::up);
    case SDL_SCANCODE_DOWN:
    case SDL_SCANCODE_S:
        return int(MenuInput::down);
    case SDL_SCANCODE_LEFT:
    case SDL_SCANCODE_A:
        return int(MenuInput::left);
    case SDL_SCANCODE_RIGHT:
    case SDL_SCANCODE_D:
        return int(MenuInput::right);
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
    case SDL_SCANCODE_SPACE:
        return int(MenuInput::confirm);
    case SDL_SCANCODE_ESCAPE:
    case SDL_SCANCODE_BACKSPACE:
        return int(MenuInput::back);
    case SDL_SCANCODE_E:
    case SDL_SCANCODE_PAGEDOWN:
        return int(MenuInput::next_tab);
    case SDL_SCANCODE_Q:
    case SDL_SCANCODE_PAGEUP:
        return int(MenuInput::previous_tab);
    case SDL_SCANCODE_TAB:
        return int((modifiers & SDL_KMOD_SHIFT) != 0 ? MenuInput::previous_tab : MenuInput::next_tab);
    case SDL_SCANCODE_DELETE:
        return int(MenuInput::clear);
    default:
        return -1;
    }
}

int pad_input(Uint8 button) {
    switch (button) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP:
        return int(MenuInput::up);
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
        return int(MenuInput::down);
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
        return int(MenuInput::left);
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
        return int(MenuInput::right);
    case SDL_GAMEPAD_BUTTON_SOUTH:
        return int(MenuInput::confirm);
    case SDL_GAMEPAD_BUTTON_EAST:
        return int(MenuInput::back);
    case SDL_GAMEPAD_BUTTON_WEST:
        return int(MenuInput::clear);
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
        return int(MenuInput::previous_tab);
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
        return int(MenuInput::next_tab);
    default:
        return -1;
    }
}

bool repeats(int input) {
    return input == int(MenuInput::up) || input == int(MenuInput::down) || input == int(MenuInput::left) ||
           input == int(MenuInput::right);
}

bool is_input(Uint32 type) {
    switch (type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
    case SDL_EVENT_TEXT_INPUT:
    case SDL_EVENT_TEXT_EDITING:
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_WHEEL:
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        return true;
    default:
        return false;
    }
}

// The clicks on the title's ring that show the page Cheats, or hide it again: Holyland's five in a row
constexpr int CLICKS_FOR_CHEATS = 5;
constexpr Uint64 CLICK_GAP_MS = 1500; // a click later than this after the last starts the count again

bool inside(Rml::Element *element, const char *id) {
    for (; element != nullptr; element = element->GetParentNode()) {
        if (element->GetId() == id) {
            return true;
        }
    }
    return false;
}

// The number in the attribute of the element or its nearest parent that has it
bool find_attribute(Rml::Element *element, const char *name, int &out) {
    for (; element != nullptr; element = element->GetParentNode()) {
        if (Rml::Variant *value = element->GetAttribute(name)) {
            out = value->Get<int>();
            return true;
        }
    }
    return false;
}

// A window's point as the context's pixel (the context is the renderer's output: SDL's points times the density)
float pixel(const SDL_Event &event, float point) {
    SDL_Window *window = SDL_GetWindowFromEvent(&event);
    const float density = window != nullptr ? SDL_GetWindowPixelDensity(window) : 1.0f;
    return point * (density > 0.0f ? density : 1.0f);
}

} // namespace

struct PlayerMenu::State final : Rml::EventListener {
    Rml::Context *context = nullptr;
    Rml::ElementDocument *document = nullptr;
    SettingsRows rows;
    MenuModel model{rows};
    bool open = false;
    bool pad_used = false; // the prompts: the controller's, once it was used, else the keyboard's
    PadFamily pad_family = PadFamily::xbox; // the controller last used (or the first open): whose pictures show
    int pad_held = -1;     // a held direction (MenuInput), repeated; -1 none
    uint64_t pad_next_ms = 0;
    bool l3 = false, r3 = false;
    int stick_x = 0, stick_y = 0, stick = -1;
    std::string shown_tabs, shown_emblem, shown_rows, shown_help, shown_prompts;
    // The list's scrolling: it follows the focus after a key or a button, not after the pointer (the wheel's place is
    // kept), and starts from the top on another section
    bool follow_focus = false;
    int shown_page = -1;
    Rml::ElementDocument *hint_document = nullptr; // the "how to open" hint (menu_hint.hpp)
    MenuHint hint;
    bool hint_visible = false;
    std::string shown_hint;

    void ProcessEvent(Rml::Event &event) override;
    void press(MenuInput input);
    void set_open(bool now);
    void hold(int input);
    void play_cue();
    void toggle();
    bool chord(const SDL_Event &event);
    void stick_moved(const SDL_Event &event);
    void write(float dp);
    void scroll_rows(int page, const MenuModel &shown);
    void update_hint();
    PadFamily first_pad_family(bool &connected) const;
    void use_pad(SDL_JoystickID id);
    std::string button(PadButton pad, const char *key) const;
    std::string prompts_rml() const;
    void part(const char *id, std::string &shown, std::string now);
    void click(int x, int y);
    void click_emblem();
    void point();
    bool pointing = false; // the mouse was the last in use: moved or its wheel turned, and no key or button since
    Rml::Vector2i pointer{-1, -1};
    int emblem_clicks = 0;
    Uint64 emblem_clicked_ms = 0;
};

namespace {

// The key bound to the menu; F1 when none is, which then opens it
int menu_key() {
    for (int slot = 0; slot < BINDING_PAD_SLOT; slot++) {
        const int binding = port_controls()->bindings[ACTION_PLAYER_MENU][slot];
        if (binding != BINDING_NONE) {
            return binding;
        }
    }
    return BINDING_KEY | SDL_SCANCODE_F1;
}

std::string menu_key_rml() {
    char label[64] = "";
    port_controls_binding_label(menu_key(), label, sizeof(label));
    return key_glyph_rml(label);
}
} // namespace

// An input into the model, the menu closed when it asks
void PlayerMenu::State::press(MenuInput input) {
    pointing = false;
    follow_focus = true;
    if (model.press(input) == MenuResult::close) {
        set_open(false);
    }
    play_cue();
}

// By its own key: opened or closed, with the sound for it
void PlayerMenu::State::toggle() {
    set_open(!open);
    port_menu_sound(open ? PORT_MENU_SOUND_CONFIRM : PORT_MENU_SOUND_BACK);
}

// The game's sound for what the last input did
void PlayerMenu::State::play_cue() {
    switch (model.take_cue()) {
    case MenuCue::move:
        port_menu_sound(PORT_MENU_SOUND_MOVE);
        break;
    case MenuCue::confirm:
        port_menu_sound(PORT_MENU_SOUND_CONFIRM);
        break;
    case MenuCue::back:
        port_menu_sound(PORT_MENU_SOUND_BACK);
        break;
    case MenuCue::refused: // (the game makes none)
    case MenuCue::none:
        break;
    }
}

// A controller was used: the prompts show its buttons, in its family's pictures
void PlayerMenu::State::use_pad(SDL_JoystickID id) {
    pad_used = true;
    pad_family = ui::pad_family(SDL_GetGamepadTypeForID(id));
    rows.set_pad_family(pad_family);
}

// A prompt's button: the controller's picture once it was used, else the key's (SDL's name: "Return"; "Up" the
// up and down arrows, "Left" the left and right)
std::string PlayerMenu::State::button(PadButton pad, const char *key) const {
    if (pad_used) {
        return pad_glyph_rml(pad_family, pad);
    }
    const std::string_view name = key;
    if (name == "Up") {
        return key_glyph_rml("Up") + key_glyph_rml("Down");
    }
    if (name == "Left") {
        return key_glyph_rml("Left") + key_glyph_rml("Right");
    }
    return key_glyph_rml(name);
}

// The keys along the bottom, for what has the focus: a list, a key binding, a slot waiting, or any other row
std::string PlayerMenu::State::prompts_rml() const {
    std::string out;
    auto prompt = [&out](const std::string &keys, const char *words) {
        out += "<prompt>" + keys + "<words>" + words + "</words></prompt>";
    };
    if (port_controls_listening(nullptr, nullptr) != 0) {
        out += "<prompt><words>Press the key or button</words></prompt>";
        prompt(key_glyph_rml("F1"), "Stop");
        prompt(key_glyph_rml("Delete"), "Empty");
        return out;
    }
    if (model.list_open()) {
        prompt(button(PadButton::dpad_vertical, "Up"), "Highlight");
        prompt(button(PadButton::south, "Return"), "Choose");
        prompt(button(PadButton::east, "Escape"), "Close the List");
        return out;
    }
    prompt(button(PadButton::dpad_vertical, "Up"), "Move");
    const RowKind kind =
        model.row() >= 0 ? rows.shape(model.tab(), model.row()).kind : RowKind::heading;
    if (kind == RowKind::binding) {
        prompt(button(PadButton::south, "Return"), "Set");
        prompt(button(PadButton::west, "Delete"), "Empty");
    } else if (kind == RowKind::number) {
        prompt(button(PadButton::dpad_horizontal, "Left"), "Change");
    } else {
        prompt(button(PadButton::south, "Return"), "Choose");
    }
    prompt(button(PadButton::left_shoulder, "Q") + button(PadButton::right_shoulder, "E"), "Section");
    prompt(button(PadButton::east, "Escape"), "Back");
    prompt(pad_used ? pad_glyph_rml(pad_family, PadButton::start) : menu_key_rml(), "Close");
    return out;
}

void PlayerMenu::State::set_open(bool now) {
    if (now == open || document == nullptr) {
        return;
    }
    open = now;
    pad_held = -1;
    pointing = false;
    if (open) {
        hint.found(); // (the menu was found: the hint has done its job for this run)
        int count = 0;
        SDL_JoystickID *pads = pad_used ? nullptr : SDL_GetGamepads(&count);
        if (pads != nullptr && count > 0) {
            // (the slots' buttons before any is pressed: the first controller open's; a pressed one sets its own)
            pad_family = ui::pad_family(SDL_GetGamepadTypeForID(pads[0]));
            rows.set_pad_family(pad_family);
        }
        SDL_free(pads);
        card_saves_menu_opened();
        model.open_at(model.tab());
        shown_page = -1; // (from the top)
        document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
    } else {
        port_controls_listen_cancel();
        document->Hide();
    }
}

void PlayerMenu::State::hold(int input) {
    pad_held = repeats(input) ? input : -1;
    pad_next_ms = SDL_GetTicks() + PAD_DELAY_MS;
}

// L3 + R3 together open and close the menu; true when the event was one of them and the menu takes it
bool PlayerMenu::State::chord(const SDL_Event &event) {
    if (event.type != SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.type != SDL_EVENT_GAMEPAD_BUTTON_UP) {
        return false;
    }
    const bool down = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
    if (event.gbutton.button == SDL_GAMEPAD_BUTTON_LEFT_STICK) {
        l3 = down;
    } else if (event.gbutton.button == SDL_GAMEPAD_BUTTON_RIGHT_STICK) {
        r3 = down;
    } else {
        return false;
    }
    if (down && l3 && r3) {
        use_pad(event.gbutton.which);
        toggle();
        return true;
    }
    return open;
}

// The left stick past half way is a direction, pressed once and held
void PlayerMenu::State::stick_moved(const SDL_Event &event) {
    if (event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX) {
        stick_x = event.gaxis.value;
    } else if (event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) {
        stick_y = event.gaxis.value;
    } else {
        return;
    }
    int now = -1;
    if (stick_y < -STICK_HALF) {
        now = int(MenuInput::up);
    } else if (stick_y > STICK_HALF) {
        now = int(MenuInput::down);
    } else if (stick_x < -STICK_HALF) {
        now = int(MenuInput::left);
    } else if (stick_x > STICK_HALF) {
        now = int(MenuInput::right);
    }
    if (now == stick) {
        return;
    }
    stick = now;
    if (now >= 0) {
        use_pad(event.gaxis.which);
        press(MenuInput(now));
    }
    hold(now);
}

// The row under the pointer takes the focus, while it is the pointer that is in use. (Not by RmlUi's Mouseover: that comes as
// well when the page moves under a pointer at rest, or is written again, and would take the focus back from the keys.)
void PlayerMenu::State::point() {
    int row = 0;
    if (pointing && find_attribute(context->GetHoverElement(), "data-row", row)) {
        model.point_at_row(row);
        model.take_cue(); // (silent: the mouse passes over many)
    }
}

void PlayerMenu::State::ProcessEvent(Rml::Event &event) {
    Rml::Element *target = event.GetTargetElement();
    int value = 0;
    // (on the press, not the click: a page written again between press and release would lose the click)
    if (event.GetId() != Rml::EventId::Mousedown || event.GetParameter<int>("button", 0) != 0) {
        return;
    }
    pad_used = false;
    if (inside(target, "emblem")) {
        click_emblem();
        return;
    }
    int row = 0;
    if (find_attribute(target, "data-tab", value)) {
        model.click_tab(value);
    } else if (find_attribute(target, "data-choice", value)) {
        model.click_choice(value);
    } else if (find_attribute(target, "data-slot", value) && find_attribute(target, "data-row", row)) {
        model.click_slot(row, value);
    } else if (find_attribute(target, "data-step", value) && find_attribute(target, "data-row", row)) {
        model.click_step(row, value);
    } else if (find_attribute(target, "data-row", value)) {
        model.click_row(value);
    } else {
        model.click_row(-1); // outside the rows: closes an open list
    }
    play_cue();
}

// The page that is open stays open; Cheats itself, as it goes, gives way to the first
void PlayerMenu::State::click_emblem() {
    const Uint64 now = SDL_GetTicks();
    emblem_clicks = now - emblem_clicked_ms <= CLICK_GAP_MS ? emblem_clicks + 1 : 1;
    emblem_clicked_ms = now;
    if (emblem_clicks < CLICKS_FOR_CHEATS) {
        port_menu_sound(PORT_MENU_SOUND_MOVE);
        return;
    }
    emblem_clicks = 0;
    const char *page = rows.tab(model.tab()).id;
    port_setting_choose(SETTING_SHOW_CHEATS, port_setting(SETTING_SHOW_CHEATS) == 0);
    model.open_at(rows.tab_of(page));
    port_menu_sound(PORT_MENU_SOUND_CONFIRM);
}

// One part of the page written again, if it changed
void PlayerMenu::State::part(const char *id, std::string &shown, std::string now) {
    if (now == shown) {
        return;
    }
    if (Rml::Element *element = document->GetElementById(id)) {
        element->SetInnerRML(now);
    }
    shown = std::move(now);
}

// The rows scrolled to what has the focus, once they are written. The new rows are laid out first: before that they
// have no place or size, and scrolling to one goes to the top
void PlayerMenu::State::scroll_rows(int page, const MenuModel &shown) {
    const bool turned = page != shown_page;
    shown_page = page;
    const bool follow = follow_focus || turned;
    follow_focus = false;
    if (!follow) {
        return;
    }
    document->UpdateDocument();
    if (Rml::Element *list = document->GetElementById("rows"); list != nullptr && turned) {
        list->SetScrollTop(0.0f);
    }
    if (shown.row() < 0) {
        return;
    }
    Rml::Element *element = shown.list_open()
                                ? document->QuerySelector("#rows choice.highlighted")
                                : document->GetElementById("row-" + std::to_string(shown.row()));
    if (element != nullptr) {
        element->ScrollIntoView(
            Rml::ScrollIntoViewOptions(Rml::ScrollAlignment::Nearest, Rml::ScrollAlignment::Nearest));
    }
}

void PlayerMenu::State::write(float dp) {
    std::string tabs;
    for (int t = 0; t < rows.tab_count(); t++) {
        const bool selected = t == model.tab();
        tabs += "<tab data-tab=\"" + std::to_string(t) + "\"" + (selected ? " class=\"selected\">" : ">");
        tabs += "<img src=\"" + ring_source(rows.tab(t).id, selected, int(std::lround(RING_DP * dp))) + "\"/><name>";
        rml_escaped(tabs, rows.tab(t).name);
        tabs += "</name></tab>";
    }
    part("tabs", shown_tabs, tabs);
    part("emblem", shown_emblem,
         "<img src=\"" + ring_source("title", true, int(std::lround(EMBLEM_DP * dp))) + "\"/>");
    part("rows", shown_rows, rows_rml(rows, model));
    part("help", shown_help, help_rml(rows, model));
    part("prompts", shown_prompts, prompts_rml());
    scroll_rows(model.tab(), model);
}

PlayerMenu::PlayerMenu() : state_(std::make_unique<State>()) {}

PlayerMenu::~PlayerMenu() = default;

// The first controller open's family, and whether there is one
PadFamily PlayerMenu::State::first_pad_family(bool &connected) const {
    int count = 0;
    SDL_JoystickID *pads = SDL_GetGamepads(&count);
    connected = pads != nullptr && count > 0;
    const PadFamily family = connected ? ui::pad_family(SDL_GetGamepadTypeForID(pads[0])) : PadFamily::xbox;
    SDL_free(pads);
    return family;
}

// The hint shown or hidden, and written again when its keys changed
void PlayerMenu::State::update_hint() {
    if (hint_document == nullptr) {
        return;
    }
    const uint64_t now_ms = SDL_GetTicks();
    if (hint.waiting()) {
        bool connected = false;
        const PadFamily family = first_pad_family(connected);
        hint.tick(port_vblank_count(), now_ms, connected, family);
    }
    const bool show = hint.shown(now_ms);
    if (show) {
        const std::string now = hint.rml(menu_key_rml());
        if (now != shown_hint) {
            if (Rml::Element *element = hint_document->GetElementById("hint")) {
                element->SetInnerRML(now);
            }
            shown_hint = now;
        }
    }
    if (show != hint_visible) {
        hint_visible = show;
        if (show) {
            hint_document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
        } else {
            hint_document->Hide();
        }
    }
}

bool PlayerMenu::load(Rml::Context &context, bool with_hint) {
    State &s = *state_;
    s.context = &context;
    s.hint_document = context.LoadDocument("hint.rml");
    if (s.hint_document != nullptr) {
        s.hint_document->Hide();
    }
    if (!with_hint) {
        s.hint.disable();
    }
    s.document = context.LoadDocument("menu.rml");
    if (s.document == nullptr) {
        return false;
    }
    s.document->AddEventListener(Rml::EventId::Mousedown, &s);
    if (Rml::Element *version = s.document->GetElementById("version")) {
        std::string text;
        rml_escaped(text, port_version[0] != 0 ? port_version : port_build_rev);
        version->SetInnerRML(text);
    }
    s.document->Hide();
    return true;
}

bool PlayerMenu::event(const SDL_Event &event) {
    State &s = *state_;
    if (s.document == nullptr) {
        return false;
    }
    // (the hint follows the input in use, and shows again for a controller connected)
    if (event.type == SDL_EVENT_KEY_DOWN) {
        s.hint.used(false, s.pad_family);
    } else if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        s.hint.used(true, ui::pad_family(SDL_GetGamepadTypeForID(event.gbutton.which)));
    } else if (event.type == SDL_EVENT_GAMEPAD_ADDED) {
        s.hint.pad_connected(SDL_GetTicks(), ui::pad_family(SDL_GetGamepadTypeForID(event.gdevice.which)));
    }
    if (s.chord(event)) {
        return true;
    }
    const bool spare_f1 = event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_F1 &&
                          !event.key.repeat && menu_key() == (BINDING_KEY | SDL_SCANCODE_F1);
    if (!s.open) {
        // (bound, it comes as the action; with nothing bound it must still open)
        if (spare_f1 && port_controls_host_action(&event) != ACTION_PLAYER_MENU) {
            toggle();
            return true;
        }
        return false;
    }
    switch (port_controls_host_action(&event)) {
    case ACTION_PLAYER_MENU:
        toggle();
        return true;
    case ACTION_FULLSCREEN:
        return false; // (the window's, the menu open or not)
    default:
        break;
    }
    if (spare_f1) {
        toggle();
        return true;
    }
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN: {
        const int input = key_input(event.key.scancode, event.key.mod);
        if (input >= 0 && (!event.key.repeat || repeats(input))) {
            s.pad_used = false;
            s.press(MenuInput(input));
        }
        break;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
        s.use_pad(event.gbutton.which);
        if (event.gbutton.button == SDL_GAMEPAD_BUTTON_START) {
            s.toggle();
            break;
        }
        const int input = pad_input(event.gbutton.button);
        if (input >= 0) {
            s.press(MenuInput(input));
            s.hold(input);
        }
        break;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        if (pad_input(event.gbutton.button) == s.pad_held) {
            s.pad_held = -1;
        }
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        s.stick_moved(event);
        break;
    case SDL_EVENT_MOUSE_MOTION: {
        const Rml::Vector2i to(int(pixel(event, event.motion.x)), int(pixel(event, event.motion.y)));
        s.context->ProcessMouseMove(to.x, to.y, 0);
        if (to != s.pointer) { // (SDL tells of a pointer at rest as well, when the window changes under it)
            s.pointer = to;
            s.pointing = true;
            s.point();
        }
        break;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        s.context->ProcessMouseMove(int(pixel(event, event.button.x)), int(pixel(event, event.button.y)), 0);
        if (event.button.button == SDL_BUTTON_RIGHT) {
            s.press(MenuInput::back);
        } else if (event.button.button == SDL_BUTTON_LEFT) {
            s.context->ProcessMouseButtonDown(0, 0);
        }
        break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event.button.button == SDL_BUTTON_LEFT) {
            s.context->ProcessMouseButtonUp(0, 0);
        }
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        s.pointing = true; // (the rows go by under it)
        s.context->ProcessMouseWheel(Rml::Vector2f(0.0f, -event.wheel.y), 0);
        break;
    default:
        break;
    }
    return is_input(event.type);
}

void PlayerMenu::toggle() { state_->toggle(); }

void PlayerMenu::State::click(int x, int y) {
    context->ProcessMouseMove(x, y, 0);
    context->ProcessMouseButtonDown(0, 0);
    context->ProcessMouseButtonUp(0, 0);
}

bool PlayerMenu::input(std::string_view name, bool act) {
    static constexpr struct {
        std::string_view name;
        MenuInput input;
    } inputs[] = {{"up", MenuInput::up},
                  {"down", MenuInput::down},
                  {"left", MenuInput::left},
                  {"right", MenuInput::right},
                  {"confirm", MenuInput::confirm},
                  {"back", MenuInput::back},
                  {"next_tab", MenuInput::next_tab},
                  {"previous_tab", MenuInput::previous_tab},
                  {"clear", MenuInput::clear}};
    // (as if that controller, or the keyboard, were used last: whose buttons the prompts show)
    static constexpr struct {
        std::string_view name;
        PadFamily family;
    } pads[] = {{"pad.xbox", PadFamily::xbox},
                {"pad.playstation", PadFamily::playstation},
                {"pad.nintendo", PadFamily::nintendo}};
    constexpr std::string_view page = "page.", click = "click.";
    State &s = *state_;
    for (const auto &pad : pads) {
        if (pad.name == name) {
            if (act) {
                s.pad_used = true;
                s.pad_family = pad.family;
                s.rows.set_pad_family(pad.family);
                s.hint.used(true, pad.family);
            }
            return true;
        }
    }
    if (name == "keyboard") {
        s.pad_used = s.pad_used && !act;
        return true;
    }
    if (name == "hint") { // (runs by script show none by themselves)
        if (act) {
            s.hint = MenuHint();
            s.hint.tick(MenuHint::START_VBLANKS, SDL_GetTicks(), s.pad_used, s.pad_family);
        }
        return true;
    }
    if (name == "close") {
        if (act) {
            s.set_open(false);
        }
        return true;
    }
    if (name.substr(0, page.size()) == page) {
        const std::string id(name.substr(page.size()));
        for (const SettingTab &tab : setting_tabs()) {
            if (id == tab.id) {
                if (act) {
                    s.set_open(true);
                    s.model.click_tab(s.rows.tab_of(tab.id));
                }
                return true;
            }
        }
        return false;
    }
    if (name.substr(0, click.size()) == click) {
        int x = 0, y = 0;
        if (std::sscanf(std::string(name).c_str(), "click.%d.%d", &x, &y) != 2) {
            return false;
        }
        if (act && s.open) {
            s.pad_used = false;
            s.click(x, y);
        }
        return true;
    }
    for (const auto &named : inputs) {
        if (named.name == name) {
            if (act && s.open) {
                s.press(named.input);
            }
            return true;
        }
    }
    return false;
}

bool PlayerMenu::shown() const { return state_->open; }

void PlayerMenu::resized() { state_->pointing = false; }

void PlayerMenu::laid_out() {
    if (state_->open) {
        state_->point();
    }
}

bool PlayerMenu::place(int &top, int &keys_top) const {
    const State &s = *state_;
    Rml::Element *window = s.open ? s.document->GetElementById("window") : nullptr;
    Rml::Element *foot = s.open ? s.document->GetElementById("foot") : nullptr;
    if (window == nullptr || foot == nullptr) {
        return false;
    }
    top = int(window->GetAbsoluteTop());
    keys_top = int(foot->GetAbsoluteTop());
    return true;
}

bool PlayerMenu::update_hint() {
    state_->update_hint();
    return state_->hint_visible;
}

void PlayerMenu::update(float dp) {
    State &s = *state_;
    if (!s.open) {
        return;
    }
    const uint64_t now = SDL_GetTicks();
    if (s.pad_held >= 0 && now >= s.pad_next_ms) {
        s.pad_next_ms = now + PAD_REPEAT_MS;
        s.press(MenuInput(s.pad_held));
    }
    card_saves_update();
    s.model.rows_changed(); // (a row may have gone dim or come back: a setting changed elsewhere)
    if (s.open) {
        s.write(dp);
    }
}

} // namespace ui
