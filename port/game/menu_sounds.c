/* The game's menu sounds, for the port's menu (port/include/port/menu_sounds.h) */
#include <string.h>

#include "common.h"
#include "game_work.h"
#include "game/item.h"
#include "game/sound.h"
#include "port/menu_sounds.h"
#include "port/sound_iop.h"

#define NOTE 0x3C      /* what item_act_g_play_cancel_sfx asks for */
#define VOLUME 0x80
#define SLOT 0x7D      /* the last of the note slots; the effects use the first 63 */

/* The list of effects with this one alone, as the game writes it. Its size, or 0 when the effect cannot be played now. */
static int one_effect(PortMenuSound which, s32 list[0x100]) {
    int number = stage_control != NULL ? stage_control->se_map[which] : which - 1;
    int voice, size;
    s32 *games;
    s8 key[4];

    if (sound_state == NULL || sound_state->active == 0 || bgm_driver_state_alt == NULL || number < 0) {
        return 0;
    }
    voice = number / 10000 == 0 ? bgm_driver_state_alt->se_voice : bgm_driver_state_alt->stage_se_voice;
    games = sound_state->dma_dest;
    memcpy(key, sound_state->note_keys[SLOT], sizeof(key));
    list[0] = 0;
    sound_state->dma_dest = list;
    size = SoundDriver_NoteOn(SLOT, voice, 0, (char)(number % 10000), NOTE, (char)Sound_ScaleSeVolume(VOLUME), 0, 0x3F);
    sound_state->dma_dest = games;
    memcpy(sound_state->note_keys[SLOT], key, sizeof(key));
    return size < 0 ? 0 : list[0] + 4;
}

int port_game_menu_sound(PortMenuSound which, int held) {
    s32 list[0x100];
    int size;

    if (!held) {
        if (sound_state != NULL && sound_state->active != 0 && bgm_driver_state_alt != NULL && se_voice_scratch_ptr != NULL) {
            item_act_g_play_cancel_sfx(which);
        }
        return 1;
    }
    size = one_effect(which, list);
    return size == 0 || port_sound_cue(which, list, size);
}
