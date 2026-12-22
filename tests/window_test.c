/* The window (port/platform/window_sdl.c) on SDL's dummy video driver, which shows nothing: it opens, takes pictures of
   any size, gives the port's menu its events and actions, and closes. The events are put in SDL's queue; no device and
   no key of the machine is used. */
#include <SDL3/SDL.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/controls.h"
#include "port/host.h"
#include "port/input.h"
#include "port/platform.h"
#include "port/window.h"

/* the program's, which the window calls */
void port_log(const char *format, ...) {
    va_list args;

    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
}

void port_fatal(const char *file, int line, const char *format, ...) {
    (void)format;
    fprintf(stderr, "%s:%d: a fatal error\n", file, line);
    exit(1);
}

void port_gs_shutdown(void) {
}

static int failures;

#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                \
        }                                                              \
    } while (0)

static int open_now, take_events, events, draws, last_action = -1;

static int is_open(void) {
    return open_now;
}

static int event_for_menu(const void *sdl_event) {
    const SDL_Event *event = sdl_event;

    if (event->type != SDL_EVENT_KEY_DOWN) {
        return 0;
    }
    events++;
    return take_events;
}

static void action_for_menu(int action) {
    last_action = action;
}

static void draw_menu(void *sdl_renderer) {
    int width = 0, height = 0;

    CHECK(SDL_GetCurrentRenderOutputSize(sdl_renderer, &width, &height) && width > 0 && height > 0);
    draws++;
}

static void press(SDL_Scancode code) {
    SDL_Event event;

    SDL_zero(event);
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.scancode = code;
    event.key.down = true;
    CHECK(SDL_PushEvent(&event));
}

int main(void) {
    static const PortWindowMenu menu = {is_open, event_for_menu, action_for_menu, draw_menu};
    static uint32_t pixels[640 * 480];
    PortGsFrame frame;
    PortPadState pad;

    /* (before SDL starts: no other driver is tried) */
    if (!SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE)) {
        fprintf(stderr, "no dummy video driver to ask for\n");
        return 1;
    }
    CHECK(!port_window_is_open());
    if (!port_window_open(0)) {
        return 1;
    }
    CHECK(port_window_is_open() && port_window_handle() != NULL);
    CHECK(strcmp(SDL_GetCurrentVideoDriver(), "dummy") == 0);

    memset(&frame, 0, sizeof(frame));
    port_window_present(&frame); /* nothing scanned out yet */
    frame.rgba = pixels;
    frame.width = 640;
    frame.height = 448;
    port_window_present(&frame);
    frame.height = 224; /* another size: another texture */
    port_window_present(&frame);

    /* without a menu the port's keys do nothing */
    press(SDL_SCANCODE_F1);
    port_window_present(&frame);
    port_window_set_menu(&menu);
    press(SDL_SCANCODE_F1);
    port_window_present(&frame);
    CHECK(events == 1 && last_action == ACTION_PLAYER_MENU);

    /* what the menu takes presses nothing */
    last_action = -1;
    take_events = 1;
    press(SDL_SCANCODE_F2);
    port_window_present(&frame);
    CHECK(events == 2 && last_action == -1);

    /* a slot that waits for a key has it before the menu */
    port_controls_listen(ACTION_ATTACK, 0);
    press(SDL_SCANCODE_F2);
    port_window_present(&frame);
    CHECK(events == 2 && port_controls()->bindings[ACTION_ATTACK][0] == (BINDING_KEY | SDL_SCANCODE_F2));

    take_events = 0;
    press(SDL_SCANCODE_F11);
    port_window_present(&frame);
    CHECK(last_action == ACTION_FULLSCREEN);
    CHECK(!port_window_fullscreen());
    port_window_set_fullscreen(1);
    CHECK(SDL_SyncWindow(port_window_handle()));
    port_window_present(&frame);
    CHECK(port_window_fullscreen());
    port_window_set_fullscreen(0);
    CHECK(SDL_SyncWindow(port_window_handle()));
    CHECK(port_window_refresh_rate() >= 1.0);

    /* the menu is drawn over each picture, over the last one again when there is no new one */
    draws = 0;
    memset(&frame, 0, sizeof(frame));
    port_window_present(&frame);
    CHECK(draws == 1);

    open_now = 1;
    pad = port_input_host_state();
    CHECK(pad.buttons == 0 && pad.lx == 0x80 && pad.ly == 0x80 && pad.rx == 0x80 && pad.ry == 0x80);

    port_window_set_menu(NULL);
    port_window_close();
    CHECK(!port_window_is_open());
    if (failures == 0) {
        printf("window: ok\n");
    }
    return failures != 0;
}
