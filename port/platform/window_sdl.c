/* The window on SDL3 (port/include/port/window.h): the scanned-out picture drawn 4:3 and letterboxed, and the keyboard
   and the first gamepad as the DualShock 2, through the player's table (port/include/port/controls.h). After Citadel's. */
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/controls.h"
#include "port/fps.h"
#include "port/host.h"
#include "port/input.h"
#include "port/menu_mouse.h"
#include "port/platform.h"
#include "port/play_input.h"
#include "port/window.h"
#include "port/window_size.h"

#define LEAST_WIDTH 320 /* a window cannot be made smaller */
#define LEAST_HEIGHT 240
#define CURSOR_HIDES_MS 2000 /* fullscreen: the cursor goes this long after it moved last */

static SDL_Window *window;
static SDL_Renderer *renderer; /* NULL: the native renderer draws in the window */
static SDL_Texture *texture;
static int texture_width, texture_height;
static SDL_Gamepad *gamepad;
static const PortWindowMenu *menu;
static int cursor_hidden;
static uint64_t cursor_moved_ms;
static int held_back; /* what is held now is not play's until it is let go */
static int mouse_held; /* mouse look: the cursor is hidden and its motion turns the view */

void port_window_set_menu(const PortWindowMenu *its) {
    menu = its;
}

static int menu_open(void) {
    return menu != NULL && menu->is_open();
}

/* ---- A hidden window (developers: --window-sizes) -------------------------------------------------------------- */
#define MOST_SIZES 64
static struct {
    long long step; /* a count of the pictures given to the window */
    int width, height;
} sizes[MOST_SIZES];
static int size_count;

int port_window_hidden_sizes(const char *text) {
    while (*text != '\0') {
        long long step;
        int width, height, used = 0;

        if (size_count == MOST_SIZES || sscanf(text, "%lld:%dx%d%n", &step, &width, &height, &used) != 3 || step < 0 ||
            width < 1 || height < 1 || width > 8192 || height > 8192 || (text[used] != ',' && text[used] != '\0')) {
            return 0;
        }
        sizes[size_count].step = step;
        sizes[size_count].width = width;
        sizes[size_count].height = height;
        size_count++;
        text += used + (text[used] == ',');
    }
    return size_count > 0;
}

static void follow_sizes(void) {
    static long long step;

    for (int i = 0; i < size_count; i++) {
        if (sizes[i].step == step) {
            if (!SDL_SetWindowSize(window, sizes[i].width, sizes[i].height)) {
                port_log("window: %s", SDL_GetError());
            }
            port_log("window: %dx%d from picture %lld on", sizes[i].width, sizes[i].height, step);
        }
    }
    step++;
}

/* ---- The window ------------------------------------------------------------------------------------------------- */
static PortWindowSize size_now; /* as the player left it, fullscreen apart */

static PortWindowSize first_size(void) {
    SDL_DisplayID display = SDL_GetPrimaryDisplay();
    SDL_Rect room = {0, 0, 0, 0};
    PortWindowSize none = {0, 0, 0};

    if (!SDL_GetDisplayUsableBounds(display, &room)) {
        port_log("window: the screen's size: %s", SDL_GetError());
    }
    return port_window_first_size(room.w, room.h, SDL_GetDisplayContentScale(display),
                                  size_count > 0 ? none : port_window_kept_size());
}

