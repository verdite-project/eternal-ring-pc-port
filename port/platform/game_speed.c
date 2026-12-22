/* Game Speed (port/include/port/game_speed.h) */
#include "port/game_speed.h"

#include "port/platform.h"
#include "port/settings.h"

static uint64_t played_at; /* the vblank of the last frame with the player in control; 0: not since */

void port_game_speed_play(int in_control) {
    played_at = in_control ? port_vblank_count() : 0;
}

double port_game_speed(void) {
    const int percent = port_setting(SETTING_GAME_SPEED);

    if (percent == 100 || port_options.fast || played_at == 0 ||
        port_vblank_count() - played_at > PORT_GAME_SPEED_LASTS) { /* (a loaded state may have set the time back: too old) */
        return 1.0;
    }
    return percent / 100.0;
}
