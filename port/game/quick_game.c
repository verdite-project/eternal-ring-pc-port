/* Quick saves, what is done to the game (port/include/port/quick_game.h): by the game's own save and load
   (SaveData_PackBuffer and SaveData_UnpackBuffer), so a quick save holds what a memory card's save holds, and a load
   starts the stage again from it. After Holyland's and Citadel's. */
#include <string.h>

#include "common.h"
#include "actor.h"
#include "game_work.h"
#include "game/core.h"
#include "game/gfx.h"
#include "game/map.h"
#include "game/math.h"
#include "game/save.h"
#include "game/script.h"
#include "game/ui.h"
#include "port/cheats.h"
#include "port/game_speed.h"
#include "port/platform.h"
#include "port/quick_game.h"
#include "port/quicksave.h"

#define IMAGE_SIZE sizeof(SavePackBuffer)
_Static_assert(sizeof(SavePackBuffer) == 0xE800, "the save image is what the game writes to the memory card");

#define WORLD_FLAG(stage, n) stage_world_flags[(stage) * 64 + (n)]

static s32 loading; /* a save was put in the game's state, and its stage has not begun yet */
static s32 loaded_layer; /* and the layer of the stage the player was in */

static PortQuickInfo describe(void) {
    PortQuickInfo info = {0};

    info.stage = current_stage_id;
    memcpy(info.position, game_camera.pos, sizeof(info.position));
    memcpy(info.rotation, game_camera.rot, sizeof(info.rotation));
    info.level = game_work_state.level;
    info.hp = game_work_state.cur_hp;
    info.hp_max = game_work_state.max_hp;
    info.mp = game_work_state.cur_mp;
    info.mp_max = game_work_state.max_mp;
    info.clock = game_clock_state.frames;
    memcpy(info.place, stage_names[current_stage_id], sizeof(info.place) - 1);
    return info;
}

/* The image is made in a buffer the game also uses for textures, and making it writes the models' places into the
   stage's records, which else happens only as the stage is left. All of it is put back, so that the game goes on as if
   nothing was saved. */
static void save(void) {
    static u8 image[IMAGE_SIZE], buffer[IMAGE_SIZE];
    static u8 props[sizeof(((SavePackBuffer *)0)->map_state_a)], actors[sizeof(((SavePackBuffer *)0)->map_state_b)];
    __typeof__(save_camera_anchor) anchor = save_camera_anchor;
    PortQuickInfo info = describe();

    memcpy(buffer, stage_asset_buf_a, sizeof(buffer));
    memcpy(props, stage_prop_placements, sizeof(props));
    memcpy(actors, stage_actor_placements, sizeof(actors));
    SaveData_PackBuffer();
    memcpy(image, stage_asset_buf_a, sizeof(image));
    memcpy(stage_asset_buf_a, buffer, sizeof(buffer));
    memcpy(stage_prop_placements, props, sizeof(props));
    memcpy(stage_actor_placements, actors, sizeof(actors));
    save_camera_anchor = anchor;
    port_quick_write(image, sizeof(image), &info);
}

/* The file's save in the game's state, as after the game's own load: 1 when it is */
static s32 load(void) {
    if (!port_quick_read(stage_asset_buf_a, IMAGE_SIZE)) {
        return 0;
    }
    if (SaveData_UnpackBuffer() != 0) {
        PORT_FATAL("a quick save whose image is not the game's"); /* (its hash was right: this program wrote it) */
    }
    loading = 1;
    loaded_layer = game_work_state.active_stage_layer;
    return 1;
}

static void put_player(float x, float feet, float z) {
    game_camera.pos[0] = x;
    game_camera.pos[1] = feet - 150.0f;
    game_camera.pos[2] = z;
    player_render_work.eye_height_offset = feet;
}

/* Places where a load would shut the player in, as no save point of the game stands there. */
static void leave_dead_end(void) {
    const f32 *pos = game_camera.pos;

    if (current_stage_id == 13 && WORLD_FLAG(13, 4) == 1) {
        /* a save made in the fight, before those were refused: its doors stay shut, and the boss sleeps. Now the door wakes
           it as at first. (In the other stages the fight begins again by itself, or the way out is open.) */
        WORLD_FLAG(13, 4) = 0;
    } else if (current_stage_id == 18 && WORLD_FLAG(18, 22) == 0 && pos[1] < -5000.0f) {
        put_player(-1100.0f, -4250.0f, 1300.0f); /* as well: from the roof to the foot of its lift, which leads to the boss */
    } else if (current_stage_id == 12 && loaded_layer == 1 && WORLD_FLAG(12, 21) == 0) {
        /* the hall before the drake: the script that answers the scene at its altar begins as the player comes in, so
           without it that scene stopped the game for good */
        put_player(-3200.0f, 0.0f, 11700.0f);
    } else if (current_stage_id == 15 && pos[1] < -2000.0f) {
        /* the two upper floors: a script moves their lifts, and it begins with waiting for the player below */
        put_player(pos[0] < 600.0f ? -700.0f : 1900.0f, -600.0f, 0.0f);
    }
}

