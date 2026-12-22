/* What the developers' options do to the game (port/include/port/dev_game.h), by the game's own functions and state. */
#include <stdio.h>
#include <string.h>

#include "common.h"
#include "actor.h"
#include "game_work.h"
#include "game/collision.h"
#include "game/core.h"
#include "game/entity.h"
#include "game/gfx.h"
#include "game/input.h"
#include "game/item.h"
#include "game/libdev.h"
#include "game/math.h"
#include "game/player.h"
#include "game/ring.h"
#include "game/script.h"
#include "game/ui.h"
#include "port/cheats.h"
#include "port/dev_game.h"
#include "port/console.h"
#include "port/dev_options.h"
#include "port/game_data.h"
#include "port/platform.h"
#include "stage_list.h"
#include "survey.h"

/* An action that the game cannot do now (an event runs, a menu is open) waits this many vblanks, then is done anyhow. */
#define WAIT_VBLANKS 900

int port_input_script_add(const char *spec); /* port/include/port/input.h, whose PAD_* are the game's names as well */

#define WORLD_FLAGS (0x00201690 - 0x001FFD90) /* the PS2's addresses: stage_field_state_b is behind them */

static long long play_began = -1;
static int skip_movies_after; /* what --skip-movies said, while the prologue is left out */

int port_dev_skip_title(void) {
    static int skipped;

    if (dev_options.start.stage < 0 || skipped) {
        return 0;
    }
    skipped = 1;
    /* (the new game's prologue is a movie of nearly two minutes; later movies play) */
    skip_movies_after = port_options.skip_movies;
    port_options.skip_movies = 1;
    return 1;
}

/* the place in the stage: the one given, or one of its entrances */
static void set_anchor(const DevStage *where) {
    const DevStageInfo *list = dev_stage_list();
    const DevStageInfo *stage;
    const f32 *place = where->place, *turn = where->turn;
    s32 mode = 1;
    f32 eyes = 0.0f;

    if (list == NULL || where->stage >= DEV_STAGES || !list[where->stage].there) {
        PORT_FATAL("the disc has no stage %d (--list-stages)", where->stage);
    }
    stage = &list[where->stage];
    if (!where->has_place) {
        if (where->entrance < stage->entrance_count) {
            place = stage->entrances[where->entrance].place;
            turn = stage->entrances[where->entrance].turn;
            mode = stage->entrances[where->entrance].mode;
        } else if (where->entrance > 0) {
            PORT_FATAL("stage %d has %d entrances", where->stage, stage->entrance_count);
        } else {
            port_log("stage %d: no script leads there; its middle", where->stage);
            eyes = 150.0f; /* (that is a place on the floor) */
        }
    }
    save_camera_anchor.active_flag = where->stage;
    save_camera_anchor.mode_flag = (u8)mode;
    Vector_Copy(save_camera_anchor.vec0, identity_matrix[3]);
    Vector_Copy(save_camera_anchor.vec1, identity_matrix[3]);
    memcpy(save_camera_anchor.vec0, place, 3 * sizeof(f32));
    memcpy(save_camera_anchor.vec1, turn, 2 * sizeof(f32));
    save_camera_anchor.vec0[1] -= eyes;
}

static void give(s32 id, s32 count) {
    Inventory_AddItem(id, count);
}

/* one of each thing that has a name, but plenty of what is used up */
static void give_all(void) {
    s32 i;

    for (i = 1; i < 128; i++) {
        if (item_info_table[i].name[0] != 0) {
            give(i, 20);
        }
    }
    for (i = 1; i < 16; i++) {
        if (ring_info_table[i].name[0] != 0) {
            give(200 + i, 1);
        }
    }
    for (i = 1; i < 128; i++) {
        if (spell_entry_table[i].name[0] != 0) {
            give(300 + i, 1);
        }
    }
    for (i = 1; i < 64; i++) {
        if (magic_info_table[i].name[0] != 0) {
            give(500 + i, 20);
        }
    }
}

