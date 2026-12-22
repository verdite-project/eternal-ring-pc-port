/* The game's menu sounds, for the port's menu (port/include/port/menu_sounds.h) */
#include "common.h"
#include "game_work.h"
#include "game/item.h"
#include "game/sound.h"
#include "port/menu_sounds.h"
#include "port/sound_iop.h"

#define NOTE 0x3C /* what item_act_g_play_cancel_sfx asks for */
#define VOLUME 0x80

int port_game_menu_sound(PortMenuSound which, int held) {
    s32 list[0x100];
    int number, voice, size;

    if (bgm_driver_state_alt == NULL || se_voice_scratch_ptr == NULL) {
        return 1; /* (nothing of the sound is loaded yet) */
    }
    if (!held) {
        item_act_g_play_cancel_sfx(which);
        return 1;
    }
    /* as Sound_StartSeVoice finds it */
    number = stage_control != NULL ? stage_control->se_map[which] : which - 1;
    if (number < 0) {
        return 1;
    }
    voice = number / 10000 == 0 ? bgm_driver_state_alt->se_voice : bgm_driver_state_alt->stage_se_voice;
    size = SoundDriver_WriteNote(list, voice, (char)(number % 10000), NOTE, (char)Sound_ScaleSeVolume(VOLUME));
    return size == 0 || port_sound_cue(which, list, size);
}
