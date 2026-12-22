/* STAND-IN: the program without the game's code (cmake -DER_BUILD_GAME=OFF), for the parts of the port that can be built
   and run without it. */
#include "port/console.h"
#include "port/dev_options.h"
#include "port/platform.h"

int er_game_main(void) {
    port_log("built without the game's code (ER_BUILD_GAME=OFF): only the platform runs");
    for (;;) {
        port_vsync();
    }
}

void port_dev_describe_sounds(void (*line)(const char *text)) {
    (void)line;
}

void port_console_vblank(long long vblank) {
    (void)vblank;
}

void port_console_frame(void) {
}

int port_dev_list_stages(void) {
    return 1;
}