void port_dev_new_game(void) {
    static int given;

    if (!dev_options.active) {
        return;
    }
    if (dev_options.start.stage >= 0) {
        set_anchor(&dev_options.start);
    }
    if (dev_options.give_all && !given) {
        give_all();
        given = 1;
    }
}

static void place_player(const f32 *place, f32 pitch, f32 yaw) {
    memcpy(game_camera.pos, place, 3 * sizeof(f32));
    game_camera.rot[0] = pitch;
    game_camera.rot[1] = yaw;
    player_render_work.eye_height_offset = place[1] + player_render_work.height;
    player_render_work.floor_height = player_render_work.eye_height_offset;
    player_render_work.falling = 0;
    player_render_work.climbing = 0;
    func_00121720(); /* the floor there, and with it the area whose models are drawn, as when a stage begins */
}

static ModelInstance *model_of(DevKind kind, s32 index) {
    const u16 counts[] = {stage_control->prop_count, stage_control->active_slots, stage_control->item_count,
                          stage_control->slot_count};
    ModelInstance *const slots[] = {stage_prop_model_slots, stage_actor_model_slots, stage_item_model_slots,
                                    stage_model_slots};

    return index >= 0 && index < counts[kind] ? &slots[kind][index] : NULL;
}

/* before the model, on the side the camera is on, at its height, looking at it */
static void stand_near(ModelInstance *model) {
    f32 away[4], place[4];
    f32 distance = 220.0f + model->radius;

    Vector_Subtract(away, game_camera.pos, model->pos);
    away[1] = 0.0f;
    if (away[0] * away[0] + away[2] * away[2] < 1.0f) {
        away[2] = 1.0f;
    }
    away[3] = 0.0f;
    sceVu0Normalize(away, away);
    Vector_Scale(away, away, distance);
    Vector_Add(place, model->pos, away);
    place[1] = model->pos[1] - player_render_work.height;
    place_player(place, 0.0f, Vec_AngleXZ(place, model->pos));
}

/* puts the ring in a slot, as the ring screen does; 0 for a ring that casts nothing */
static int wear_ring(s32 slot, s32 ring_id) {
    RingDef *ring;

    if (ring_id <= 0 || ring_id >= 128 || spell_entry_table[ring_id].spell_idx == 0xFF) {
        port_log("dev: ring %d casts nothing", ring_id);
        return 0;
    }
    ring = &spell_entry_table[ring_id];
    if (game_work_state.equipped_rings[slot] != ring_id) {
        game_work_state.equipped_rings[slot] = (u8)ring_id;
        if (ring->load_flag > 0) {
            CdArchive_WaitAll();
            CdArchive_ReadEntry(ring->spell_idx + 0x5DC, stage_asset_buf_a, 1, 1);
            Texture_CaptureTableToSlot(stage_asset_buf_a, slot);
        }
    }
    return 1;
}

/* and has the magic and the charge to cast it */
static void ready_ring(void) {
    game_work_state.ring_charge = 100;
    game_work_state.ring_charge_count = game_work_state.ring_charge_frames = 10;
    game_work_state.cur_mp = game_work_state.max_mp = 999;
}

int dev_wear_ring(int slot, int ring_id) {
    return wear_ring(slot, ring_id);
}

/* and presses the button that casts */
static void cast_ring(s32 ring_id) {
    if (!wear_ring(0, ring_id)) {
        return;
    }
    ready_ring();
    game_work_state.ring_slot = 0;
    pad_buttons_held |= PAD_SQUARE;
    pad_buttons_pressed |= PAD_SQUARE;
}

static void touch(DevKind kind, s32 index) {
    ModelInstance *model = model_of(kind, index);

    if (model == NULL) {
        return;
    }
    player_render_work.interaction_target = model;
    if (model->info->interaction_script_id != 0) {
        Script_StartVm(model->info->interaction_script_id, model);
    } else if (kind == DEV_ITEM && !(model->flags & 1)) {
        player_render_work.pickup_index = (u8)index;
        player_render_work.pickup_source = 0;
        player_render_work.pickup_frame = 0;
        game_work_state.clock_pause_b = 1;
        game_work_state.cam_anchor_flag_b = 2;
    }
}

