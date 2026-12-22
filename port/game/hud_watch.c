/* What the HUD shows when the game draws it, for its fade (port/include/port/hud.h). Nothing is kept here: this file's data
   would be the game's, in save states. */
#include "common.h"
#include "game/core.h"
#include "game/ring.h"
#include "game/ui.h"
#include "port/hud.h"
#include "port/native.h"
#include "port/platform.h"
#include "port/settings.h"

float HudWatch_Fade(void) {
    const s32 charge = game_work_state.ring_charge;
    const PortHudSeen seen = {
        .hp = game_work_state.cur_hp,
        .mp = game_work_state.cur_mp,
        .ring = game_work_state.ring_slot,
        .busy = player_render_work.swings_left != 0 || (charge != 0 && charge != 100) ||
                (ring_select_bar.timer != 0 && game_work_state.ring_window_always != 1),
    };

    return port_hud_fade(PORT_NATIVE_ONLY ? port_setting(SETTING_HUD_FADE) : PORT_HUD_FADE_OFF, port_vblank_count(), &seen);
}
