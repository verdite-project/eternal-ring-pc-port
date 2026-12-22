/* What the game knows of its sounds, as text for a recording of them (ER_AUDIO_RECORD, port/audio/sound_record.h): the
   notes themselves are in the recording already, but not whose they are, where, or what the player's volumes were. */
#include <stdio.h>
#include <string.h>

#include "common.h"
#include "game_work.h"
#include "game/core.h"
#include "game/player.h"
#include "game/sound.h"
#include "port/dev_options.h"

/* Each frame, before its list of effects goes to the driver. An effect is told of in its first frame, and one that
   moves with its owner each half second. The game keeps the range of the latter only (-1: not known). */
void port_dev_describe_sounds(void (*line)(const char *text)) {
    static s32 stage = -2;
    static BgmDriverState music;
    static u8 volumes[2];
    static s16 told[63];
    char text[256];

    if (stage != current_stage_id) {
        stage = current_stage_id;
        snprintf(text, sizeof(text), "stage %d", (int)stage);
        line(text);
    }
    if (memcmp(volumes, game_work_state.volume, sizeof(volumes)) != 0) {
        memcpy(volumes, game_work_state.volume, sizeof(volumes));
        snprintf(text, sizeof(text), "volumes music %d effects %d", volumes[0], volumes[1]);
        line(text);
    }
    if (music.current_slot != bgm_driver_state->current_slot || music.mode != bgm_driver_state->mode ||
        (music.fade_step != 0) != (bgm_driver_state->fade_step != 0)) {
        music = *bgm_driver_state;
        snprintf(text, sizeof(text), "music slot %d mode %d fade %d hour %d", (int)music.current_slot, (int)music.mode,
                 (int)music.fade_step, (int)game_clock_state.hour);
        line(text);
    }
    for (int i = 0; i < 63; i++) {
        const SeVoiceSlot *s = &se_voice_slots[i];
        const f32 *at = s->pos;

        if (s->active == 0) {
            if (told[i] != 0) {
                snprintf(text, sizeof(text), "effect %d over", i);
                line(text);
            }
            told[i] = 0;
            continue;
        }
        if (s->timer > 1 && told[i] == s->state + 1 && (s->state != 2 || s->timer % 30 != 0)) {
            continue;
        }
        told[i] = (s16)(s->state + 1);
        if (at == NULL) {
            snprintf(text, sizeof(text), "effect %d state %d loop %d bank %d program %d key %d asked %d volume %d", i, s->state,
                     s->flags, s->pitch, s->channel, s->program, s->sound_id, s->volume);
        } else {
            snprintf(text, sizeof(text),
                     "effect %d state %d loop %d bank %d program %d key %d asked %d volume %d pan %d bend %d at %.0f %.0f %.0f "
                     "range %.0f from %.0f %.0f %.0f yaw %.3f",
                     i, s->state, s->flags, s->pitch, s->channel, s->program, s->sound_id, s->volume, s->pan, s->bend, at[0],
                     at[1], at[2], s->state == 2 ? s->range : -1.0f, game_camera.pos[0], game_camera.pos[1], game_camera.pos[2], game_camera.rot[1]);
        }
        line(text);
    }
}
