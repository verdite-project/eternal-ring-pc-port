/* The window on SDL3 (port/include/port/window.h): the scanned-out picture drawn 4:3 and letterboxed, and the keyboard
   and the first gamepad as the DualShock 2 (port/include/port/input.h). After Citadel's, without what the renderers,
   the menus and the rebinding of controls will need: those come with them. */
#include <SDL3/SDL.h>
#include <stdlib.h>

#include "port/host.h"
#include "port/input.h"
#include "port/platform.h"
#include "port/window.h"

#define WINDOW_WIDTH 1280
#define WINDOW_HEIGHT 960
#define STICK_DEAD_ZONE 6000   /* of 32767 */
#define TRIGGER_PRESSED 8000   /* of 32767 */

static SDL_Window *window;
static SDL_Renderer *renderer; /* NULL: the native renderer draws in the window */
static SDL_Texture *texture;
static int texture_width, texture_height;
static SDL_Gamepad *gamepad;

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

void port_window_close(void) {
    if (window == NULL) {
        return;
    }
    if (gamepad != NULL) {
        SDL_CloseGamepad(gamepad);
        gamepad = NULL;
    }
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

static void handle_events(void) {
    SDL_Event event;

    while (SDL_PollEvent(&event)) {
        switch (event.type) {
        case SDL_EVENT_QUIT:
            port_log("window closed");
            port_gs_shutdown(); /* (the window with it) */
            exit(0);
        case SDL_EVENT_KEY_DOWN:
            if (event.key.scancode == SDL_SCANCODE_F11 && !event.key.repeat &&
                !SDL_SetWindowFullscreen(window, (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) == 0)) {
                port_log("window: %s", SDL_GetError());
            }
            break;
        case SDL_EVENT_GAMEPAD_ADDED:
            if (gamepad == NULL) {
                gamepad = SDL_OpenGamepad(event.gdevice.which);
                if (gamepad == NULL) {
                    port_log("window: a gamepad that did not open: %s", SDL_GetError());
                }
            }
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            if (gamepad != NULL && SDL_GetGamepadID(gamepad) == event.gdevice.which) {
                SDL_CloseGamepad(gamepad);
                gamepad = NULL;
            }
            break;
        default:
            break;
        }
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
    if (renderer == NULL) {
        return;
    }
    if (frame->width != 0 && frame->height != 0) {
        upload(frame);
    }
    rect = picture_rect();
    if (!SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255) || !SDL_RenderClear(renderer) ||
        (texture != NULL && !SDL_RenderTexture(renderer, texture, NULL, &rect)) || !SDL_RenderPresent(renderer)) {
        port_log("window: %s", SDL_GetError());
    }
}

/* ---- The host's devices ------------------------------------------------------------------------- */
static const struct {
    SDL_Scancode key;
    uint16_t button;
} keys[] = {
    {SDL_SCANCODE_UP, PAD_UP},         {SDL_SCANCODE_DOWN, PAD_DOWN},     {SDL_SCANCODE_LEFT, PAD_LEFT},
    {SDL_SCANCODE_RIGHT, PAD_RIGHT},   {SDL_SCANCODE_X, PAD_CROSS},       {SDL_SCANCODE_C, PAD_CIRCLE},
    {SDL_SCANCODE_Z, PAD_SQUARE},      {SDL_SCANCODE_V, PAD_TRIANGLE},    {SDL_SCANCODE_Q, PAD_L1},
    {SDL_SCANCODE_E, PAD_R1},          {SDL_SCANCODE_1, PAD_L2},          {SDL_SCANCODE_3, PAD_R2},
    {SDL_SCANCODE_RETURN, PAD_START},  {SDL_SCANCODE_BACKSPACE, PAD_SELECT},
};

static const struct {
    SDL_GamepadButton from;
    uint16_t button;
} pad_buttons[] = {
    {SDL_GAMEPAD_BUTTON_DPAD_UP, PAD_UP},
    {SDL_GAMEPAD_BUTTON_DPAD_DOWN, PAD_DOWN},
    {SDL_GAMEPAD_BUTTON_DPAD_LEFT, PAD_LEFT},
    {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, PAD_RIGHT},
    {SDL_GAMEPAD_BUTTON_SOUTH, PAD_CROSS},
    {SDL_GAMEPAD_BUTTON_EAST, PAD_CIRCLE},
    {SDL_GAMEPAD_BUTTON_WEST, PAD_SQUARE},
    {SDL_GAMEPAD_BUTTON_NORTH, PAD_TRIANGLE},
    {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, PAD_L1},
    {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PAD_R1},
    {SDL_GAMEPAD_BUTTON_LEFT_STICK, PAD_L3},
    {SDL_GAMEPAD_BUTTON_RIGHT_STICK, PAD_R3},
    {SDL_GAMEPAD_BUTTON_START, PAD_START},
    {SDL_GAMEPAD_BUTTON_BACK, PAD_SELECT},
};

/* a stick axis as the DualShock 2 gives it: 0 to 255, 0x80 centred */
static uint8_t stick(SDL_GamepadAxis axis) {
    int value = SDL_GetGamepadAxis(gamepad, axis);

    if (value > -STICK_DEAD_ZONE && value < STICK_DEAD_ZONE) {
        return 0x80;
    }
    return (uint8_t)((value + 32768) >> 8);
}

PortPadState port_input_host_state(void) {
    PortPadState state = {0, 0x80, 0x80, 0x80, 0x80};

    if (window == NULL) {
        return state;
    }
    if (SDL_GetKeyboardFocus() == window) {
        const bool *held = SDL_GetKeyboardState(NULL);

        for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
            state.buttons |= held[keys[i].key] ? keys[i].button : 0;
        }
        state.ly = held[SDL_SCANCODE_W] ? 0x00 : held[SDL_SCANCODE_S] ? 0xFF : 0x80;
        state.lx = held[SDL_SCANCODE_A] ? 0x00 : held[SDL_SCANCODE_D] ? 0xFF : 0x80;
    }
    if (gamepad != NULL) {
        for (size_t i = 0; i < sizeof(pad_buttons) / sizeof(pad_buttons[0]); i++) {
            state.buttons |= SDL_GetGamepadButton(gamepad, pad_buttons[i].from) ? pad_buttons[i].button : 0;
        }
        state.buttons |= SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > TRIGGER_PRESSED ? PAD_L2 : 0;
        state.buttons |= SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > TRIGGER_PRESSED ? PAD_R2 : 0;
        if (state.lx == 0x80 && state.ly == 0x80) {
            state.lx = stick(SDL_GAMEPAD_AXIS_LEFTX);
            state.ly = stick(SDL_GAMEPAD_AXIS_LEFTY);
        }
        state.rx = stick(SDL_GAMEPAD_AXIS_RIGHTX);
        state.ry = stick(SDL_GAMEPAD_AXIS_RIGHTY);
    }
    return state;
}
