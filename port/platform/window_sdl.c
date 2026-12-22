/* The window on SDL3 (port/include/port/window.h): the scanned-out picture drawn 4:3 and letterboxed, and the keyboard
   and the first gamepad as the DualShock 2, through the player's table (port/include/port/controls.h). After Citadel's. */
#include <SDL3/SDL.h>
#include <stdlib.h>

#include "port/controls.h"
#include "port/host.h"
#include "port/input.h"
#include "port/platform.h"
#include "port/play_input.h"
#include "port/window.h"

#define WINDOW_WIDTH 1280
#define WINDOW_HEIGHT 960

static SDL_Window *window;
static SDL_Renderer *renderer; /* NULL: the native renderer draws in the window */
static SDL_Texture *texture;
static int texture_width, texture_height;
static SDL_Gamepad *gamepad;
static const PortWindowMenu *menu;
static int mouse_held; /* mouse look: the cursor is hidden and its motion turns the view */

void port_window_set_menu(const PortWindowMenu *its) {
    menu = its;
}

static int menu_open(void) {
    return menu != NULL && menu->is_open();
}

int port_window_open(int for_vulkan) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        port_log("window: SDL did not start: %s", SDL_GetError());
        return 0;
    }
    window = SDL_CreateWindow("Eternal Ring", WINDOW_WIDTH, WINDOW_HEIGHT,
                              SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                                  (for_vulkan ? SDL_WINDOW_VULKAN : 0));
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
    return 1;
}

void *port_window_handle(void) {
    return window;
}

int port_window_is_open(void) {
    return window != NULL;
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
    close_gamepad();
    mouse_held = 0;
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
    if (window != NULL && port_window_fullscreen() != (on != 0) && !SDL_SetWindowFullscreen(window, on != 0)) {
        port_log("window: %s", SDL_GetError());
    }
}

double port_window_refresh_rate(void) {
    const SDL_DisplayMode *mode = window != NULL ? SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window)) : NULL;

    return mode != NULL && mode->refresh_rate >= 1.0f ? (double)mode->refresh_rate : 60.0;
}

/* An event goes to the slot that waits for a key, else to the menu, else it may press one of the port's own actions */
static void handle_input(const SDL_Event *event) {
    int action;

    if (port_controls_event(event) || (menu != NULL && menu->event(event))) {
        return;
    }
    action = port_controls_host_action(event);
    if (action >= 0 && menu != NULL) {
        menu->action(action);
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
        case SDL_EVENT_MOUSE_MOTION:
            if (mouse_held) {
                port_play_mouse_motion(event.motion.xrel, event.motion.yrel);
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
        port_play_mouse_released();
    }
}

/* the largest 4:3 rectangle in the window, centred */
static SDL_FRect picture_rect(void) {
    int width = WINDOW_WIDTH, height = WINDOW_HEIGHT;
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

void port_window_present(const PortGsFrame *frame) {
    SDL_FRect rect;

    if (window == NULL) {
        return;
    }
    handle_events();
    hold_mouse();
    if (renderer == NULL) {
        return;
    }
    if (frame->width != 0 && frame->height != 0) {
        upload(frame);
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

/* ---- The host's devices ------------------------------------------------------------------------- */
static uint16_t held_over; /* what was held when a menu took over or closed: not the pad's until let go */

void port_input_hold_over(void) {
    held_over = 0xFFFF;
}

int port_input_host_play(float *amounts) {
    if (menu_open()) {
        return 0;
    }
    port_controls_read_play(window != NULL && SDL_GetKeyboardFocus() == window, gamepad, amounts);
    return 1;
}

#define RUMBLE_MS 120      /* a motor stops by itself this long after the last word */
#define RUMBLE_AGAIN_MS 50 /* the same strength is said again only this often */

void port_input_host_rumble(float strong, float weak) {
    static uint16_t strong_last, weak_last;
    static uint64_t said_ms;
    uint64_t now_ms = SDL_GetTicks();
    int on = port_controls()->rumble && !menu_open() && window != NULL && SDL_GetKeyboardFocus() == window;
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
    if (menu_open()) {
        held_over = 0xFFFF;
        return state;
    }
    state = port_controls_read(SDL_GetKeyboardFocus() == window, gamepad);
    held_over &= state.buttons;
    state.buttons &= (uint16_t)~held_over;
    return state;
}
