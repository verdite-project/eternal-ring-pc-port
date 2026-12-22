/* Built without SDL3: no window, and the host's devices give nothing (port/include/port/window.h, input.h). */
#include "port/controls.h"
#include "port/input.h"
#include "port/platform.h"
#include "port/window.h"

int port_window_open(int for_vulkan) {
    (void)for_vulkan;
    return 0;
}

void *port_window_handle(void) {
    return NULL;
}

void port_window_close(void) {
}

int port_window_hidden_sizes(const char *text) {
    (void)text;
    return 0;
}

int port_window_is_open(void) {
    return 0;
}

void port_window_pixels(int *width, int *height) {
    *width = *height = 0;
}

void port_window_present(const PortGsFrame *frame) {
    (void)frame;
}

void port_window_events(void) {
}

int port_window_read_mouse(void) {
    return 0;
}

void port_window_place(PortWindowPlace *place) {
    *place = (PortWindowPlace){0, 0, 0, 0};
}

int port_window_fullscreen(void) {
    return 0;
}

void port_window_set_fullscreen(int on) {
    (void)on;
}

void port_window_size(int *width, int *height) {
    *width = *height = 0;
}

void port_window_resize(int width, int height) {
    (void)width;
    (void)height;
}

void port_window_quit(void) {
}

float port_window_picture_shape = 4.0f / 3.0f;

int port_window_unseen(void) {
    return 1;
}

void port_window_describe(char *out, size_t size) {
    if (size > 0) {
        out[0] = 0;
    }
}

int port_window_open_link(const char *link) {
    (void)link;
    return 0;
}

void port_window_say_fatal(const char *text) {
    (void)text; /* (it is in the log) */
}

void port_window_say(const char *text) {
    port_log("%s", text);
}

double port_window_refresh_rate(void) {
    return 60.0;
}

PortPadState port_input_host_state(void) {
    PortPadState none = {0, 0x80, 0x80, 0x80, 0x80};

    return none;
}

int port_window_test_input(const char *binding, int down) {
    (void)binding;
    (void)down;
    return 0;
}

int port_input_host_play(float *amounts) {
    port_controls_read_play(0, NULL, amounts);
    return 1;
}

void port_input_hold_over(void) {
}

void port_input_host_rumble(float strong, float weak) {
    (void)strong;
    (void)weak;
}

void port_window_set_menu(const PortWindowMenu *menu) {
    (void)menu;
}