static void kill_actor(s32 index) {
    ActorCtrl *ctrl = &active_actor_slots[index];

    if (ctrl->active && ctrl->entity_id != 0) {
        ctrl->hit_damage = 30000;
        ctrl->player_damage = 1;
    }
}

static void report(void) {
    f32 feet = player_render_work.eye_height_offset;
    DevFloor floor = dev_floor_under(game_camera.pos[0], feet, game_camera.pos[2], 0);
    s32 alive = 0;

    for (s32 i = 0; i < stage_control->active_slots; i++) {
        alive += active_actor_slots[i].active && !(active_actor_slots[i].motion.fields.flags & 0x80);
    }
    port_log("dev: stage %d at %.0f,%.0f,%.0f,%.3f,%.3f area %d hp %d mp %d level %d; %d of %d actors alive; paused %d, "
             "scene %d, menu %d; falling %d; script faults %d%d%d%d%d%d%d; %u bad places; ring slot %d, swings %d; "
             "feet %.0f, floor %.0f%s of %s %d, kind %d",
             current_stage_id, game_camera.pos[0], game_camera.pos[1], game_camera.pos[2], game_camera.rot[1],
             game_camera.rot[0], game_work_state.cur_area, game_work_state.cur_hp, game_work_state.cur_mp,
             game_work_state.level, alive, stage_control->active_slots, game_work_state.clock_pause_b,
             game_work_state.cam_anchor_flag_b, game_work_state.menu_request, player_render_work.falling, D_001FF990[0], script_command_overflow[0],
             D_001FF992[0], D_001FF993[0], D_001FF994[0], D_001FF99A[0], D_001FF99B[0], port_data_bad_places(),
             game_work_state.ring_slot + 1, player_render_work.swings_left, feet, floor.height,
             floor.found ? "" : " (none)", floor.prop ? "prop" : "model", floor.model, floor.kind);
    for (s32 i = 0; i < 128; i++) {
        const ModelInstance *model = item_drops[i].model;

        if (item_drops[i].active) {
            port_log("dev: dropped: thing %d at %.0f,%.0f,%.0f", model->info->item_id, model->pos[0], model->pos[1],
                     model->pos[2]);
        }
    }
    Player_FindInteractionTarget(); /* (the frame does it later, and forgot the last frame's) */
    if (player_render_work.interaction_target != NULL) {
        ModelInstance *model = player_render_work.interaction_target;

        for (DevKind kind = DEV_PROP; kind <= DEV_ITEM; kind++) {
            ModelInstance *first = model_of(kind, 0);
            static const char *const names[] = {"prop", "actor", "item"};

            if (first != NULL && model >= first && model_of(kind, (s32)(model - first)) != NULL) {
                port_log("dev: in view and in reach: %s %d", names[kind], (int)(model - first));
            }
        }
    }
}

/* The disc's spells are numbered below 0xB0 in the enemies' own code. */
#define ENEMY_SPELLS 0xB0

/* Actor `index` casts a spell from its middle at the player's, with its first attack: for the spells that only one enemy
   has, and which chance would have to bring. */