int port_window_open(int for_vulkan) {
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (for_vulkan ? SDL_WINDOW_VULKAN : 0);

    /* (a hidden window's run is a test: no controller of the machine's) */
    if (!SDL_Init(size_count > 0 ? SDL_INIT_VIDEO : SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        port_log("window: SDL did not start: %s", SDL_GetError());
        return 0;
    }
    size_now = first_size();
    flags |= size_count > 0 ? SDL_WINDOW_HIDDEN : size_now.maximized ? SDL_WINDOW_MAXIMIZED : 0;
    window = SDL_CreateWindow("Eternal Ring", size_now.width, size_now.height, flags);
    if (window != NULL && !for_vulkan) {
        renderer = SDL_CreateRenderer(window, NULL);
    }
    if (window == NULL || (!for_vulkan && renderer == NULL)) {
        port_log("window: no window: %s", SDL_GetError());
        if (window != NULL) {
            SDL_DestroyWindow(window);
            window = NULL;
        }
        SDL_Quit();
        return 0;
    }
    if (size_count == 0 && !SDL_SetWindowMinimumSize(window, LEAST_WIDTH, LEAST_HEIGHT)) {
        port_log("window: %s", SDL_GetError());
    }
    return 1;
}

void *port_window_handle(void) {
    return window;
}

int port_window_is_open(void) {
    return window != NULL;
}

void port_window_pixels(int *width, int *height) {
    *width = *height = 0;
    if (window != NULL && !SDL_GetWindowSizeInPixels(window, width, height)) {
        *width = *height = 0;
    }
}

static void open_gamepad(SDL_JoystickID id) {
    gamepad = SDL_OpenGamepad(id);
    if (gamepad == NULL) {
        port_log("window: a gamepad that did not open: %s", SDL_GetError());
    }
}

static void close_gamepad(void) {
    if (gamepad != NULL) {
        (void)SDL_RumbleGamepad(gamepad, 0, 0, 0); /* (one without motors, or gone) */
        SDL_CloseGamepad(gamepad);
        gamepad = NULL;
    }
}

/* the first of the gamepads still there, after the one in use went away */
static void next_gamepad(void) {
    int count = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);

    for (int i = 0; i < count && gamepad == NULL; i++) {
        open_gamepad(ids[i]);
    }
    SDL_free(ids);
}

void port_window_close(void) {
    if (window == NULL) {
        return;
    }
    if (size_count == 0) {
        port_window_keep_size(size_now);
    }
    close_gamepad();
    mouse_held = 0;
    cursor_hidden = 0;
    if (texture != NULL) {
        SDL_DestroyTexture(texture);
        texture = NULL;
    }
    if (renderer != NULL) {
        SDL_DestroyRenderer(renderer);
    }
    SDL_DestroyWindow(window);
    renderer = NULL;
    window = NULL;
    SDL_Quit();
}

int port_window_fullscreen(void) {
    return window != NULL && (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
}

void port_window_set_fullscreen(int on) {
    /* (a hidden window stays hidden) */
    if (window != NULL && size_count == 0 && port_window_fullscreen() != (on != 0) && !SDL_SetWindowFullscreen(window, on != 0)) {
        port_log("window: %s", SDL_GetError());
    }
}

void port_window_size(int *width, int *height) {
    *width = window != NULL ? size_now.width : 0;
    *height = window != NULL ? size_now.height : 0;
}

void port_window_resize(int width, int height) {
    SDL_Rect room = {0, 0, 0, 0};
    int top = 0, left = 0, bottom = 0, right = 0;
    PortWindowSize size;

    if (window == NULL || size_count > 0 || port_window_fullscreen()) {
        return;
    }
    if (!SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(window), &room)) {
        port_log("window: the screen's size: %s", SDL_GetError());
    }
    (void)SDL_GetWindowBordersSize(window, &top, &left, &bottom, &right); /* (not every system says) */
    size = port_window_fitting_size(room.w > 0 ? room.w - left - right : 0, room.h > 0 ? room.h - top - bottom : 0, width,
                                    height);
    if ((SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) != 0) {
        (void)SDL_RestoreWindow(window);
    }
    if (!SDL_SetWindowSize(window, size.width, size.height)) {
        port_log("window: %s", SDL_GetError());
        return;
    }
    (void)SDL_SetWindowPosition(window, room.x + left + (room.w - left - right - size.width) / 2,
                                room.y + top + (room.h - top - bottom - size.height) / 2); /* (Wayland's place is its own) */
    size_now = size; /* (the menu shows it at once; the event that follows says what it became) */
}