/* A stage can have two layers with their own models, enemies and textures: the houses of the town, the hall of stage 11's
   boss. A stage starts in the first, and its doors change it. No save point of the game stands in the second, so its load
   does not think of it: the player stood among the wrong things, before enemies that neither moved nor could be hurt. */
void port_quick_stage_loaded(void) {
    if (!loading) {
        return;
    }
    if (loaded_layer == 1) {
        Stage_SelectTextureTable(2); /* as the doors' scripts do; it counts from 1 */
    }
    leave_dead_end();
}

/* The scripts that every stage has: what it starts with, and what an item's use runs */
#define SCRIPT_STAGE_START 0x7FFF
#define SCRIPT_ITEM_USED 0x7FFE

/* 1 while a script runs that would be missed after a load: one for an actor or a thing the player turned to, or an
   item's. A stage's own scripts run all the time, and it starts them again. A door just gone through is not missed. */
static s32 event_runs(void) {
    s32 i;

    for (i = 0; i < 24; i++) {
        const ScriptVm *vm = &script_vm_contexts[i];

        if (vm->script_id == SCRIPT_ITEM_USED ||
            (vm->script_id != 0 && vm->target != NULL && !port_script_is_door(vm))) {
            return 1;
        }
    }
    return 0;
}

/* 1 in a stage's first moments: its picture is not up yet, and its scripts have not started */
static s32 stage_begins(void) {
    s32 i;

    for (i = 0; i < 24; i++) {
        if (script_vm_contexts[i].script_id == SCRIPT_STAGE_START) {
            return 1;
        }
    }
    return D_0035B844 != 0;
}

static void try_save(void) {
    const GameWork *work = &game_work_state;
    const PlayerRenderWork *player = &player_render_work;

    if (player->death_frames != 0 || work->cur_hp <= 0) {
        port_quick_refuse("you are dying");
    } else if (work->menu_request != 0 || work->ring_menu_open_timer != 0) {
        port_quick_refuse("a menu is open");
    } else if (work->cam_anchor_flag_b == 2) {
        port_quick_refuse("you are picking something up");
    } else if (work->cam_anchor_flag_b != 0 || stage_begins()) {
        port_quick_wait("the stage is changing");
    } else if (message_window.state != 0) {
        port_quick_refuse("a message is on the screen");
    } else if (work->clock_pause_b != 0 || player->cam_path.active != 0 || player->cam_path.look_active != 0 ||
               event_runs()) {
        port_quick_refuse("an event is under way");
    } else if (port_script_fight()) {
        port_quick_refuse("this fight must end first");
    } else if (work->fade_mode != 0) {
        port_quick_wait("the picture is fading");
    } else if (player->falling != 0) {
        port_quick_wait("you are falling");
    } else if (player->swings_left != 0) {
        port_quick_wait("you are attacking");
    } else if (player->input_lock_frames != 0) {
        port_quick_wait("you cannot move");
    } else {
        save();
    }
}

static void try_load(void) {
    if (game_work_state.menu_request != 0) {
        port_quick_refuse("a menu is open");
    } else if (game_work_state.cam_anchor_flag_b != 0 && game_work_state.cam_anchor_flag_b != 2) {
        port_quick_wait("the stage is changing");
    } else if (load()) {
        /* as the main loop does once the game's own menu has loaded a save */
        CALL_UNPROTOTYPED(s32, Sprite_DrawFullscreenOverlayBoth, (s32, s32, s32, s32))(0, 0, 0, 0x80);
        game_work_state.cam_anchor_flag_b = 4;
    }
}

/* Whether play goes on by the player's hand: no menu, message, scene, load or death */
static int in_control(void) {
    const GameWork *work = &game_work_state;
    const PlayerRenderWork *player = &player_render_work;

    return player->death_frames == 0 && work->cur_hp > 0 && work->menu_request == 0 && work->ring_menu_open_timer == 0 &&
           work->cam_anchor_flag_b == 0 && message_window.state == 0 && work->clock_pause_b == 0 &&
           player->cam_path.active == 0 && player->cam_path.look_active == 0 && work->fade_mode == 0 &&
           (player->input_lock_frames == 0 || !event_runs()) && !stage_begins();
}

void port_quick_here(PortQuickInfo *info) {
    *info = describe();
}

void port_quick_play_frame(void) {
    if (loading) {
        PortQuickInfo info = describe();

        loading = 0;
        port_quick_placed(&info);
    }
    port_game_speed_play(in_control());
    port_cheats_frame(in_control());
    switch (port_quick_wanted()) {
    case PORT_QUICK_SAVE:
        try_save();
        break;
    case PORT_QUICK_LOAD:
        try_load();
        break;
    case PORT_QUICK_NONE:
        break;
    }
}

int port_quick_title_frame(void) {
    if (port_quick_wanted() == PORT_QUICK_SAVE) {
        port_quick_refuse(PORT_QUICK_ONLY_IN_PLAY);
    }
    return port_quick_wanted() == PORT_QUICK_LOAD;
}

int port_quick_load_from_title(void) {
    return load();
}

void port_quick_menu_frame(void) {
    if (port_quick_wanted() != PORT_QUICK_NONE) {
        port_quick_refuse("a menu is open");
    }
}