static void enemy_cast(s32 index, s32 number) {
    ActorCtrl *ctrl = &active_actor_slots[index];
    f32 from[4], to[4], way[4];

    if (index < 0) {
        for (s32 i = 0; i < ENEMY_SPELLS; i++) {
            const SpellParams *params = &spell_def_table[i];

            port_log("dev: spell %d (%x) is of kind %d, range %.0f, speed %.1f", i, i, params->spell_id, params->range,
                     params->speed);
        }
        for (s32 i = 1; i < 128; i++) {
            if (spell_entry_table[i].spell_idx != 0xFF) {
                port_log("dev: ring %d casts spell %d", 300 + i, spell_entry_table[i].spell_idx);
            }
        }
        return;
    }
    if (index >= stage_control->active_slots || !ctrl->active || ctrl->actor == NULL || number >= ENEMY_SPELLS) {
        port_log("dev: actor %d cannot cast spell %d", index, number);
        return;
    }
    Vector_Copy(from, ctrl->actor->pos);
    from[1] -= 100.0f;
    Vector_Copy(to, game_camera.pos);
    Vector_Subtract(way, to, from);
    port_log("dev: actor %d casts spell %d, of kind %d%s", index, number, spell_def_table[number].spell_id,
             Actor_SpawnSpellInDirection(ctrl, (u16)number, 0, from, way) == NULL ? ": no" : "");
}

static void do_action(const DevAction *action) {
    ModelInstance *model;
    s32 slot;

    switch (action->verb) {
    case DEV_HOME:
    case DEV_STAGE:
        if (action->verb == DEV_HOME && (dev_options.start.stage < 0 || dev_options.start.stage == current_stage_id)) {
            break;
        }
        set_anchor(action->verb == DEV_HOME ? &dev_options.start : &action->stage);
        game_work_state.cam_anchor_flag_a = 1;
        game_work_state.cam_anchor_flag_b = 1;
        break;
    case DEV_CAST:
        cast_ring(action->number);
        break;
    case DEV_WEAR:
        if (wear_ring(action->number - 1, action->count)) {
            ready_ring();
            Ring_UpdateAccessoryFlags(); /* (slots 6 to 10: the rings that are only worn) */
        }
        break;
    case DEV_USE:
        if (action->number <= 0 || action->number >= 128 || item_info_table[action->number].name[0] == 0) {
            port_log("dev: there is no item %d", action->number);
            break;
        }
        give(action->number, 1);
        item_use_request.item_id = (s16)action->number;
        item_use_request.pending = 1;
        break;
    case DEV_GIVE:
        give(action->number, action->count);
        break;
    case DEV_GAIN:
        Player_GainExp(action->number, 1); /* (as a kill does: it is said) */
        break;
    case DEV_WEAPON:
        slot = action->number >= 200 ? action->number - 200 : action->number; /* (as the bag numbers it, or the game) */
        if (slot <= 0 || slot >= (s32)sizeof(ring_icon_flags)) {
            port_log("dev: there is no weapon %d", action->number);
            break;
        }
        CdArchive_WaitAll();
        item_w29_c_load_stage_data(equipped_model_buf, slot);
        item_w29_c_init_stage_model(&equipped_weapon_model, equipped_model_buf, slot);
        Player_UpdateElemPower();
        break;
    case DEV_SCRIPT:
        Script_StartVm(action->number, NULL);
        break;
    case DEV_TOUCH:
        touch(action->kind, action->number);
        break;
    case DEV_GOTO:
        place_player(action->stage.place, action->stage.turn[0], action->stage.turn[1]);
        break;
    case DEV_NEAR:
        model = model_of(action->kind, action->number);
        if (model != NULL) {
            stand_near(model);
        }
        if (model != NULL && action->kind == DEV_ACTOR) {
            ActorCtrl *ctrl = &active_actor_slots[action->number];

            port_log("dev: actor %d is enemy %d (updated by %p) at %.0f,%.0f,%.0f", action->number, ctrl->entity_id,
                     (void *)ctrl->on_update, model->pos[0], model->pos[1], model->pos[2]);
        }
        break;
    case DEV_KILL:
        for (s32 i = 0; i < stage_control->active_slots; i++) {
            if (action->number < 0 || action->number == i) {
                kill_actor(i);
            }
        }
        break;
    case DEV_HURT:
        game_work_state.pending_damage += action->number;
        break;
    case DEV_ENEMY:
        enemy_cast(action->number, action->count);
        break;
    case DEV_REPORT:
        report();
        break;
    case DEV_SURVEY:
        dev_survey();
        break;
    case DEV_FLAG:
        if (action->number >= 0 && action->number < WORLD_FLAGS) {
            port_log("dev: world flag %d (%x) is %d", action->number, action->number, stage_world_flags[action->number]);
            if (action->count >= 0) {
                stage_world_flags[action->number] = (u8)action->count;
            }
        }
        break;
    case DEV_LOOK:
        game_camera.rot[0] = 0.0f;
        game_camera.rot[1] = DEG_TO_RAD((f32)(action->number % 360 > 180 ? action->number % 360 - 360 : action->number % 360));
        break;
    case DEV_SAVE:
        /* as a save point's script does (script_op_start_dialog) */
        RingSelectBar_Hide();
        game_work_state.ring_menu_open_timer = 1;
        game_work_state.dialog_trigger = 1;
        game_work_state.dialog_id = (u16)action->number;
        break;
    case DEV_PRESS:
    case DEV_VERBS:
        break;
    }
}