void port_window_quit(void) {
    SDL_Event quit = {0};

    quit.type = SDL_EVENT_QUIT;
    if (window != NULL && !SDL_PushEvent(&quit)) {
        port_log("window: %s", SDL_GetError());
    }
}

int port_window_unseen(void) {
    const char *driver = SDL_GetHint(SDL_HINT_VIDEO_DRIVER);

    return driver != NULL && (strcmp(driver, "dummy") == 0 || strcmp(driver, "offscreen") == 0);
}

/* Not where nobody sees the window: SDL shows the system's own box even with its drivers that show nothing */
static void show_box(const char *title, const char *text) {
    if (size_count > 0 || port_window_unseen()) {
        return;
    }
    if (window != NULL) {
        (void)SDL_SetWindowRelativeMouseMode(window, false);
    }
    (void)SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, text, window);
}

void port_window_say_fatal(const char *text) {
    show_box("Eternal Ring cannot go on", text);
}

void port_window_say(const char *text) {
    port_log("%s", text);
    if (window != NULL) {
        show_box("Eternal Ring", text);
    }
}

double port_window_refresh_rate(void) {
    const SDL_DisplayMode *mode = window != NULL ? SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window)) : NULL;

    return mode != NULL && mode->refresh_rate >= 1.0f ? (double)mode->refresh_rate : 60.0;
}

static uint16_t held_over; /* what was held when a menu took over or closed: not the pad's until let go */

void port_input_hold_over(void) {
    held_over = 0xFFFF;
}

/* What is held now is neither the pad's nor play's until it is let go */
static void hold_back(void) {
    held_over = 0xFFFF;
    held_back = 1;
}

float port_window_picture_shape = 4.0f / 3.0f;

/* Where a place in the window is in the game's menus: they are in the 4:3 middle of the picture, however wide it is */
static void point(float x, float y) {
    int width = 0, height = 0;
    double high;

    if (!SDL_GetWindowSize(window, &width, &height) || width <= 0 || height <= 0) {
        return;
    }
    high = (double)width / port_window_picture_shape;
    high = high > height ? height : high;
    port_menu_mouse_at(((double)x - width / 2.0) / (high * 4.0 / 3.0) + 0.5, ((double)y - height / 2.0) / high + 0.5);
}

/* An event goes to the slot that waits for a key, else to the menu, else it may press one of the port's own actions */
static void handle_input(const SDL_Event *event) {
    int action;

    /* Alt and Enter: fullscreen, as F11, on most games' example (Enter alone says yes in the menus) */
    if (event->type == SDL_EVENT_KEY_DOWN && event->key.scancode == SDL_SCANCODE_RETURN &&
        (event->key.mod & SDL_KMOD_ALT) != 0 && !port_controls_listening(NULL, NULL)) {
        if (!event->key.repeat && menu != NULL) {
            menu->action(ACTION_FULLSCREEN);
        }
        hold_back();
        return;
    }
    if (port_controls_event(event) || (menu != NULL && menu->event(event))) {
        return;
    }
    if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN && !mouse_held &&
        (event->button.button == SDL_BUTTON_LEFT || event->button.button == SDL_BUTTON_RIGHT)) {
        point(event->button.x, event->button.y);
        port_menu_mouse_button(event->button.button == SDL_BUTTON_RIGHT, 1);
    }
    action = port_controls_host_action(event);
    if (action >= 0 && menu != NULL) {
        menu->action(action);
    }
}

/* The size to open with the next time: not that of fullscreen, nor of a maximized window */
static void note_size(void) {
    SDL_WindowFlags flags = SDL_GetWindowFlags(window);
    int width, height;

    if ((flags & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MINIMIZED)) != 0) {
        return;
    }
    size_now.maximized = (flags & SDL_WINDOW_MAXIMIZED) != 0;
    if (!size_now.maximized && SDL_GetWindowSize(window, &width, &height)) {
        size_now.width = width;
        size_now.height = height;
    }
}

