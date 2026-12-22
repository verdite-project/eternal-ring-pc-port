/* Built without SDL3: no player menu (port/include/port/ui.h) */
#include <stddef.h>

#include "port/disc_page.h"
#include "port/platform.h"
#include "port/stopped_page.h"
#include "port/ui.h"

void port_ui_init(int hint) {
    (void)hint;
}

void port_ui_shutdown(void) {
}

int port_ui_event(const void *sdl_event) {
    (void)sdl_event;
    return 0;
}

void port_ui_toggle(void) {
}

int port_ui_is_open(void) {
    return 0;
}

int port_ui_holds_game(void) {
    return 0;
}

void port_ui_hold_at(const char *page) {
    (void)page;
}

int port_ui_input(const char *name) {
    (void)name;
    return 0;
}

int port_ui_input_known(const char *name) {
    (void)name;
    return 0;
}

const void *port_ui_frame(int width, int height) {
    (void)width;
    (void)height;
    return NULL;
}

const void *port_ui_window_frame(void) {
    return NULL;
}

void port_ui_draw_sdl(void *sdl_renderer) {
    (void)sdl_renderer;
}

void port_ui_draw_pixels(uint32_t *pixels, int width, int height) {
    (void)pixels;
    (void)width;
    (void)height;
}

int port_disc_page(const char *why, char *path, size_t size) {
    (void)why;
    (void)path;
    (void)size;
    return -1;
}

PortStopped port_stopped_page(const char *why, const char *folder) {
    (void)folder;
    port_log("Eternal Ring stopped: %s", why);
    return PORT_STOPPED_CLOSED;
}

void port_ui_textures_lost(void) {
}
