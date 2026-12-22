/* The game held while the menu is open (port/include/port/hold.h) */
#include "port/hold.h"

#include "port/host_keys.h"
#include "port/native.h"
#include "port/pacing.h"
#include "port/pictures.h"
#include "port/platform.h"
#include "port/settings.h"
#include "port/sound_iop.h"
#include "port/ui.h"
#include "port/window.h"

static long long held_pictures;

long long port_held_pictures(void) {
    return held_pictures;
}

int port_hold_while_open(void) {
    if (!port_ui_holds_game()) {
        return 0;
    }
    port_sound_hold(1);
    while (port_ui_holds_game()) {
        double start = port_wall_seconds();

        held_pictures++;
        port_settings_apply();
        port_host_keys_vblank();
        if (port_window_is_open()) {
            double left;

            port_gs_show_again(); /* (the window's events too) */
            left = 1.0 / port_window_refresh_rate() - (port_wall_seconds() - start);
            if (left > 0.0) {
                port_sleep(left);
            }
        } else if (!port_host_keys_left()) {
            port_log("menu: nobody is there to close it: closed, and the game goes on");
            port_ui_toggle();
        } else if (port_pictures_running()) { /* (--pictures: as long as a hold in a window, and like it) */
            port_native_present();
            port_sleep(1.0 / PORT_STEPS_PER_SECOND);
        }
    }
    port_sound_hold(0);
    return 1;
}