/* A moment of SDL's clock on the program's */
static double moment_of(uint64_t timestamp) {
    double ago = ((double)SDL_GetTicksNS() - (double)timestamp) * 1e-9;

    return port_wall_seconds() - (ago > 0.0 ? ago : 0.0);
}

static void mouse_moved(const SDL_Event *event) {
    cursor_moved_ms = SDL_GetTicks();
    if (mouse_held) {
        port_play_mouse_motion(moment_of(event->motion.timestamp), event->motion.xrel, event->motion.yrel);
    } else {
        point(event->motion.x, event->motion.y);
    }
}

int port_window_read_mouse(void) {
    SDL_Event moved[64];
    int count;

    if (window == NULL || !mouse_held) {
        return 0;
    }
    SDL_PumpEvents(); /* (the others stay in SDL's queue for port_window_events) */
    while ((count = SDL_PeepEvents(moved, 64, SDL_GETEVENT, SDL_EVENT_MOUSE_MOTION, SDL_EVENT_MOUSE_MOTION)) > 0) {
        for (int i = 0; i < count; i++) {
            mouse_moved(&moved[i]);
        }
    }
    port_play_mouse_motion(port_wall_seconds(), 0.0f, 0.0f);
    return 1;
}

void port_window_place(PortWindowPlace *place) {
    const SDL_DisplayMode *mode = window != NULL ? SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window)) : NULL;

    memset(place, 0, sizeof(*place));
    if (window != NULL && (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) == 0 &&
        !SDL_GetWindowSizeInPixels(window, &place->width, &place->height)) {
        place->width = place->height = 0;
    }
    if (mode != NULL) {
        place->screen_width = (int)((float)mode->w * mode->pixel_density + 0.5f);
        place->screen_height = (int)((float)mode->h * mode->pixel_density + 0.5f);
    }
}

static void handle_events(void) {
    SDL_Event event;

    while (SDL_PollEvent(&event)) {
        switch (event.type) {
        case SDL_EVENT_QUIT:
            port_log("window closed");
            port_gs_shutdown(); /* (the window with it) */
            exit(0);
        case SDL_EVENT_GAMEPAD_ADDED:
            if (gamepad == NULL) {
                open_gamepad(event.gdevice.which);
            }
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            if (gamepad != NULL && SDL_GetGamepadID(gamepad) == event.gdevice.which) {
                close_gamepad();
                next_gamepad();
            }
            break;
        case SDL_EVENT_WINDOW_RESIZED:
        case SDL_EVENT_WINDOW_MAXIMIZED:
        case SDL_EVENT_WINDOW_RESTORED:
            note_size();
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            hold_back(); /* (the click or the keys that switched windows are not the game's) */
            break;
        case SDL_EVENT_RENDER_TARGETS_RESET:
        case SDL_EVENT_RENDER_DEVICE_RESET:
            /* the graphics driver began anew: the picture's texture is made again with the next picture */
            port_log("window: the graphics device was reset");
            if (texture != NULL) {
                SDL_DestroyTexture(texture);
                texture = NULL;
            }
            break;
        case SDL_EVENT_MOUSE_MOTION:
            mouse_moved(&event);
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP: /* (wherever it was pressed) */
            if (event.button.button == SDL_BUTTON_LEFT) {
                port_menu_mouse_button(0, 0);
            }
            break;
        default:
            break;
        }
        handle_input(&event);
    }
}

/* In play, with the window in front and no menu of the port's open, the window holds the mouse */
static void hold_mouse(void) {
    int want = port_controls()->mouse_look && port_play_active() && !menu_open() && SDL_GetKeyboardFocus() == window;

    if (want == mouse_held) {
        return;
    }
    if (!SDL_SetWindowRelativeMouseMode(window, want)) {
        port_log("window: the mouse: %s", SDL_GetError());
        return;
    }
    mouse_held = want;
    if (want) {
        (void)SDL_GetRelativeMouseState(NULL, NULL);
    } else {
        float x, y;

        port_play_mouse_released();
        (void)SDL_GetMouseState(&x, &y);
        point(x, y);
    }
}

