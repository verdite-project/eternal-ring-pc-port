/* port/platform/game_speed.c: when the chosen speed holds */
#include <stdio.h>

#include "port/game_speed.h"
#include "port/platform.h"
#include "port/settings.h"

static int failures, percent = 100;
static uint64_t vblank = 1000;
PortOptions port_options;

int port_setting(PortSetting setting) {
    return setting == SETTING_GAME_SPEED ? percent : 0;
}

uint64_t port_vblank_count(void) {
    return vblank;
}

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #cond);                                                 \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

int main(void) {
    port_game_speed_play(1);
    CHECK(port_game_speed() == 1.0); /* (the standard) */
    percent = 150;
    CHECK(port_game_speed() == 1.5);
    vblank += PORT_GAME_SPEED_LASTS; /* a frame that takes long */
    CHECK(port_game_speed() == 1.5);
    vblank++; /* no frames of play any more: a load, a movie */
    CHECK(port_game_speed() == 1.0);
    port_game_speed_play(1);
    CHECK(port_game_speed() == 1.5);
    port_game_speed_play(0); /* a message, a menu: at once */
    CHECK(port_game_speed() == 1.0);
    port_game_speed_play(1);
    vblank -= 500; /* a loaded state */
    CHECK(port_game_speed() == 1.0);
    port_game_speed_play(1);
    CHECK(port_game_speed() == 1.5);
    port_options.fast = 1;
    CHECK(port_game_speed() == 1.0);
    printf(failures == 0 ? "game_speed: all passed\n" : "game_speed: %d failed\n", failures);
    return failures != 0;
}
