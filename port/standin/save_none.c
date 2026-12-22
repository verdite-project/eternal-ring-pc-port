/* STAND-IN: the checks of a save that need the game's code and tables (port/game/save_data.c), for a program without it: the
   tests. In the archive, so the game's own come first. */
#include "port/save_data.h"

int port_save_whole(const void *image, const void *icon_sys) {
    (void)icon_sys;
    return ((const unsigned char *)image)[PORT_SAVE_BYTES - 1] == 1;
}

const char *port_save_place(int area) {
    (void)area;
    return "a place";
}