/* In fullscreen a cursor that nobody moves is out of the picture, but not in the port's menu, which it works in */
static void hide_cursor(void) {
    int want = port_window_fullscreen() && !menu_open() && SDL_GetTicks() - cursor_moved_ms > CURSOR_HIDES_MS;

    if (want != cursor_hidden) {
        if (!(want ? SDL_HideCursor() : SDL_ShowCursor())) {
            port_log("window: the cursor: %s", SDL_GetError());
        }
        cursor_hidden = want;
    }
}

/* the largest 4:3 rectangle in the window, centred */
static SDL_FRect picture_rect(void) {
    int width = LEAST_WIDTH, height = LEAST_HEIGHT;
    SDL_FRect rect;

    if (!SDL_GetRenderOutputSize(renderer, &width, &height)) {
        port_log("window: %s", SDL_GetError());
    }
    rect.w = (float)width;
    rect.h = (float)width * 3.0f / 4.0f;
    if (rect.h > (float)height) {
        rect.h = (float)height;
        rect.w = (float)height * 4.0f / 3.0f;
    }
    rect.x = ((float)width - rect.w) / 2.0f;
    rect.y = ((float)height - rect.h) / 2.0f;
    return rect;
}

/* the frame's pixels into the texture (made again when its size changes) */
static void upload(const PortGsFrame *frame) {
    if (texture == NULL || texture_width != (int)frame->width || texture_height != (int)frame->height) {
        if (texture != NULL) {
            SDL_DestroyTexture(texture);
        }
        texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBX32, SDL_TEXTUREACCESS_STREAMING,
                                    (int)frame->width, (int)frame->height);
        if (texture == NULL) {
            PORT_FATAL("window: no texture: %s", SDL_GetError());
        }
        texture_width = (int)frame->width;
        texture_height = (int)frame->height;
    }
    if (!SDL_UpdateTexture(texture, NULL, frame->rgba, (int)frame->width * 4)) {
        port_log("window: %s", SDL_GetError());
    }
}

void port_window_events(void) {
    if (window != NULL) {
        handle_events();
        hold_mouse();
        hide_cursor();
    }
}

void port_window_present(const PortGsFrame *frame) {
    SDL_FRect rect;

    if (window == NULL) {
        return;
    }
    follow_sizes();
    port_window_events();
    if (renderer == NULL) {
        return;
    }
    if (frame->width != 0 && frame->height != 0) {
        upload(frame);
        port_fps_picture();
    }
    rect = picture_rect();
    if (!SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255) || !SDL_RenderClear(renderer) ||
        (texture != NULL && !SDL_RenderTexture(renderer, texture, NULL, &rect))) {
        port_log("window: %s", SDL_GetError());
    }
    if (menu != NULL && menu->draw != NULL) {
        menu->draw(renderer);
    }
    if (!SDL_RenderPresent(renderer)) {
        port_log("window: %s", SDL_GetError());
    }
}

/* ---- A test's devices --------------------------------------------------------------------------- */
static SDL_Joystick *made_up_pad(void) {
    static SDL_Joystick *made_up;
    SDL_VirtualJoystickDesc desc;

    if (made_up == NULL) {
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.name = "made up";
        made_up = SDL_OpenJoystick(SDL_AttachVirtualJoystick(&desc));
        if (made_up != NULL) { /* (its triggers rest at the low end) */
            SDL_SetJoystickVirtualAxis(made_up, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_MIN_SINT16);
            SDL_SetJoystickVirtualAxis(made_up, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, SDL_MIN_SINT16);
        }
    }
    return made_up;
}

