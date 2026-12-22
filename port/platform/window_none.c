/* Built without SDL3: no window, and the host's devices give nothing (port/include/port/window.h, input.h). */
#include "port/input.h"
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

int port_window_is_open(void) {
    return 0;
}

void port_window_present(const PortGsFrame *frame) {
    (void)frame;
}

int port_window_fullscreen(void) {
    return 0;
}

void port_window_set_fullscreen(int on) {
    (void)on;
}

double port_window_refresh_rate(void) {
    return 60.0;
}

PortPadState port_input_host_state(void) {
    PortPadState none = {0, 0x80, 0x80, 0x80, 0x80};

    return none;
}

void port_window_set_menu(const PortWindowMenu *menu) {
    (void)menu;
}