int dev_do_text(const char *text) {
    DevAction action;
    char timed[128];

    snprintf(timed, sizeof(timed), "0:%s", text);
    if (!dev_option_action(timed, &action)) {
        return 0;
    }
    if (action.verb == DEV_PRESS) {
        snprintf(timed, sizeof(timed), "%lld:%s", (long long)port_vblank_count() + 2, action.text);
        return port_input_script_add(timed);
    }
    do_action(&action);
    return 1;
}

/* the pad's part of --do, in --press's words with the vblank before them */
static void schedule_presses(int after_start) {
    for (int i = 0; i < dev_options.action_count; i++) {
        DevAction *action = &dev_options.actions[i];
        char spec[96];

        if (action->verb == DEV_PRESS && action->after_start == after_start) {
            snprintf(spec, sizeof(spec), "%lld:%s", action->when + (after_start ? play_began : 0), action->text);
            if (!port_input_script_add(spec)) {
                PORT_FATAL("--do: not a press (or too many): %s", action->text);
            }
            action->done = 1;
        }
    }
}

void port_dev_frame(void) {
    static s32 last_stage = -1;
    long long now = (long long)port_vblank_count();

    if (dev_options.float_check) {
        port_dev_float_check();
    }
    if (dev_options.watch) {
        port_dev_watch();
    }
    port_console_frame();
    if (!dev_options.active) {
        return;
    }
    if (dev_options.route != NULL) {
        static int loaded;

        if (!loaded) {
            dev_route_load(dev_options.route);
            loaded = 1;
        }
        dev_route_frame();
    }
    if (last_stage != current_stage_id) {
        last_stage = current_stage_id;
        port_log("dev: stage %d: play begins at vblank %lld", current_stage_id, now);
    }
    if (play_began < 0) {
        play_began = now;
        if (dev_options.start.stage >= 0) {
            port_options.skip_movies = skip_movies_after;
        }
        schedule_presses(0);
        schedule_presses(1);
    }
    for (int i = 0; i < dev_options.action_count; i++) {
        DevAction *action = &dev_options.actions[i];
        long long due = action->when + (action->after_start ? play_began : 0);

        if (action->done || now < due) {
            continue;
        }
        if (action->verb != DEV_REPORT && action->verb != DEV_STAGE && now - due < WAIT_VBLANKS &&
            (game_work_state.clock_pause_b != 0 || game_work_state.menu_request != 0 ||
             game_work_state.ring_menu_open_timer != 0 || item_use_request.pending != 0)) {
            continue;
        }
        action->done = 1;
        if (action->verb != DEV_REPORT) {
            port_log("dev: vblank %lld: --do %d (verb %d, %d)", now, i, action->verb, action->number);
        }
        do_action(action);
        break; /* (one a frame) */
    }
}

void port_dev_player_health(void) {
    if (port_cheat_invincible) {
        game_work_state.cur_hp = game_work_state.max_hp;
    }
    if (dev_options.invincible) {
        game_work_state.cur_hp = game_work_state.max_hp;
        game_work_state.cur_mp = game_work_state.max_mp;
    }
}