int port_window_test_input(const char *text, int down) {
    const char *driver = window != NULL ? SDL_GetCurrentVideoDriver() : NULL;
    SDL_Event event;
    int binding, code;

    if (driver == NULL || strcmp(driver, "dummy") != 0 || !port_controls_binding_parse(text, &binding)) {
        return 0;
    }
    code = BINDING_CODE(binding);
    SDL_zero(event);
    switch (BINDING_KIND(binding)) {
    case BINDING_KEY:
        event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        event.key.scancode = (SDL_Scancode)code;
        event.key.key = SDL_GetKeyFromScancode((SDL_Scancode)code, SDL_KMOD_NONE, false);
        event.key.down = down != 0;
        /* (an event put in the queue does not change what SDL says is held: the array it hands out is the real one) */
        ((bool *)SDL_GetKeyboardState(NULL))[code] = down != 0;
        return SDL_PushEvent(&event);
    case BINDING_MOUSE:
        if (code != MOUSE_WHEEL_UP && code != MOUSE_WHEEL_DOWN) {
            return 0; /* (what SDL says of the mouse's buttons cannot be changed from here) */
        }
        event.type = SDL_EVENT_MOUSE_WHEEL;
        event.wheel.y = code == MOUSE_WHEEL_UP ? 1.0f : -1.0f;
        return !down || SDL_PushEvent(&event);
    case BINDING_PAD:
        return made_up_pad() != NULL && SDL_SetJoystickVirtualButton(made_up_pad(), code, down != 0);
    case BINDING_TRIGGER:
        return made_up_pad() != NULL &&
               SDL_SetJoystickVirtualAxis(made_up_pad(), code, down ? SDL_MAX_SINT16 : SDL_MIN_SINT16);
    case BINDING_STICK: /* STICK_HALF_*: the stick, then up down left right */
        return made_up_pad() != NULL &&
               SDL_SetJoystickVirtualAxis(made_up_pad(), code / 4 * 2 + (code % 4 < 2 ? 1 : 0),
                                          !down ? 0 : code % 2 == 0 ? SDL_MIN_SINT16 : SDL_MAX_SINT16);
    default:
        return 0;
    }
}

/* ---- The host's devices ------------------------------------------------------------------------- */
/* The game has the input: the window is in front and the port's menu closed */
static int has_input(void) {
    return SDL_GetKeyboardFocus() == window && !menu_open();
}

int port_input_host_play(float *amounts) {
    int play;

    if (window == NULL || size_count > 0) { /* (a hidden window has no input but the scripts') */
        memset(amounts, 0, PLAY_ACTION_COUNT * sizeof(*amounts));
        return 1;
    }
    port_controls_read_play(SDL_GetKeyboardFocus() == window, gamepad, amounts);
    play = has_input() && !held_back;
    held_back = 0;
    return play;
}

#define RUMBLE_MS 120      /* a motor stops by itself this long after the last word */
#define RUMBLE_AGAIN_MS 50 /* the same strength is said again only this often */

void port_input_host_rumble(float strong, float weak) {
    static uint16_t strong_last, weak_last;
    static uint64_t said_ms;
    uint64_t now_ms = SDL_GetTicks();
    int on = port_controls()->rumble && window != NULL && has_input();
    uint16_t strong_now = on ? (uint16_t)(strong * 65535.0f) : 0, weak_now = on ? (uint16_t)(weak * 65535.0f) : 0;

    if (gamepad == NULL ||
        (strong_now == strong_last && weak_now == weak_last &&
         ((strong_now == 0 && weak_now == 0) || now_ms - said_ms < RUMBLE_AGAIN_MS))) {
        return;
    }
    (void)SDL_RumbleGamepad(gamepad, strong_now, weak_now, RUMBLE_MS); /* (0 when it has no motors) */
    strong_last = strong_now;
    weak_last = weak_now;
    said_ms = now_ms;
}

PortPadState port_input_host_state(void) {
    PortPadState state = {0, 0x80, 0x80, 0x80, 0x80};

    if (window == NULL) {
        return state;
    }
    if (!has_input()) {
        held_over = 0xFFFF;
        return state;
    }
    state = port_controls_read(1, gamepad);
    held_over &= state.buttons;
    state.buttons &= (uint16_t)~held_over;
    return state;
}
